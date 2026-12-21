#include "Demo.hpp"
#include "Studio.hpp"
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
 std::atomic<int> demoRequest{0},grainRequest{0};
 std::atomic<uint32_t> sound{organique::defaultSound};
 std::atomic<uint32_t> ambience{0},milieu{0};
 std::atomic<int> tuningHz{432};
 std::atomic<uint32_t> tone{organique::defaultTone};
 std::atomic<bool> demoActive{false};
 std::shared_ptr<oboe::AudioStream> stream;
 std::atomic<bool> accepting{false},failed{false},panicRequested{false};
 std::atomic<int> active{0},queueLost{0},voicesLost{0},lastDelayUs{0},maxDelayUs{0};
 std::atomic<int> head{0},tail{0};
 std::mutex producer; // producer threads only. The audio callback never locks.
 std::array<Event,1024> events{};
 int xrunsLast=-1;
 int64_t lastAdaptUs=0;int64_t stableUs=6000000;
 bool load(AAssetManager* mgr){
  if(piano.ready()&&piano.mechanicsReady()&&piano.milieuCount())return true;if(!mgr)return false;
  auto read=[&](const char* name,size_t max,auto loader){
   AAsset* asset=AAssetManager_open(mgr,name,AASSET_MODE_STREAMING);if(!asset)return false;
   size_t len=AAsset_getLength(asset);if(len<16||len>max){AAsset_close(asset);return false;}
   std::vector<uint8_t> data(len);size_t pos=0;while(pos<len){int n=AAsset_read(asset,data.data()+pos,len-pos);if(n<=0)break;pos+=n;}AAsset_close(asset);
   return pos==len&&loader(data.data(),data.size());
  };
  if(!piano.ready()&&!read("piano.bin",160*1024*1024,[&](auto p,auto n){return piano.load(p,n);}))return false;
  if(!piano.mechanicsReady()&&!read("mechanics.bin",96*1024*1024,[&](auto p,auto n){return piano.loadMechanics(p,n);}))return false;
  return piano.milieuCount()||read("milieu.bin",1500000,[&](auto p,auto n){return piano.loadMilieu(p,n);});
 }
 void stop(){
  accepting=false;
  if(stream){stream->requestStop();stream->close();stream.reset();}
  std::lock_guard<std::mutex> guard(producer);head=0;tail=0;panicRequested=false;demoRequest=0;grainRequest=0;demoActive=false;demo.stop(piano);piano.reset();active=0;
 }
 bool start(int deviceId){
  stop();if(!piano.ready()||!piano.mechanicsReady())return false;failed=false;queueLost=0;voicesLost=0;lastDelayUs=0;maxDelayUs=0;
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
  piano.setRate(stream->getSampleRate());piano.setSound(sound.load());piano.setTuning(tuningHz.load());piano.setTone(tone.load());piano.setAmbience(ambience.load());piano.setMilieu(milieu.load());demo.setRate(stream->getSampleRate());
  int burst=stream->getFramesPerBurst();if(burst>0)stream->setBufferSizeInFrames(burst*2);
  xrunsLast=-1;lastAdaptUs=nowUs();stableUs=6000000;accepting=true;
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
  piano.setSound(sound.load(std::memory_order_relaxed));piano.setTuning(tuningHz.load(std::memory_order_relaxed));piano.setTone(tone.load(std::memory_order_relaxed));piano.setAmbience(ambience.load(std::memory_order_relaxed));piano.setMilieu(milieu.load(std::memory_order_relaxed));
  int request=demoRequest.exchange(0);
  if(request>0)demo.start(piano);
  else if(request<0)demo.stop(piano);
  int t=tail.load(std::memory_order_relaxed),h=head.load(std::memory_order_acquire);int64_t now=nowUs();
  while(t!=h){const auto e=events[t];t=(t+1)%events.size();
   if(demo.active()&&(e.status&0xf0)==0x90&&e.b>0)demo.stop(piano);
   piano.event(e.status,e.a,e.b);
   if((e.status&0xf0)==0x90&&e.b>0){int dt=int(std::max<int64_t>(0,now-e.at));lastDelayUs=dt;maxDelayUs=std::max(maxDelayUs.load(),dt);}
  }
  tail.store(t,std::memory_order_release);
  const int audition=grainRequest.exchange(0);
  if(audition>0){const unsigned packed=unsigned(audition-1);piano.auditionGrain(packed>>8,packed&255u);}
  else if(audition<0)piano.stopGrainAudition();
  demo.render(piano,static_cast<float*>(data),frames);demoActive=demo.active();active=piano.active();voicesLost=int(piano.lost());return oboe::DataCallbackResult::Continue;
 }
 // Two bursts is safe on every device; one burst is the least the stream will
 // give us and about four milliseconds less between the key and the sound. So
 // we start safe and try to earn the tighter buffer: only after a stretch with
 // no underrun, and every failed attempt doubles the wait before the next try.
 // A device that cannot hold it settles at two bursts instead of oscillating.
 void adapt(int xruns,int buffer,int burst){
  if(burst<=0)return;
  const int64_t now=nowUs();
  if(xrunsLast>=0&&xruns>xrunsLast){
   if(buffer<6*burst)stream->setBufferSizeInFrames(buffer+burst);
   stableUs=std::min<int64_t>(stableUs*2,16000000);
   lastAdaptUs=now;xrunsLast=xruns;return;
  }
  xrunsLast=xruns;
  if(lastAdaptUs&&now-lastAdaptUs>stableUs&&buffer>burst){
   stream->setBufferSizeInFrames(buffer-burst);lastAdaptUs=now;
  }
 }
 void onErrorAfterClose(oboe::AudioStream*,oboe::Result) override{accepting=false;failed=true;demoActive=false;}
 // Only queried on UI thread, not in callback. Raise buffer on actual underruns.
 std::array<int,13> stats(){
  std::array<int,13> result{};result[0]=stream&&!failed&&accepting?1:0;result[1]=-1;result[5]=-1;
  if(result[0]){
   result[1]=stream->getDeviceId();result[2]=stream->getSampleRate();result[3]=stream->getBufferSizeInFrames();result[4]=stream->getFramesPerBurst();
   auto n=stream->getXRunCount();
   if(n.error()==oboe::Result::OK){result[5]=n.value();adapt(n.value(),result[3],result[4]);}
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
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_setSound(JNIEnv*,jobject,jint code){engine.sound.store(uint32_t(code));}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_setTone(JNIEnv*,jobject,jint code){engine.tone.store(uint32_t(code));}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_setAmbience(JNIEnv*,jobject,jint code){engine.ambience.store(uint32_t(code));}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_setMilieu(JNIEnv*,jobject,jint code){engine.milieu.store(uint32_t(code));}
extern "C" JNIEXPORT jboolean JNICALL Java_fr_pianorizon_organique_Native_auditionGrain(JNIEnv*,jobject,jint category,jint index){
 if(category<0||category>4||index<0||index>=64||!engine.accepting||engine.failed)return false;
 engine.grainRequest.store(1+(category<<8)+index);return true;
}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_stopGrainAudition(JNIEnv*,jobject){engine.grainRequest.store(-1);}
// UI calls only with the output stream stopped. No concurrent bank mutation.
extern "C" JNIEXPORT jboolean JNICALL Java_fr_pianorizon_organique_Native_loadPersonal(JNIEnv* env,jobject,jbyteArray data){
 if(engine.stream||!data)return false;
 try{const auto n=env->GetArrayLength(data);if(n>400000)return false;
  std::vector<uint8_t> b(n);if(n)env->GetByteArrayRegion(data,0,n,reinterpret_cast<jbyte*>(b.data()));if(env->ExceptionCheck())return false;
  return engine.piano.loadPersonal(b.data(),b.size());}catch(...){return false;}
}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_setTuning(JNIEnv*,jobject,jint hz){engine.tuningHz.store(std::clamp(int(hz),415,455));}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_event(JNIEnv*,jobject,jint status,jint a,jint b){engine.push(status,a,b);}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_panic(JNIEnv*,jobject){engine.demoRequest=-1;engine.panicRequested=true;}
extern "C" JNIEXPORT jboolean JNICALL Java_fr_pianorizon_organique_Native_startDemo(JNIEnv*,jobject){
 if(!engine.accepting||engine.failed)return false;
 engine.demoActive=true;engine.demoRequest=1;return true;
}
extern "C" JNIEXPORT void JNICALL Java_fr_pianorizon_organique_Native_stopDemo(JNIEnv*,jobject){engine.demoRequest=-1;}
extern "C" JNIEXPORT jintArray JNICALL Java_fr_pianorizon_organique_Native_stats(JNIEnv* env,jobject){auto s=engine.stats();auto result=env->NewIntArray(s.size());env->SetIntArrayRegion(result,0,s.size(),s.data());return result;}

extern "C" JNIEXPORT jdoubleArray JNICALL Java_fr_pianorizon_organique_Native_produce(JNIEnv* env,jobject,jlongArray eventData,jlong duration,jlongArray tagData,jint sound,jint tuningHz,jint tone,jint ambience,jint milieu,jbyteArray personal,jstring path){
 if(!eventData||!tagData||!personal||!path||!engine.piano.ready())return nullptr;
 const auto n=env->GetArrayLength(eventData),m=env->GetArrayLength(tagData);
 if(n<4||n%4||n>600000||m%2||m>256)return nullptr;
 try{
  std::vector<jlong> a(n),b(m);env->GetLongArrayRegion(eventData,0,n,a.data());
  if(m)env->GetLongArrayRegion(tagData,0,m,b.data());
  if(env->ExceptionCheck())return nullptr;
  std::vector<organique::StudioEvent> events;events.reserve(n/4);
  for(int i=0;i<n;i+=4){
   if(a[i+1]<0||a[i+1]>255||a[i+2]<0||a[i+2]>127||a[i+3]<0||a[i+3]>127)return nullptr;
   events.push_back({int64_t(a[i]),int(a[i+1]),int(a[i+2]),int(a[i+3])});
  }
  std::vector<organique::StudioTag> tags;tags.reserve(m/2);
  for(int i=0;i<m;i+=2){if(b[i+1]<0||b[i+1]>9)return nullptr;tags.push_back({int64_t(b[i]),int(b[i+1])});}
  const char* chars=env->GetStringUTFChars(path,nullptr);if(!chars)return nullptr;
  std::string base(chars);env->ReleaseStringUTFChars(path,chars);
  const auto len=env->GetArrayLength(personal);if(len>400000)return nullptr;
  std::vector<uint8_t> pcm(len);if(len)env->GetByteArrayRegion(personal,0,len,reinterpret_cast<jbyte*>(pcm.data()));if(env->ExceptionCheck())return nullptr;
  const auto r=organique::produce(engine.piano,events,int64_t(duration),tags,base,uint32_t(sound),int(tuningHz),uint32_t(tone),uint32_t(ambience),uint32_t(milieu),pcm.data(),pcm.size());
  if(!r.ok)return nullptr;
  const jdouble result[]={r.lufs,r.peak,r.gain,r.seconds,r.lost};
  auto out=env->NewDoubleArray(5);if(out)env->SetDoubleArrayRegion(out,0,5,result);return out;
 }catch(...){return nullptr;}
}
