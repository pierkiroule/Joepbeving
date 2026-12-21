#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace organique {
constexpr float pi=3.14159265358979323846f;
struct Zone { int lo=0,hi=0,root=0; std::vector<float> sample; };
struct Voice {
 const Zone* zone=nullptr; int note=-1,channel=0; bool held=false,releasing=false;
 float pos=0,step=1,gain=0,target=0,release=0,lp=0,body=0,coef=0,bodyCoef=0,left=0,right=0;
};
// No allocations, locks or I/O after loading. A voice is retired only after
// its envelope has faded or its natural sample has ended.
class PianoCore {
 std::vector<Zone> zones;
 std::array<Voice,64> voices{};
 std::array<bool,16> sustain{};
 std::array<float,16> soft{};
 unsigned sampleRate=48000;
 static constexpr int look=64;
 std::array<float,look> delayL{},delayR{}; unsigned cursor=0;
 float limiter=1,releaseCoef=.999f;
 uint64_t dropped=0;
 static uint32_t u32(const uint8_t* p) { return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24); }
 void release(Voice& v,float seconds=.15f){ if(v.zone){v.held=false;v.releasing=true;v.release=std::exp(-1.f/(sampleRate*seconds));} }
public:
 bool load(const uint8_t* p,size_t bytes) {
  if(bytes<12||std::memcmp(p,"OPNO",4)!=0||u32(p+4)!=1) return false;
  uint32_t count=u32(p+8); if(count<1||count>128)return false;
  size_t at=12;std::vector<Zone> result;result.reserve(count);std::array<bool,128> covered{};
  for(uint32_t i=0;i<count;i++){
   if(at+16>bytes)return false;
   uint32_t lo=u32(p+at),hi=u32(p+at+4),root=u32(p+at+8),n=u32(p+at+12);at+=16;
   if(lo>hi||hi>127||root<lo||root>hi||n<2||n>44100*45u||size_t(n)*2>bytes-at)return false;
   for(uint32_t k=lo;k<=hi;k++){if(covered[k])return false;covered[k]=true;}
   Zone z;z.lo=int(lo);z.hi=int(hi);z.root=int(root);z.sample.resize(n);float peak=0;
   for(uint32_t k=0;k<n;k++){uint16_t raw=uint16_t(p[at+2*k])|(uint16_t(p[at+2*k+1])<<8);float x=(raw<32768?float(raw):float(int(raw)-65536))/32768.f;z.sample[k]=x;peak=std::max(peak,std::abs(x));}
   at+=size_t(n)*2;float trim=std::min(10.f,.82f/std::max(.001f,peak));
   for(uint32_t k=0;k<n;k++)z.sample[k]*=trim*std::min(1.f,float(n-1-k)/1323.f);
   result.push_back(std::move(z));
  }
  if(at!=bytes)return false;
  for(int n=21;n<=108;n++)if(!covered[n])return false;
  reset();zones=std::move(result);return true;
 }
 bool ready()const{return !zones.empty();}
 void setRate(unsigned rate){sampleRate=std::max(8000u,rate);releaseCoef=std::exp(-1.f/(sampleRate*.075f));reset();}
 void reset(){for(auto& v:voices)v={};sustain.fill(false);soft.fill(0);delayL.fill(0);delayR.fill(0);cursor=0;limiter=1;dropped=0;}
 unsigned active()const{unsigned n=0;for(auto& v:voices)if(v.zone)n++;return n;}
 uint64_t lost()const{return dropped;}
 void event(int status,int a,int b){
  int command=status&0xf0,ch=status&15;if(a<0||a>127||b<0||b>127)return;
  if(command==0xb0){
   if(a==64){bool next=b>=64;if(sustain[ch]&&!next)for(auto& v:voices)if(v.zone&&v.channel==ch&&!v.held)release(v,.25f);sustain[ch]=next;}
   else if(a==67)soft[ch]=b/127.f;
   else if(a==120||a==123){for(auto& v:voices)if(v.zone&&v.channel==ch)release(v,.008f);sustain[ch]=false;}
   else if(a==121){sustain[ch]=false;soft[ch]=0;for(auto& v:voices)if(v.zone&&v.channel==ch&&!v.held)release(v,.08f);}
   return;
  }
  if(command==0x80||(command==0x90&&b==0)){for(auto& v:voices)if(v.zone&&v.note==a&&v.channel==ch&&v.held){v.held=false;if(!sustain[ch])release(v);}return;}
  if(command!=0x90||a<21||a>108)return;
  for(auto& v:voices)if(v.zone&&v.note==a&&v.channel==ch&&v.held)release(v,.025f);
  const Zone* zone=nullptr;for(auto& z:zones)if(z.lo<=a&&a<=z.hi){zone=&z;break;}if(!zone)return;
  Voice* v=nullptr;for(auto& x:voices)if(!x.zone){v=&x;break;}
  if(!v){for(auto& x:voices)if(x.releasing&&x.gain<.00015f){v=&x;break;}}
  if(!v){++dropped;return;}
  float vel=b/127.f,position=std::clamp((a-64)/43.f,-1.f,1.f)*(a<48?.34f:.70f);
  float hz=(1600.f+vel*4700.f)*(1.f-.35f*soft[ch]);
  *v={};v->zone=zone;v->note=a;v->channel=ch;v->held=true;
  v->step=44100.f/sampleRate*std::exp2((a-zone->root)/12.f);
  v->target=.24f*std::pow(vel,1.08f)*(1.f-.24f*soft[ch]);
  v->coef=1-std::exp(-2*pi*hz/sampleRate);v->bodyCoef=1-std::exp(-2*pi*240.f/sampleRate);
  v->left=std::cos((position+1)*pi/4);v->right=std::sin((position+1)*pi/4);
 }
 void panic(){for(auto& v:voices)if(v.zone)release(v,.005f);sustain.fill(false);}
 void render(float* out,int frames){
  const float attackStep=1.f/(sampleRate*.006f);
  for(int i=0;i<frames;i++){
   float l=0,r=0;
   for(auto& v:voices){if(!v.zone)continue;const auto& data=v.zone->sample;unsigned p=unsigned(v.pos);
    if(p+1>=data.size()){v={};continue;}
    float frac=v.pos-p,x=data[p]+(data[p+1]-data[p])*frac;v.pos+=v.step;
    if(v.releasing)v.gain*=v.release;else v.gain=std::min(v.target,v.gain+v.target*attackStep);
    if(v.releasing&&v.gain<.00008f){v={};continue;}
    v.lp+=v.coef*(x-v.lp);v.body+=v.bodyCoef*(v.lp-v.body);float s=(v.lp*.94f+v.body*.46f)*v.gain;
    l+=s*v.left;r+=s*v.right;
   }
   // Stereo-linked lookahead of 64 frames (~1.33 ms at 48 kHz). Linear gain,
   // never a wave shaper. Include both the delayed sample and future window.
   float dl=delayL[cursor],dr=delayR[cursor],peak=std::max(std::abs(l),std::abs(r));
   for(int k=0;k<look;k++)peak=std::max(peak,std::max(std::abs(delayL[k]),std::abs(delayR[k])));
   float target=std::min(1.f,.78f/std::max(1e-8f,peak));
   limiter=std::min(target,1-(1-limiter)*releaseCoef);
   delayL[cursor]=l;delayR[cursor]=r;cursor=(cursor+1)%look;
   out[2*i]=dl*limiter;out[2*i+1]=dr*limiter;
  }
 }
};
}
