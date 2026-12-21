#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace organique {
constexpr float pi=3.14159265358979323846f;
struct Stereo {float l=0,r=0;};
struct Zone {int lo=0,hi=0,root=0,layer=0; std::vector<int16_t> pcm;float trim=1;};
struct Sample {
 const Zone* zone=nullptr;double pos=0,step=1;float weight=0;
 Stereo next(){
  if(!zone||weight<=0)return {};
  const auto& d=zone->pcm;const size_t frames=d.size()/2,p=size_t(pos);
  if(p+1>=frames){zone=nullptr;return {};}
  const float frac=float(pos-p),fade=std::min(1.f,float(frames-1-p)/2205.f),scale=zone->trim*weight*fade/32768.f;
  pos+=step;
  return {(d[2*p]+(d[2*p+2]-d[2*p])*frac)*scale,(d[2*p+1]+(d[2*p+3]-d[2*p+1])*frac)*scale};
 }
};
struct Voice {
 Sample low,high;int note=-1,channel=0;bool held=false,releasing=false,alive=false;
 float gain=0,target=0,attack=0,release=0,coef=0,left=1,right=1,width=1;
 Stereo pole1{},pole2{};
};
// Identical coefficients for both channels; independent states. No oversampling,
// wave shaping, allocations or latency added by the tonal stage.
struct StereoEQ {
 float b0=1,b1=0,b2=0,a1=0,a2=0;Stereo z1{},z2{};
 void setup(bool shelf,bool high,float hz,float db,float q,unsigned rate){
  const float w=2*pi*std::min(hz,rate*.45f)/rate,cs=std::cos(w),sn=std::sin(w),A=std::pow(10.f,db/40.f);
  float B0,B1,B2,A0,A1,A2;
  if(shelf){const float k=std::sqrt(2*A)*sn;
   if(!high){B0=A*((A+1)-(A-1)*cs+k);B1=2*A*((A-1)-(A+1)*cs);B2=A*((A+1)-(A-1)*cs-k);A0=(A+1)+(A-1)*cs+k;A1=-2*((A-1)+(A+1)*cs);A2=(A+1)+(A-1)*cs-k;}
   else{B0=A*((A+1)+(A-1)*cs+k);B1=-2*A*((A-1)+(A+1)*cs);B2=A*((A+1)+(A-1)*cs-k);A0=(A+1)-(A-1)*cs+k;A1=2*((A-1)-(A+1)*cs);A2=(A+1)-(A-1)*cs-k;}
  }else{const float alpha=sn/(2*q);B0=1+alpha*A;B1=-2*cs;B2=1-alpha*A;A0=1+alpha/A;A1=-2*cs;A2=1-alpha/A;}
  b0=B0/A0;b1=B1/A0;b2=B2/A0;a1=A1/A0;a2=A2/A0;clear();
 }
 void clear(){z1={};z2={};}
 Stereo process(Stereo x){Stereo y{b0*x.l+z1.l,b0*x.r+z1.r};z1={b1*x.l-a1*y.l+z2.l,b1*x.r-a1*y.r+z2.r};z2={b2*x.l-a2*y.l,b2*x.r-a2*y.r};return y;}
};
class PianoCore {
 std::vector<Zone> zones;
 std::array<std::array<const Zone*,128>,2> map{};
 std::array<Voice,64> voices{};
 std::array<bool,16> sustain{};std::array<float,16> soft{};
 unsigned sampleRate=48000;
 std::array<StereoEQ,4> eq{};
 static constexpr unsigned roomSize=8192,roomMask=roomSize-1;
 std::array<Stereo,roomSize> room{};unsigned roomCursor=0;std::array<unsigned,4> taps{};
 Stereo roomTone{},roomBass{};float roomCoef=0,roomBassCoef=0;
 static constexpr unsigned look=64;
 std::array<Stereo,look> delay{};unsigned cursor=0;
 float limiter=1,releaseCoef=.999f;uint64_t dropped=0;
 static uint32_t u32(const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
 static float smooth(float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);}
 void release(Voice& v,float seconds=.10f){if(v.alive){v.held=false;v.releasing=true;v.release=std::exp(-1.f/(sampleRate*seconds));}}
 void setup(){
  eq[0].setup(true,false,155,3.8f,.707f,sampleRate);
  eq[1].setup(false,false,285,1.8f,.82f,sampleRate);
  eq[2].setup(false,false,1500,-2.1f,.72f,sampleRate);
  eq[3].setup(true,true,2800,-2.8f,.707f,sampleRate);
  const float ms[4]={13,21,32,43};for(unsigned i=0;i<4;i++)taps[i]=std::clamp(unsigned(ms[i]*sampleRate/1000.f),1u,roomMask);
  roomCoef=1-std::exp(-2*pi*2800.f/sampleRate);roomBassCoef=1-std::exp(-2*pi*145.f/sampleRate);
  releaseCoef=std::exp(-1.f/(sampleRate*.075f));
 }
public:
 bool load(const uint8_t* p,size_t bytes){
  if(bytes<12||std::memcmp(p,"OPNO",4)!=0||u32(p+4)!=2)return false;
  uint32_t count=u32(p+8);if(count<2||count>128)return false;
  size_t at=12;std::vector<Zone> result;result.reserve(count);std::array<std::array<bool,128>,2> covered{};
  for(uint32_t i=0;i<count;i++){
   if(at+20>bytes)return false;
   uint32_t lo=u32(p+at),hi=u32(p+at+4),root=u32(p+at+8),layer=u32(p+at+12),n=u32(p+at+16);at+=20;
   if(lo>hi||hi>127||root>127||layer>1||n<2||n>44100*45u||size_t(n)*4>bytes-at)return false;
   for(uint32_t k=lo;k<=hi;k++){if(covered[layer][k])return false;covered[layer][k]=true;}
   Zone z;z.lo=int(lo);z.hi=int(hi);z.root=int(root);z.layer=int(layer);z.pcm.resize(size_t(n)*2);float peak=0;
   for(size_t k=0;k<z.pcm.size();k++){uint16_t raw=uint16_t(p[at+2*k])|(uint16_t(p[at+2*k+1])<<8);int v=raw<32768?int(raw):int(raw)-65536;z.pcm[k]=int16_t(v);peak=std::max(peak,std::abs(float(v))/32768.f);}
   at+=size_t(n)*4;z.trim=std::min(4.f,.90f/std::max(.01f,peak));result.push_back(std::move(z));
  }
  if(at!=bytes)return false;
  for(int l=0;l<2;l++)for(int n=21;n<=108;n++)if(!covered[l][n])return false;
  reset();zones=std::move(result);for(auto& x:map)x.fill(nullptr);for(auto& z:zones)for(int n=z.lo;n<=z.hi;n++)map[z.layer][n]=&z;
  setup();return true;
 }
 bool ready()const{return !zones.empty();}
 size_t zoneCount() const {return zones.size();}
 void setRate(unsigned rate){sampleRate=std::clamp(rate,8000u,192000u);setup();reset();}
 void reset(){for(auto& v:voices)v={};sustain.fill(false);soft.fill(0);delay.fill({});cursor=0;limiter=1;dropped=0;room.fill({});roomCursor=0;roomTone={};roomBass={};for(auto& f:eq)f.clear();}
 unsigned active()const{unsigned n=0;for(auto& v:voices)if(v.alive)n++;return n;}
 uint64_t lost()const{return dropped;}
 void event(int status,int a,int b){
  int command=status&0xf0,ch=status&15;if(a<0||a>127||b<0||b>127)return;
  if(command==0xb0){
   if(a==64){bool next=b>=64;if(sustain[ch]&&!next)for(auto& v:voices)if(v.alive&&v.channel==ch&&!v.held)release(v,.16f);sustain[ch]=next;}
   else if(a==67)soft[ch]=b/127.f;
   else if(a==120||a==123){for(auto& v:voices)if(v.alive&&v.channel==ch)release(v,.008f);sustain[ch]=false;}
   else if(a==121){sustain[ch]=false;soft[ch]=0;for(auto& v:voices)if(v.alive&&v.channel==ch&&!v.held)release(v,.08f);}
   return;
  }
  if(command==0x80||(command==0x90&&b==0)){for(auto& v:voices)if(v.alive&&v.note==a&&v.channel==ch&&v.held){v.held=false;if(!sustain[ch])release(v);}return;}
  if(command!=0x90||a<21||a>108)return;
  const Zone* lo=map[0][a];const Zone* hi=map[1][a];if(!lo||!hi)return;
  for(auto& v:voices)if(v.alive&&v.note==a&&v.channel==ch&&v.held)release(v,.025f);
  Voice* v=nullptr;for(auto& x:voices)if(!x.alive){v=&x;break;}
  if(!v){for(auto& x:voices)if(x.releasing&&x.gain<.00015f){v=&x;break;}}
  if(!v){++dropped;return;}
  float vel=b/127.f,position=std::clamp((a-64)/43.f,-1.f,1.f)*(a<48?.19f:.37f);
  // Two real recordings, progressively crossfaded only in the transition.
  // Most played notes use exactly one sample, and the actual soft recording
  // carries the felt-like attack. No artificial detuned double is introduced.
  float hard=smooth((b-70.f-12.f*soft[ch])/26.f);
  float fundamental=440.f*std::exp2((a-69)/12.f);
  float hz=std::max(fundamental*1.65f,(1450.f+vel*3750.f)*(1.f-.26f*soft[ch]));
  *v={};v->note=a;v->channel=ch;v->held=true;v->alive=true;
  if(hard<1)v->low={lo,0,44100.0/sampleRate*std::exp2((a-lo->root)/12.0),std::sqrt(1-hard)};
  if(hard>0)v->high={hi,0,44100.0/sampleRate*std::exp2((a-hi->root)/12.0),std::sqrt(hard)};
  v->target=.48f*std::pow(vel,1.35f)*(1.f-.24f*soft[ch]);
  v->attack=v->target/(sampleRate*(.004f+.0035f*(1-vel)));
  v->coef=1-std::exp(-2*pi*hz/sampleRate);
  v->left=std::cos((position+1)*pi/4)*1.41421356f;v->right=std::sin((position+1)*pi/4)*1.41421356f;
  v->width=.35f+.48f*smooth((a-33)/36.f);
 }
 void panic(){for(auto& v:voices)if(v.alive)release(v,.005f);sustain.fill(false);}
 void render(float* out,int frames){
  for(int i=0;i<frames;i++){
   Stereo x{};
   for(auto& v:voices){if(!v.alive)continue;
    Stereo a=v.low.next(),b=v.high.next();if(!v.low.zone&&!v.high.zone){v={};continue;}
    if(v.releasing)v.gain*=v.release;else v.gain=std::min(v.target,v.gain+v.attack);
    if(v.releasing&&v.gain<.00008f){v={};continue;}
    v.pole1.l+=v.coef*(a.l+b.l-v.pole1.l);v.pole1.r+=v.coef*(a.r+b.r-v.pole1.r);
    v.pole2.l+=v.coef*(v.pole1.l-v.pole2.l);v.pole2.r+=v.coef*(v.pole1.r-v.pole2.r);
    float mid=.5f*(v.pole2.l+v.pole2.r),side=.5f*(v.pole2.l-v.pole2.r)*v.width;
    x.l+=(mid+side)*v.gain*v.left;x.r+=(mid-side)*v.gain*v.right;
   }
   for(auto& f:eq)x=f.process(x);
   // Two close stereo perspectives: actual stereo recording plus diffuse,
   // band-limited early reflections. No feedback loop and no dry latency.
   roomTone.l+=roomCoef*(x.l-roomTone.l);roomTone.r+=roomCoef*(x.r-roomTone.r);
   roomBass.l+=roomBassCoef*(roomTone.l-roomBass.l);roomBass.r+=roomBassCoef*(roomTone.r-roomBass.r);
   room[roomCursor]={roomTone.l-roomBass.l,roomTone.r-roomBass.r};
   const auto a=room[(roomCursor-taps[0])&roomMask],b=room[(roomCursor-taps[1])&roomMask],c=room[(roomCursor-taps[2])&roomMask],d=room[(roomCursor-taps[3])&roomMask];
   x.l+=.10f*a.l+.065f*b.r+.035f*c.l+.028f*d.r;
   x.r+=.10f*b.r+.065f*a.l+.035f*d.r+.028f*c.l;roomCursor=(roomCursor+1)&roomMask;
   // Same verified stereo-linked 64-frame lookahead as the prototype.
   const Stereo old=delay[cursor];float peak=std::max(std::abs(x.l),std::abs(x.r));
   for(const auto& z:delay)peak=std::max(peak,std::max(std::abs(z.l),std::abs(z.r)));
   float target=std::min(1.f,.78f/std::max(1e-8f,peak));limiter=std::min(target,1-(1-limiter)*releaseCoef);
   delay[cursor]=x;cursor=(cursor+1)%look;out[2*i]=old.l*limiter;out[2*i+1]=old.r*limiter;
  }
 }
};
}
