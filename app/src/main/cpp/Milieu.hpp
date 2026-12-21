#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace organique {
// Milieu vivant: small, immutable mono snippets at 16 kHz. No allocation,
// locks, filesystem, looping or microphone access on the audio thread.
class Milieu {
 struct Clip {unsigned category;std::vector<int16_t> pcm;};
 using Bank=std::vector<Clip>;
 std::shared_ptr<const Bank> factory,personal;
 struct Voice {
  const Clip* clip=nullptr;
  float pos=0,step=1,gain=0,l=0,r=0,low=0,coef=0;
  float z1=0,z2=0,a1=0,a2=0,ring=0,fade=1;
 };
 std::array<Voice,4> voices{};
 // Independent one-shot preview, never fed to the generative voice pool.
 // Two slots allow a short crossfade when another grain is selected.
 struct Audition {const Clip* clip=nullptr;float pos=0,fade=1;bool stopping=false;};
 std::array<Audition,2> auditions{};
 unsigned auditionIndex=0;

 unsigned sr=48000,mask=0,lastNote=60,velocity=64;
 float presence=0,vitality=0,resonance=0,level=0,activity=0,duck=1,glide=0,decay=0;
 uint32_t code=0,rng=0x5b215e7bu;
 uint64_t frame=0,last=0,next=0,count=0;
 bool playing=false;
 float random(){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return float(rng&65535u)/65536.f;}
 static unsigned u32(const uint8_t* p){return unsigned(p[0])|(unsigned(p[1])<<8)|(unsigned(p[2])<<16)|(unsigned(p[3])<<24);}
 static std::shared_ptr<const Bank> decode(const uint8_t* p,size_t n,bool user){
  if(!p||n<8||n>1500000||std::memcmp(p,"MVG1",4))return {};
  unsigned total=u32(p+4);if(!total||total>(user?12u:64u))return {};
  auto b=std::make_shared<Bank>();size_t at=8;
  for(unsigned i=0;i<total;i++){
   if(n-at<8)return {};unsigned cat=u32(p+at),size=u32(p+at+4);at+=8;
   if(cat>(user?4u:3u)||(user&&cat!=4)||size<480||size>16000||size>(n-at)/2)return {};
   Clip c{cat,{}};c.pcm.resize(size);
   for(unsigned j=0;j<size;j++){const unsigned v=unsigned(p[at+2*j])|(unsigned(p[at+2*j+1])<<8);c.pcm[j]=int16_t(v);}
   at+=2*size;b->push_back(std::move(c));
  }
  return at==n?b:nullptr;
 }
 void spawn(int tuning){
  std::array<const Clip*,76> options{};unsigned n=0;
  auto add=[&](const std::shared_ptr<const Bank>& b){if(b)for(auto& c:*b)if(mask&(1u<<c.category))options[n++]=&c;};
  add(factory);add(personal);if(!n)return;
  Voice* v=nullptr;for(auto& x:voices)if(!x.clip){v=&x;break;}if(!v)return;
  // First choose a selected family uniformly, then a recording.
  unsigned available=0;for(unsigned i=0;i<n;i++)available|=1u<<options[i]->category;
  std::array<unsigned,5> cats{};unsigned nc=0;for(unsigned i=0;i<5;i++)if(available&(1u<<i))cats[nc++]=i;
  const unsigned cat=cats[unsigned(random()*nc)];
  unsigned m=0;for(unsigned i=0;i<n;i++)if(options[i]->category==cat)options[m++]=options[i];
  *v={};v->clip=options[unsigned(random()*m)];
  v->step=16000.f/sr*(.78f+.45f*random());
  const float pan=(random()-.5f)*1.48f;
  v->l=std::sqrt(.5f*(1-pan));v->r=std::sqrt(.5f*(1+pan));
  v->gain=(.14f+.12f*random())*(.70f+.30f*velocity/127.f);
  // A soft low-pass leaves the piano's hammer and upper register in front.
  v->coef=1-std::exp(-2*pi*(cat==1?2300.f:3100.f)/sr);
  // A damped resonant filter tuned strictly to an octave of the last played
  // MIDI pitch, at the selected diapason. No added autonomous melody.
  float hz=tuning*std::exp2((int(lastNote)-69)/12.f);
  while(hz<150)hz*=2;while(hz>600)hz*=.5f;
  float radius=std::exp(-1.f/(sr*.018f));
  v->a1=2*radius*std::cos(2*pi*hz/sr);v->a2=-radius*radius;
  v->ring=(1-radius)*.70f;
  ++count;
 }
public:
 bool loadFactory(const uint8_t* p,size_t n){auto b=decode(p,n,false);if(!b)return false;clear();factory=std::move(b);return true;}
 bool loadPersonal(const uint8_t* p,size_t n){if(!n){clear();personal.reset();return true;}auto b=decode(p,n,true);if(!b)return false;clear();personal=std::move(b);return true;}
 void shareFactory(const Milieu& other){factory=other.factory;}
 unsigned factoryCount()const{return factory?factory->size():0;}
 unsigned personalCount()const{return personal?personal->size():0;}
 uint64_t generated()const{return count;}
 void setRate(unsigned rate){sr=rate;glide=1-std::exp(-1.f/(sr*.045f));decay=std::exp(-1.f/(sr*.52f));clear();}
 void set(uint32_t value){
  if(code==value)return;code=value;mask=code&31;
  presence=std::min(100u,(code>>5)&127u)/100.f;
  vitality=std::min(100u,(code>>12)&127u)/100.f;
  resonance=std::min(100u,(code>>19)&127u)/100.f;
  if(!mask||!presence){playing=false;next=0;}
  for(auto& v:voices)if(v.clip&&!(mask&(1u<<v.clip->category)))v.fade=0.999f;
 }
 bool audition(unsigned category,unsigned ordinal){
  if(category>4)return false;
  const auto& bank=category==4?personal:factory;if(!bank)return false;
  const Clip* clip=nullptr;for(const auto& c:*bank)if(c.category==category){if(!ordinal--){clip=&c;break;}}
  if(!clip)return false;
  stopAudition();auditionIndex=1-auditionIndex;auditions[auditionIndex]={clip,0,1,false};return true;
 }
 void stopAudition(){for(auto& a:auditions)a.stopping=true;}
 // Dry, centred, original pitch. Preview has its own gain and envelope;
 // presence, resonator, ambient scheduler and studio export are unaffected.
 float auditionSample(){
  float out=0;
  for(auto& a:auditions)if(a.clip){
   const auto& d=a.clip->pcm;const unsigned p=unsigned(a.pos);
   if(p+1>=d.size()||a.fade<=0){a={};continue;}
   const float t=a.pos-p;
   const float env=std::min({1.f,a.pos/96.f,(d.size()-1-a.pos)/128.f});
   out+=(d[p]+t*(float(d[p+1])-d[p]))/32768.f*env*a.fade*.72f;
   a.pos+=16000.f/sr;if(a.stopping)a.fade=std::max(0.f,a.fade-1.f/(sr*.006f));
  }
  return std::clamp(out,-.72f,.72f);
 }
 void clear(){auditions.fill({});auditionIndex=0;voices.fill({});rng=0x5b215e7bu;frame=last=next=count=0;playing=false;activity=0;duck=1;level=0;}
 void panic(){stopAudition();playing=false;next=0;for(auto& v:voices)if(v.clip)v.fade=.995f;}
 void note(int note,int vel){
  if(!mask||!presence)return;
  lastNote=note;velocity=vel;last=frame;activity=std::min(1.f,activity+.30f);duck=.20f;
  if(!playing){playing=true;next=frame+unsigned(sr*(.15f+.18f*random()));}
 }
 Stereo process(float piano,int tuning,bool studio){
  // Truly bypassed when disabled and all old grains have faded out.
  if(!mask&&!playing&&level<1e-6f)return {};
  ++frame;
  const float wanted=(mask&&playing)?presence:0;
  level+=(wanted-level)*glide;activity*=decay;
  duck+=(1-duck)*glide*.30f;
  if(playing&&frame-last>uint64_t(sr*1.35f)){playing=false;next=0;}
  if(playing&&frame>=next){
   spawn(tuning);
   const float interval=(1.65f-1.05f*vitality)*(.75f+.65f*random())*(1+.9f*activity);
   next=frame+unsigned(sr*interval);
  }
  Stereo out{};
  for(auto& v:voices)if(v.clip){
   const auto& d=v.clip->pcm;unsigned p=unsigned(v.pos);
   if(p+1>=d.size()||v.gain<1e-5f){v={};continue;}
   const float t=v.pos-p;
   float x=(d[p]+t*(float(d[p+1])-d[p]))/32768.f;
   const float env=std::min({1.f,v.pos/240.f,(d.size()-1-v.pos)/320.f});
   v.pos+=v.step;v.gain*=v.fade;
   v.low+=v.coef*(x-v.low);
   float ring=v.low*v.ring+v.a1*v.z1+v.a2*v.z2;ring=std::clamp(ring,-1.f,1.f);v.z2=v.z1;v.z1=ring;
   float y=(v.low*(1-.38f*resonance)+ring*.50f*resonance)*env*v.gain;
   out.l+=y*v.l;out.r+=y*v.r;
  }
  const float scale=level*duck/(1+3.0f*std::abs(piano))*(studio?.54f:1.f);
  return {out.l*scale,out.r*scale};
 }
};
}
