#pragma once
#include "PianoCore.hpp"
#include <fstream>
#include <string>
#include <limits>
#include <numeric>
namespace organique {
constexpr unsigned studioRate=48000;
struct StudioEvent {int64_t us;int status,a,b;};
struct StudioTag {int64_t us;int code;}; // -1 = global; otherwise smooth ±3 s.
struct StudioResult {bool ok=false;double lufs=-100,peak=-100,gain=0,seconds=0,lost=0;};
inline float dbGain(float db){return std::pow(10.f,db/20.f);}
inline double dbLevel(double x){return 20*std::log10(std::max(x,1e-12));}
struct Intention {float bass=.45f,body=-.45f,pres=-.20f,air=.25f,room=.10f,width=1,trim=0;};
inline Intention intention(const std::vector<StudioTag>& tags,double time){
 Intention p;
 for(const auto& t:tags){
  double d=std::abs(time-t.us/1e6);
  float q=t.us<0?1.f:d>=3?0.f:float(.5+.5*std::cos(pi*d/3));
  switch(t.code){
   case 0:p.pres-=1.5f*q;p.air-=3*q;break; // plus doux
   case 1:p.bass+=2.5f*q;p.body+=.6f*q;break;
   case 2:p.body+=2*q;p.air-=.8f*q;break;
   case 3:p.room+=.12f*q;p.width+=.12f*q;break;
   case 4:p.room-=.08f*q;p.width-=.12f*q;break;
   case 5:p.pres+=2*q;p.body+=.6f*q;break;
   case 6:p.pres-=2.2f*q;p.air-=1.5f*q;break;
   case 7:p.trim-=2.5f*q;break;
   case 8:p.room-=.10f*q;break;
   case 9:p.body-=1.8f*q;p.pres+=1.2f*q;break;
  }
 }
 p.bass=std::clamp(p.bass,-4.f,5.f);p.body=std::clamp(p.body,-4.f,4.f);
 p.pres=std::clamp(p.pres,-5.f,4.f);p.air=std::clamp(p.air,-6.f,3.f);
 p.room=std::clamp(p.room,.015f,.26f);p.width=std::clamp(p.width,.65f,1.10f);
 p.trim=std::clamp(p.trim,-7.f,0.f);return p;
}
struct Lowpass{
 Stereo y{};float a;
 explicit Lowpass(float hz):a(1-std::exp(-2*pi*hz/studioRate)){}
 Stereo process(Stereo x){y.l+=a*(x.l-y.l);y.r+=a*(x.r-y.r);return y;}
};
class StudioRoom {
 std::array<std::vector<float>,4> lines;
 std::array<size_t,4> at{};
 std::array<float,4> damp{},feedback{};
 Lowpass low{130},high{3700};
 // Four discrete early reflections before the diffuse tail. Without them the
 // export only has the tail, which reads as a wash sitting on the note instead
 // of a room around it -- the difference between a reverb and a space.
 static constexpr size_t preSize=2048;   // 42 ms, power of two for the wrap
 static constexpr int tapMs[4]={11,17,23,29};
 std::vector<Stereo> pre{std::vector<Stereo>(preSize,Stereo{})};size_t preAt=0;
public:
 StudioRoom(){
  const int ms[]={31,37,43,59};
  for(int i=0;i<4;i++){lines[i].resize(ms[i]*48+1);feedback[i]=std::pow(.001f,ms[i]/1750.f);}
 }
 Stereo process(Stereo x){
  pre[preAt]=x;
  const Stereo e0=pre[(preAt-tapMs[0]*48)&(preSize-1)],e1=pre[(preAt-tapMs[1]*48)&(preSize-1)];
  const Stereo e2=pre[(preAt-tapMs[2]*48)&(preSize-1)],e3=pre[(preAt-tapMs[3]*48)&(preSize-1)];
  preAt=(preAt+1)&(preSize-1);
  const Stereo early{.09f*(e0.l+e1.r*.72f+e2.l*.52f+e3.r*.38f),
                     .09f*(e0.r+e1.l*.72f+e2.r*.52f+e3.l*.38f)};
  auto b=low.process(x);auto h=high.process({x.l-b.l,x.r-b.r});
  std::array<float,4> y{};
  for(int i=0;i<4;i++){y[i]=lines[i][at[i]];damp[i]+=.27f*(y[i]-damp[i]);}
  const auto& d=damp;
  const float a[]={.5f*(d[0]+d[1]+d[2]+d[3]),.5f*(d[0]-d[1]+d[2]-d[3]),.5f*(d[0]+d[1]-d[2]-d[3]),.5f*(d[0]-d[1]-d[2]+d[3])};
  const float in[]={h.l,h.r,h.l*.7f,-h.r*.7f};
  for(int i=0;i<4;i++){lines[i][at[i]]=in[i]*.32f+a[i]*feedback[i];at[i]=(at[i]+1)%lines[i].size();}
  return {early.l+.5f*(y[0]+y[2]),early.r+.5f*(y[1]+y[3])};
 }
};
// Stereo minimum-phase EQ: identical coefficients in both channels,
// smoothly interpolated, with no reset of the delay states at tag boundaries.
struct SmoothEQ {
 StereoEQ current,target;float last=1000.f;
 void set(bool shelf,bool high,float hz,float db,float q){
  if(std::abs(db-last)<.015f)return;last=db;target.setup(shelf,high,hz,db,q,studioRate);
 }
 Stereo process(Stereo x){
  constexpr float k=.001f;
  current.b0+=k*(target.b0-current.b0);current.b1+=k*(target.b1-current.b1);current.b2+=k*(target.b2-current.b2);
  current.a1+=k*(target.a1-current.a1);current.a2+=k*(target.a2-current.a2);return current.process(x);
 }
};
class StudioMix {
 Lowpass hp{24};StudioRoom room;std::array<SmoothEQ,4> eq{};
 float wet=.10f,wetTarget=.10f,width=1,widthTarget=1,trim=1,trimTarget=1,env=0;
 float sideBass=0,sideEnergy=0,midEnergy=0,sideGuard=1;
public:
 void set(const Intention& p){
  eq[0].set(true,false,125,p.bass,.707f);eq[1].set(false,false,350,p.body,.8f);
  eq[2].set(false,false,2200,p.pres,.85f);eq[3].set(true,true,5200,p.air,.707f);
  wetTarget=p.room;widthTarget=p.width;trimTarget=dbGain(p.trim);
 }
 Stereo process(Stereo x){
  constexpr float k=.001f;wet+=k*(wetTarget-wet);width+=k*(widthTarget-width);trim+=k*(trimTarget-trim);
  auto dc=hp.process(x);x={x.l-dc.l,x.r-dc.r};for(auto& f:eq)x=f.process(x);
  auto r=room.process(x);x.l+=wet*r.l;x.r+=wet*r.r;
  float mid=.5f*(x.l+x.r),side=.5f*(x.l-x.r);
  // Anchor the bass without filtering the mid channel. Suppress excessive
  // out-of-phase side energy gently; preserve the recorded stereo image.
  sideBass+=.0194f*(side-sideBass);side=(side-.86f*sideBass)*width;
  midEnergy+=.00045f*(mid*mid-midEnergy);sideEnergy+=.00045f*(side*side-sideEnergy);
  const float target=sideEnergy>midEnergy*.95f+1e-8f?std::sqrt((midEnergy*.95f+1e-8f)/sideEnergy):1.f;
  sideGuard+=(target-sideGuard)*(target<sideGuard?.002f:.00045f);
  side*=sideGuard;x={(mid+side)*trim,(mid-side)*trim};
  // Gentle stereo-linked compression only on strong transients. No hard clip.
  float peak=std::max(std::abs(x.l),std::abs(x.r));env+=(peak-env)*(peak>env?.015f:.0002f);
  float over=std::max(0.f,float(dbLevel(env))+13.f),g=dbGain(-over*.22f);
  return {x.l*g,x.r*g};
 }
};
// BS.1770 K weighting at 48 kHz, integrated 400 ms windows at 100 ms hop,
// absolute/relative energy gating. Numerical tests exercise the pipeline;
// this is not a certified broadcast meter.
class Loudness {
 StereoEQ shelf,highpass;
 std::array<double,4> blocks{};unsigned cursor=0,count=0,frames=0;
 double energy=0;std::vector<double> windows;
public:
 Loudness(){
  shelf.b0=1.5351248596f;shelf.b1=-2.6916961894f;shelf.b2=1.1983928109f;shelf.a1=-1.6906592932f;shelf.a2=.7324807742f;
  highpass.b0=1;highpass.b1=-2;highpass.b2=1;highpass.a1=-1.9900474548f;highpass.a2=.9900722504f;
 }
 void add(Stereo x){
  x=highpass.process(shelf.process(x));energy+=double(x.l)*x.l+double(x.r)*x.r;
  if(++frames==4800){blocks[cursor]=energy/4800;cursor=(cursor+1)%4;energy=0;frames=0;
   if(++count>=4)windows.push_back(std::accumulate(blocks.begin(),blocks.end(),0.0)/4);}
 }
 double value()const{
  auto measure=[](double e){return -.691+10*std::log10(std::max(e,1e-14));};
  double s=0;int n=0;for(double e:windows)if(measure(e)>-70){s+=e;n++;}
  if(!n)return -100;
  const double threshold=std::max(-70.,measure(s/n)-10);s=0;n=0;
  for(double e:windows)if(measure(e)>threshold){s+=e;n++;}
  return n?measure(s/n):-100;
 }
};
// Four-times bandlimited interpolation estimates inter-sample peaks.
// Windowed-sinc measurement; leave 3 dB of headroom for downstream playback.
struct Peak4x {
 static constexpr int N=16;std::array<Stereo,N> hist{};unsigned pos=0;double peak=0;
 std::array<std::array<float,N>,3> taps{};
 Peak4x(){for(int p=0;p<3;p++){double sum=0;for(int i=0;i<N;i++){
  double t=i-(N/2-1)-(p+1)/4.;double sinc=std::abs(t)<1e-8?1:std::sin(pi*t)/(pi*t);
  double w=.5-.5*std::cos(2*pi*i/(N-1));taps[p][i]=float(sinc*w);sum+=taps[p][i];}
  for(float& a:taps[p])a/=sum;}}
 void add(Stereo x){
  peak=std::max({peak,double(std::abs(x.l)),double(std::abs(x.r))});hist[pos]=x;pos=(pos+1)%N;
  for(auto& c:taps){double l=0,r=0;for(unsigned i=0;i<N;i++){const auto a=hist[(pos+i)%N];l+=a.l*c[i];r+=a.r*c[i];}
   peak=std::max({peak,std::abs(l),std::abs(r)});}
 }
};
inline void u16out(std::ostream& f,uint16_t v){f.put(char(v));f.put(char(v>>8));}
inline void u32out(std::ostream& f,uint32_t v){for(int i=0;i<4;i++)f.put(char(v>>(8*i)));}
inline void wavHeader(std::ostream& f,uint32_t frames,int bits){
 uint32_t size=frames*2*(bits/8);f.write("RIFF",4);u32out(f,36+size);f.write("WAVEfmt ",8);u32out(f,16);u16out(f,1);u16out(f,2);u32out(f,studioRate);u32out(f,studioRate*2*(bits/8));u16out(f,2*(bits/8));u16out(f,bits);f.write("data",4);u32out(f,size);
}
inline StudioResult produce(const PianoCore& source,const std::vector<StudioEvent>& events,int64_t duration,const std::vector<StudioTag>& tags,const std::string& base,uint32_t sound=defaultSound,int tuningHz=440,uint32_t tone=defaultTone,uint32_t ambience=0,uint32_t milieu=0,const uint8_t* personal=nullptr,size_t personalSize=0){
 StudioResult result;
 if(events.empty()||events.size()>150000||duration<100000||duration>900000000||tags.size()>128||!source.ready())return result;
 bool hasNote=false;int64_t last=-1;
 for(const auto& e:events){if(e.us<last||e.us<0||e.us>duration||e.status<0x80||e.status>0xbf||e.a<0||e.a>127||e.b<0||e.b>127)return result;last=e.us;if((e.status&0xf0)==0x90&&e.b>0&&e.a>=21&&e.a<=108)hasNote=true;}
 if(!hasNote)return result;
 for(const auto& t:tags)if(t.us< -1||t.us>duration||t.code<0||t.code>9)return result;
 auto p=source.studioCopy();if(!p)return result;p->setSound(sound);p->setTuning(tuningHz);p->setTone(tone);p->setAmbience(ambience);if(personalSize&&!p->loadPersonal(personal,personalSize))return result;p->setMilieu(milieu);p->reset();
 const int64_t end=(duration*studioRate)/1000000,frames=end+studioRate*4;
 std::ofstream raw(base+".f32",std::ios::binary|std::ios::trunc);if(!raw)return result;
 StudioMix mix;Loudness meter;Peak4x peak;
 std::array<float,512*2> b{};size_t index=0;int64_t at=0;bool released=false;
 auto eventFrame=[&](size_t i){return (events[i].us*studioRate)/1000000;};
 while(at<frames){
  while(index<events.size()&&eventFrame(index)<=at){auto e=events[index++];p->event(e.status,e.a,e.b);}
  if(at>=end&&!released){released=true;for(int ch=0;ch<16;ch++){p->event(0xb0|ch,64,0);for(int n=21;n<=108;n++)p->event(0x80|ch,n,0);}}
  int64_t next=std::min(at+512,frames);if(index<events.size())next=std::min(next,eventFrame(index));if(!released)next=std::min(next,end);
  int n=int(next-at);if(n<=0)continue;
  mix.set(intention(tags,std::min(at,end)/double(studioRate)));p->render(b.data(),n);
  for(int i=0;i<n;i++){
   auto v=mix.process({b[2*i],b[2*i+1]});float fade=std::min(1.f,float(frames-at-i)/(studioRate*.18f));
   v.l*=fade;v.r*=fade;if(!std::isfinite(v.l)||!std::isfinite(v.r))return result;
   b[i*2]=v.l;b[i*2+1]=v.r;meter.add(v);peak.add(v);
  }
  raw.write(reinterpret_cast<char*>(b.data()),n*2*sizeof(float));if(!raw)return result;at=next;
 }
 raw.close();for(int i=0;i<16;i++)peak.add({});const double lufs=meter.value(),pk=dbLevel(peak.peak);
 if(lufs < -70||peak.peak<1e-8)return result;
 // Peak-priority mastering: never trade peak safety for reaching a LUFS target.
 const double gain=std::min({-16.-lufs,-3.-pk,18.});
 const float scale=dbGain(float(gain));
 std::ifstream input(base+".f32",std::ios::binary);
 std::ofstream master(base+".wav",std::ios::binary|std::ios::trunc),preview(base+"-preview.wav",std::ios::binary|std::ios::trunc),wave(base+".peaks",std::ios::binary|std::ios::trunc);
 if(!input||!master||!preview||!wave)return result;
 wavHeader(master,uint32_t(frames),24);wavHeader(preview,uint32_t(frames),16);
 constexpr int bins=240;std::array<float,bins> envelope{};at=0;uint32_t rand=0x9e3779b9;
 auto noise=[&](){rand^=rand<<13;rand^=rand>>17;rand^=rand<<5;return float(rand&65535)/65536.f;};
 while(at<frames){
  const int n=int(std::min<int64_t>(512,frames-at));input.read(reinterpret_cast<char*>(b.data()),n*2*sizeof(float));if(!input)return result;
  for(int i=0;i<n;i++)for(int ch=0;ch<2;ch++){
   float x=b[2*i+ch]*scale;if(!std::isfinite(x)||std::abs(x)>.709f)return result;envelope[std::min<int64_t>(bins-1,(at+i)*bins/frames)]=std::max(envelope[std::min<int64_t>(bins-1,(at+i)*bins/frames)],std::abs(x));
   int32_t y=int32_t(std::clamp(std::lround(x*8388607.f+noise()-noise()),-8388608l,8388607l));
   for(int j=0;j<3;j++)master.put(char(uint32_t(y)>>(8*j)));
   int sample=int(std::clamp(std::lround(x*32767.f+noise()-noise()),-32768l,32767l));u16out(preview,uint16_t(sample));
  }
  if(!master||!preview)return result;at+=n;
 }
 wave.write(reinterpret_cast<char*>(envelope.data()),sizeof(envelope));master.flush();preview.flush();wave.flush();
 result={bool(master&&preview&&wave),lufs+gain,pk+gain,gain,frames/double(studioRate),double(p->lost())};return result;
}
}
