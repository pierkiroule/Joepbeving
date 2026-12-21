#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace organique {
// Stereo, pi are declared by PianoCore before this file is included.
struct MechanicalSample {unsigned type=0,key=0;std::vector<int16_t> pcm;};
struct MechanicalBank {
 unsigned rate=44100;
 std::vector<MechanicalSample> samples;
 std::array<std::array<const MechanicalSample*,128>,4> keys{};
 std::array<std::array<const MechanicalSample*,2>,2> pedals{};
 static uint32_t u32(const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
 static std::shared_ptr<const MechanicalBank> load(const uint8_t* p,size_t bytes){
  if(bytes<16||std::memcmp(p,"OMEC",4)||u32(p+4)!=1||u32(p+8)!=161||u32(p+12)!=44100)return {};
  auto b=std::make_shared<MechanicalBank>();b->samples.reserve(161);size_t at=16;
  for(unsigned i=0;i<161;i++){
   if(at+12>bytes)return {};auto type=u32(p+at),key=u32(p+at+4),n=u32(p+at+8);at+=12;
   if(type>5||!n||n>44100*12u||size_t(n)*4>bytes-at)return {};
   if((type==0&&(key<21||key>108))||(type>=1&&type<=3&&(key<21||key>87||(key-21)%3))||(type>=4&&key>1))return {};
   MechanicalSample s;s.type=type;s.key=key;s.pcm.resize(size_t(n)*2);
   for(size_t j=0;j<s.pcm.size();j++){uint16_t v=uint16_t(p[at+2*j])|(uint16_t(p[at+2*j+1])<<8);s.pcm[j]=int16_t(v<32768?int(v):int(v)-65536);}
   at+=size_t(n)*4;b->samples.push_back(std::move(s));
  }
  if(at!=bytes)return {};
  for(auto& s:b->samples){
   if(s.type<4){if(b->keys[s.type][s.key])return {};b->keys[s.type][s.key]=&s;}
   else {if(b->pedals[s.type-4][s.key])return {};b->pedals[s.type-4][s.key]=&s;}
  }
  for(unsigned n=21;n<=108;n++)if(!b->keys[0][n])return {};
  for(unsigned t=1;t<=3;t++){
   for(unsigned root=21;root<=87;root+=3)if(!b->keys[t][root])return {};
   for(unsigned n=21;n<=88;n++){unsigned root=21+std::min(22u,(n-21+1)/3)*3;b->keys[t][n]=b->keys[t][root];}
  }
  for(auto& r:b->pedals)for(auto s:r)if(!s)return {};
  return b;
 }
};
class Mechanics {
 struct Aux {
  const MechanicalSample* s=nullptr;double pos=0,step=1;float gain=0,ramp=0,rampStep=0,fade=1,cut=1;
  int ch=0,kind=0;Stereo state{};float pan=0,hold=0;
 };
 std::shared_ptr<const MechanicalBank> bank;
 std::array<Aux,64> voices{};
 struct Key {uint64_t at=0;int velocity=0;};
 std::array<std::array<Key,128>,16> held{};
 std::array<int,16> pedal{};
 std::array<unsigned,2> pedalVariant{};
 uint64_t frame=0,lastPedal=0;unsigned rate=48000;
 float scale=1,level=1,targetLevel=1,hp=0;double tuningRatio=1.,noisePitch=1.;float spread=.5f,spreadTarget=.5f;Stereo infra{};uint64_t triggered=0;
 float noiseTilt=1,noiseCut=1;
 static float coeff(float hz,unsigned sr){return 1-std::exp(-2*3.14159265358979323846f*hz/sr);}
 void fire(const MechanicalSample* s,int ch,int kind,int note,float gain,float skip=0,float attack=.003f,float cutoff=5500,float pitch=0,float hold=0){
  if(!s||s->pcm.size()<4||gain<.00005f)return;
  Aux* a=nullptr;for(auto& x:voices)if(!x.s){a=&x;break;}if(!a)return; // auxiliary sounds are never allowed to steal notes
  double pos=skip*bank->rate;if(pos>=s->pcm.size()/2-1)return;
  const double base=(kind==1||kind==2)?std::exp2((note-int(s->key))/12.0)*tuningRatio:noisePitch;
  a->s=s;a->pos=pos;a->step=double(bank->rate)/rate*base*std::exp2(double(pitch)/12.0);
  a->gain=gain*scale;a->ramp=0;a->rampStep=1.f/std::max(1.f,attack*rate);
  a->fade=1;a->cut=coeff(cutoff,rate);a->ch=ch;a->kind=kind;a->state={};a->hold=hold*rate;
  a->pan=kind>=3?-.07f:std::clamp((note-64)/44.f,-1.f,1.f)*.35f;triggered++;
 }
 void fadeKind(int ch,int kind,float seconds){for(auto& a:voices)if(a.s&&a.ch==ch&&a.kind==kind)a.fade=std::min(a.fade,std::exp(-1.f/(rate*seconds)));}
public:
 bool load(const uint8_t* p,size_t bytes){auto b=MechanicalBank::load(p,bytes);if(!b)return false;bank=std::move(b);reset();return true;}
 bool ready()const{return bool(bank);}
 size_t count()const{return bank?bank->samples.size():0;}
 uint64_t events()const{return triggered;}
 unsigned active()const{unsigned n=0;for(auto& a:voices)if(a.s)n++;return n;}
 void shareFrom(const Mechanics& m){bank=m.bank;}
 void setRate(unsigned sr,bool studio){rate=sr;scale=studio?.38f/.60f:1;hp=coeff(24,rate);reset();}
 void setTuning(double ratio){
  const double change=ratio/tuningRatio;
  for(auto& a:voices)if(a.s&&(a.kind==1||a.kind==2))a.step*=change;
  tuningRatio=ratio;
 }
 void setDesign(float space,float pitch){spreadTarget=std::clamp(space,0.f,1.f);
  const double next=std::exp2(pitch/12.),change=next/noisePitch;
  for(auto& a:voices)if(a.s&&(a.kind==0||a.kind>=3))a.step*=change;noisePitch=next;
 }
 // Felt swallows the action: quieter, darker key and damper noises.
 void setFelt(float felt){const float f=std::clamp(felt,0.f,1.f);noiseTilt=1.f-.30f*f;noiseCut=1.f-.45f*f;}
 void setLevel(float v){targetLevel=std::clamp(v,0.f,1.8f);}
 void reset(){for(auto& v:voices)v={};for(auto& ch:held)ch.fill({});pedal.fill(0);pedalVariant.fill(0);frame=0;lastPedal=0;infra={};level=targetLevel;spread=spreadTarget;triggered=0;}
 void panic(){for(auto& a:voices)if(a.s)a.fade=std::exp(-1.f/(rate*.006f));for(auto& ch:held)ch.fill({});pedal.fill(0);}
 void clearChannel(int ch){for(auto& a:voices)if(a.s&&a.ch==ch)a.fade=std::exp(-1.f/(rate*.008f));held[ch].fill({});pedal[ch]=0;}
 void noteOn(int ch,int note,int vel,float tilt=1){
  if(!bank)return;held[ch][note]={frame,vel};
  const float v=vel/127.f;
  // The key reaches the bottom of its stroke: a real action thump, taken from
  // the recorded key-return noise, lowered and shortened so it reads as the
  // strike and not as the release.
  fire(bank->keys[0][note],ch,0,note,(.008f+.026f*std::sqrt(v))*(note<48?1.15f:1.f)*noiseTilt*tilt,
       0,.0012f,1250*noiseCut,-4.f,.075f);
  // Subtle sympathetic-string approximation: the transient is removed
  // from real recorded string tails, with the damper pedal opening them.
  if(pedal[ch]>=64&&note<=88){
   const float strength=(.035f+.035f*(pedal[ch]-64)/63.f)*std::pow(v,1.1f);
   fire(bank->keys[1][note],ch,2,note,strength,.055f,.040f,3600);
   if(note+12<=88)fire(bank->keys[1][note+12],ch,2,note+12,strength*.34f,.070f,.060f,4400);
  }
 }
 void noteOff(int ch,int note,int releaseVelocity){
  if(!bank)return;const auto k=held[ch][note];held[ch][note]={};if(!k.velocity)return;
  const float age=(frame-k.at)/float(rate),v=k.velocity/127.f,rv=releaseVelocity/127.f;
  // Actual hammer/key return, independent of whether the strings are
  // still ringing under sustain. The sample is not pitch shifted.
  const float gain=(.018f+.035f*std::sqrt(v))*(.82f+.18f*rv)*std::exp(-.10f*std::min(age,8.f))*noiseTilt;
  fire(bank->keys[0][note],ch,0,note,gain,0,.0035f,(3700+2000*v)*noiseCut);
 }
 void damp(int ch,int note,int vel,float age,float half){
  if(!bank||note<21||note>88)return;
  const int layer=vel<=30?1:vel<=44?2:3;
  const float decay=layer==1?2.f:layer==2?7.f:note>=60?8.f:6.f;
  const float dynamic=.40f+.60f*vel/127.f;
  // Heavier dampers land harder in the bass.
  const float weight=1.f+.35f*std::clamp((60.f-note)/40.f,0.f,1.f);
  const float gain=.17f*dynamic*std::pow(10.f,-std::min(age,6.f)*decay/20.f)*(1-.60f*half)*weight*noiseTilt;
  // Real recorded string release, not an added detuned piano.
  fire(bank->keys[layer][note],ch,1,note,gain,0,.0025f,4800*noiseCut);
 }
 void pedalMove(int ch,int value){
  if(!bank)return;const int old=pedal[ch];pedal[ch]=value;
  if(old<64&&value>=64){
   fadeKind(ch,4,.015f);const auto i=pedalVariant[0]++%2;
   fire(bank->pedals[0][i],ch,3,45,.024f*noiseTilt,0,.005f,2200*noiseCut);
  }else if(old>=64&&value<64){
   fadeKind(ch,2,.10f);fadeKind(ch,3,.055f);const auto i=pedalVariant[1]++%2;
   fire(bank->pedals[1][i],ch,4,45,.027f*noiseTilt,0,.004f,2800*noiseCut);
  }else if(std::abs(value-old)>=6&&frame>lastPedal+rate/25){
   // Half-pedal travel: the felt damper slides on the strings.
   lastPedal=frame;const int dir=value<64?1:0;const auto i=pedalVariant[dir]++%2;
   fire(bank->pedals[dir][i],ch,dir?4:3,45,.009f*noiseTilt,0,.004f,1900*noiseCut);
  }
 }
 Stereo next(){
  ++frame;Stereo sum{};if(!bank)return sum;spread+=.002f*(spreadTarget-spread);
  for(auto& a:voices){
   if(!a.s)continue;const auto& pcm=a.s->pcm;const size_t n=pcm.size()/2,i=size_t(a.pos);
   if(i+1>=n||a.gain<.000015f){a={};continue;}
   const float f=float(a.pos-i),tail=std::min(1.f,float(n-i-1)/float(bank->rate*.015));
   a.ramp=std::min(1.f,a.ramp+a.rampStep);a.gain*=a.fade;
   if(a.hold>0.f){a.hold-=1.f;if(a.hold<=0.f)a.fade=std::exp(-1.f/(rate*.010f));}
   const float g=a.gain*a.ramp*tail/32768.f;
   Stereo v{(pcm[2*i]+(pcm[2*i+2]-pcm[2*i])*f)*g,(pcm[2*i+1]+(pcm[2*i+3]-pcm[2*i+1])*f)*g};
   a.pos+=a.step;
   a.state.l+=a.cut*(v.l-a.state.l);a.state.r+=a.cut*(v.r-a.state.r);
   const float mid=.5f*(a.state.l+a.state.r),side=.5f*(a.state.l-a.state.r)*(.95f*spread);
   sum.l+=(mid+side)*(1-a.pan*spread);sum.r+=(mid-side)*(1+a.pan*spread);
  }
  // Preserve foreground detail; remove only excess infra-low motion.
  // Gentle bound on mechanical bus prevents a dense chord's releases
  // from producing disproportionately loud knocks.
  infra.l+=hp*(sum.l-infra.l);infra.r+=hp*(sum.r-infra.r);
  level+=.002f*(targetLevel-level);
  sum.l=(sum.l-infra.l)*level;sum.r=(sum.r-infra.r)*level;
  sum.l=sum.l/(1+std::abs(sum.l)*3);sum.r=sum.r/(1+std::abs(sum.r)*3);
  return sum;
 }
};
}
