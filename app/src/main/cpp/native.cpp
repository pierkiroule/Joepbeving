#include "Demo.hpp"
#include <oboe/Oboe.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <jni.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <memory>
#include <string>

namespace {
using Clock=std::chrono::steady_clock;
int64_t nowUs(){return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();}
struct Event {int status,a,b;int64_t at;};
class Engine : public oboe::AudioStreamCallback {
public:
 organique::PianoCore piano;
 organique::DemoPlayer demo;
 std::atomic<int> demoRequest{0};
 std::atomic<bool> demoActive{false};
 std::shared_ptr<oboe::AudioStream> stream;
 std::atomic<bool> accepting{false},failed{false},panicRequested{false};
 std::atomic<int> active{0},queueLost{0},voicesLost{0},lastDelayUs{0},maxDelayUs{0};
 std::atomic<int> head{0},tail{0};
 std::mutex producer; // producer threads only. The audio callback never locks.
 std::array<Event,1024> events{};
 int xrunsLast=-1;
 bool load(AAssetManager* mgr){
  if(piano.ready())return true; if(!mgr)return false;
  AAsset* asset=AAssetManager_open(mgr,"piano.bin",AASSET_MODE_STREAMING);if(!asset)return false;
  size_t len=AAsset_getLength(asset);if(len<12||len>160*1024*1024){AAsset_close(asset);return false;}
  std::vector<uint8_t> data(len);size_t pos=0;while(pos<len){int n=AAsset_read(asset,data.data()+pos,len-pos);if(n<=0)break;pos+=n;}AAsset_close(asset);
  return pos==len&&piano.load(data.data(),data.size());
 }
 void stop(){
  accepting=false;
  if(stream){stream->requestStop();stream->close();stream.reset();}
  std::lock_guard<std::mutex> guard(producer);head=0;tail=0;panicRequested=false;demoRequest=0;demoActive=false;demo.stop(piano);piano.reset();active=0;
 }
 bool start(int deviceId){
  stop();if(!piano.ready())return false;failed=false;queueLost=0;voicesLost=0;lastDelayUs=0;maxDelayUs=0;
  auto open=[&](oboe::SharingMode mode){
   oboe::AudioStreamBuilder builder;
   builder.setDirection(oboe::Direction::Output);
   builder.setPerformanceMode(oboe::PerformanceMode::LowLatency);
   builder.setSharingMode(mode);builder.setFormat(oboe::AudioFormat::Float);builder.setChannelCount(2);
   builder.setUsage(oboe::Usage::Media);builder.setContentType(oboe::ContentType::Music);
   builder.setDataCallback(this);builder.setErrorCallback(this);
   if(deviceId>0)builder.setDeviceId(deviceId);
   return builder.openStream(stream);
  };
  if(open(oboe::SharingMode::Exclusive)!=oboe::Result::OK){stream.reset();if(open(oboe::SharingMode::Shared)!=oboe::Result::OK){stream.reset();return false;}}
  if(!stream||stream->getChannelCount()!=2||stream->getFormat()!=oboe::AudioFormat::Float){stop();return false;}
  piano.setRate(stream->getSampleRate());demo.setRate(stream->getSampleRate());
  int burst=stream->getFramesPerBurst();if(burst>0)stream->setBufferSizeInFrames(burst*2);
  xrunsLast=-1;accepting=true;
  if(stream->requestStart()!=oboe::Result::OK){stop();return false;}return true;
 }
 void push(int s,int a,int b){
  std::lock_guard<std::mutex> guard(producer);if(!accepting||failed)return;
  int h=head.load(std::memory_order_relaxed),next=(h+1)%events.size();
  if(next==tail.load(std::memory_order_acquire)){++queueLost;panicRequested=true;return;}
  events[h]={s,a,b,nowUs()};head.store(next,std::memory_order_release);
 }
 oboe::DataCallbackResult onAudioReady(oboe::AudioStream*,void* data,int32_t frames) override {
  if(panicRequested.exchange(false)){demo.stop(piano);demoActive=false;piano.panic();tail.store(head.load(std::memory_order_acquire),std::memory_order_release);}
  int request=demoRequest.exchange(0);
  if(request>0)demo.start(piano);
  else if(request<0)demo.stop(piano);
  int t=tail.load(std::memory_order_relaxed),h=head.load(std::memory_order_acquire);int64_t now=nowUs();
  while(t!=h){const auto e=events[t];t=(t+1)%events.size();
   if(demo.active()&&(e.status&0xf0)==0x90&&e.b>0)demo.stop(piano);
   piano.event(e.status,e.a,e.b);
   if((e.status&0xf0)==0x90&&e.b>0){int dt=int(std::max<int64_t>(0,now-e.at));lastDelayUs=dt;maxDelayUs=std::max(maxDelayUs.load(),dt);}
  }
  tail.store(t,std::memory_order_release);demo.render(piano,static_cast<float*>(data),frames);demoActive=demo.active();active=piano.active();voicesLost=int(piano.lost());return oboe::DataCallbackResult::Continue;
 }
 void onErrorAfterClose(oboe::AudioStream*,oboe::Result) override{accepting=false;failed=true;demoActive=false;}
 // Only queried on UI thread, not in callback. Raise buffer on actual underruns.
 std::array<int,13> stats(){
  std::array<int,13> result{};result[0]=stream&&!failed&&accepting?1:0;result[1]=-1;result[5]=-1;
  if(result[0]){
   result[1]=stream->getDeviceId();result[2]=stream->getSampleRate();result[3]=stream->getBufferSizeInFrames();result[4]=stream->getFramesPerBurst();
   auto n=stream->getXRunCount();if(n.error()==oboe::Result::OK){result[5]=n.value();if(xrunsLast>=0&&n.value()>xrunsLast&&result[4]>0&&result[3]<6*result[4])stream->setBufferSizeInFrames(result[3]+result[4]);xrunsLast=n.value();}
   result[11]=stream->getPerformanceMode()==oboe::PerformanceMode::LowLatency?1:0;
  }
  result[12]=(demoActive||demoRequest.load()>0)?1:0;result[6]=lastDelayUs;result[7]=maxDelayUs;result[8]=active;result[9]=queueLost;result[10]=voicesLost;return result;
 }
};
Engine engine;
}
extern "C" JNIEXPORT jboolean JNICALL Java_fr_pianorizon_organique_Native_load(JNIEnv* e,jobject,jobject manager){return engine.load(AAssetManager_fromJava(e,manager));}
extern "C" JNIEXPORT jboolean JNICALL Java_fr_pianorizon_organique_Native_start(JNIEnv*,jobject,jint device){return engine.start(device);}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_stop(JNIEnv*,jobject){engine.stop();}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_event(JNIEnv*,jobject,jint status,jint a,jint b){engine.push(status,a,b);}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_panic(JNIEnv*,jobject){engine.demoRequest=-1;engine.panicRequested=true;}
extern "C" JNIEXPORT jboolean JNICALL Java_fr_pianorizon_organique_Native_startDemo(JNIEnv*,jobject){
 if(!engine.accepting||engine.failed)return false;
 engine.demoActive=true;engine.demoRequest=1;return true;
}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_stopDemo(JNIEnv*,jobject){engine.demoRequest=-1;}
extern "C" JNIEXPORT jintArray JNICALL Java_fr_pianorizon_organique_Native_stats(JNIEnv* env,jobject){auto s=engine.stats();auto result=env->NewIntArray(s.size());env->SetIntArrayRegion(result,0,s.size(),s.data());return result;}
