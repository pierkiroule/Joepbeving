#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <memory>

namespace organique {
constexpr float pi=3.14159265358979323846f;
struct Stereo {float l=0,r=0;};
}
#include "Voicing.hpp"
#if defined(__SSE__)
#include <xmmintrin.h>
#endif
#include "Mechanics.hpp"
#include "SoundDesign.hpp"
#include "Resonance.hpp"
#include "Room.hpp"
#include "Ambience.hpp"
#include "Milieu.hpp"
namespace organique {
struct Zone {int lo=0,hi=0,root=0,layer=0; std::vector<int16_t> pcm;float trim=1;};
struct Sample {
 const Zone* zone=nullptr;double pos=0,step=1;float weight=0;
 // Eight-tap windowed sinc, table driven. The 44.1 kHz bank is played at 48 kHz,
 // so every note is resampled and the interpolator is in the signal path of
 // every voice: a four-point cubic measured -24 dB of error at 10 kHz and -12 dB
 // at 15 kHz against an analytic sine, which is a haze sitting on the top of the
 // whole instrument. The eight-tap Blackman sinc takes those to -56, -42 and
 // -19 dB for four more multiply-adds per channel, and the table means no
 // transcendental function runs in the callback. Below the fourth sample the kernel has no room
 // to reach backwards, so the cubic covers the first few microseconds.
 static constexpr int phases=256,taps=8;
 static const float* table(){
  static const std::vector<float> t=[]{
   std::vector<float> w(size_t(phases)*taps);
   for(int k=0;k<phases;k++){
    const double frac=double(k)/phases;double sum=0;
    for(int i=0;i<taps;i++){
     const double x=frac+3.0-i;
     const double sinc=std::abs(x)<1e-9?1.0:std::sin(pi*x)/(pi*x);
     const double win=.42+.5*std::cos(pi*x/4.0)+.08*std::cos(2*pi*x/4.0);
     const double v=sinc*win;w[size_t(k)*taps+i]=float(v);sum+=v;
    }
    for(int i=0;i<taps;i++)w[size_t(k)*taps+i]/=float(sum);
   }
   return w;
  }();
  return t.data();
 }
 Stereo cubic(size_t p,float t,float scale)const{
  const auto& d=zone->pcm;
  const int16_t* a=&d[2*(p?p-1:p)];const int16_t* b=&d[2*p];const int16_t* c=&d[2*p+2];const int16_t* e=&d[2*p+4];
  const float t2=t*t,t3=t2*t;
  const float w0=-.5f*t3+t2-.5f*t,w1=1.5f*t3-2.5f*t2+1.f,w2=-1.5f*t3+2.f*t2+.5f*t,w3=.5f*t3-.5f*t2;
  return {(w0*a[0]+w1*b[0]+w2*c[0]+w3*e[0])*scale,
          (w0*a[1]+w1*b[1]+w2*c[1]+w3*e[1])*scale};
 }
 Stereo next(){
  if(!zone||weight<=0)return {};
  const auto& d=zone->pcm;const size_t frames=d.size()/2,p=size_t(pos);
  if(p+4>=frames){zone=nullptr;return {};}
  const float t=float(pos-p),fade=std::min(1.f,float(frames-4-p)/2205.f),scale=zone->trim*weight*fade/32768.f;
  pos+=step;
  if(p<4)return cubic(p,t,scale);
  // t can round to exactly 1.0f, which would index one row past the table.
  const int phase=std::min(phases-1,int(t*float(phases)));
  const float* w=table()+size_t(phase)*taps;
  const int16_t* s0=&d[2*(p-3)];
  float l=0,r=0;
  for(int i=0;i<taps;i++){l+=w[i]*s0[2*i];r+=w[i]*s0[2*i+1];}
  return {l*scale,r*scale};
 }
};
struct Voice {
 Sample sample;      // the recorded take nearest to this dynamic
 Sample partner;     // second string of the choir, slightly off pitch
 int note=-1,channel=0;bool held=false,releasing=false,alive=false;
 float gain=0,target=0,attack=0,release=0,coef=0,left=1,right=1,width=1,roomSend=1;
 // The voicing filter is not fixed for the life of a note: it closes as the
 // damper lands. coef glides towards coefTarget exponentially, so there is no
 // state machine and no overshoot.
 float coefTarget=0,coefGlide=1,hz=0;
 int velocity=0;uint64_t began=0;
 Stereo pole1{},pole2{},pole3{};
 // Bright sheen of the felt surface, with its own short envelope.
 float sheenEnv=0,sheenDecay=0,sheenGain=0;
 // Velocity-driven opening of the voice, above 1.2 kHz.
 Stereo presenceLP{};float presenceGain=0,presenceCoef=0;
 float partnerGain=0,partnerInc=0,partnerMax=1;
 double baseStep=1,partnerStep=1;
 float drift=1,driftTarget=1,partnerDrift=1,partnerDriftTarget=1;
 bool feltStage=false;float coef3=1;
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
 std::shared_ptr<const std::vector<Zone>> zones;
 std::array<std::array<const Zone*,128>,3> map{};
 struct KeyInfo {float pitch=1,trim=1;unsigned offset=0;};
 std::array<std::array<KeyInfo,128>,3> keyInfo{};
 // A bank states how many takes it has and where they change. The engine used
 // to know this: three takes for one particular library, at two fixed
 // velocities. Now the bank says it, so a two-take instrument switches once.
 int layerCount=3;std::array<float,3> layerEdges{52.f,86.f,0.f};
 unsigned bankRate=44100;
 std::array<Voice,128> voices{};
 unsigned voiceLimit=64;bool studio=false;
 std::array<bool,16> sustain{};std::array<float,16> soft{};
 std::array<int,16> pedal{};Mechanics mechanics;uint64_t playedFrames=0;
 unsigned sampleRate=48000;int tuningHz=440;double tuningRatio=1.;
 SoundDesign sound{};uint32_t soundCode=defaultSound;ToneDesign tone{};uint32_t toneCode=defaultTone;uint32_t ambienceCode=0;
 float feltOpen=1,feltDarken=0;   // 0..1 voicing, smoothed at note start only
 Sympathetic sympathetic;bool resActive=false;
 struct Particle {Sample sample;float gain=0,level=0,attack=0,decay=0,pan=0,coef=0;Stereo filtered{};int channel=0;};
 std::array<Particle,8> particles{};
 uint64_t motionAt=0,grainAt=0;unsigned motionIndex=0;
 uint32_t rng=0x6a09e667u;
 struct Grain {float env=0,attack=0,decay=0,low=0,high=0,pan=0,amp=0;unsigned age=0;int mode=0;};
 Grain grain{};
 uint64_t particleCount=0,grainCount=0;
 float random(){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return float(rng&65535u)/65535.f;}
 void clearSound(){particles.fill({});motionAt=grainAt=0;motionIndex=0;rng=0x6a09e667u;grain={};particleCount=grainCount=0;}
 void fadeParticles(int channel=-1){for(auto& x:particles)if(x.sample.zone&&(channel<0||x.channel==channel))x.decay=std::min(x.decay,.999f);}
 void generateMotion(){
  if(!sound.motion||!sound.motionAmount||playedFrames<motionAt)return;
  // Only physically held keys: no automatic harmonic progression.
  std::array<const Voice*,128> held{};unsigned n=0;
  for(auto& v:voices)if(v.alive&&v.held&&v.note>=21&&v.note<=108)held[n++]=&v;
  if(n<(sound.motion==2?2u:1u)){motionAt=playedFrames+sampleRate/12;return;}
  std::sort(held.begin(),held.begin()+n,[](auto a,auto b){return a->note<b->note;});
  float amount=sound.motionAmount/100.f;
  motionAt=playedFrames+uint64_t(sampleRate*(sound.motion==2?(.61f-.35f*amount):(.90f-.55f*amount))*(.85f+.30f*random()));
  auto& v=*held[sound.motion==2?(motionIndex++)%n:std::min(n-1,unsigned(random()*n))];
  int note=v.note;if(sound.motion==1&&note<=84)note+=12;
  auto* zone=map[0][note];if(!zone)return;
  Particle* part=nullptr;for(auto& x:particles)if(!x.sample.zone){part=&x;break;}if(!part)return;
  const auto& tuning=keyInfo[0][note];
  *part={};part->channel=v.channel;
  part->sample={zone,double(tuning.offset+(sound.motion==1?bankRate*.045f:0)),double(bankRate)/sampleRate*std::exp2((note-zone->root)/12.)*tuning.pitch*tuningRatio,tuning.trim};
  part->level=(studio?.38f:.60f)*amount*(sound.motion==1?.075f:.16f)*std::sqrt(v.velocity/127.f);
  part->attack=part->level/(sampleRate*(sound.motion==1?.055f:.012f));
  part->decay=std::exp(-1.f/(sampleRate*(sound.motion==1?.48f:.28f)));
  part->pan=std::clamp((note-64)/44.f,-.75f,.75f)*.38f;part->coef=1-std::exp(-2*pi*4100/sampleRate);particleCount++;
 }
 float cutoff(int note,int velocity,int channel)const{
  const float v=velocity/127.f,fundamental=tuningHz*std::exp2((note-69)/12.f);
  // The felt slider is neutral at 50: below it the bank opens up, above it the
  // separate felt pole does the darkening, so the two never double-count.
  // Felted hammers move the whole voice down, not only the extra pole: the
  // board itself is damped by the felt resting on the strings. The pole sits at
  // -2.0 octaves on this bank rather than -1.4: the Osiris takes carry less top
  // than the previous library's, so the same setting left the felted body only
  // 0.61 of the open one where the test asks for 0.60. At -2.0 it measures 0.57
  // and the glisten of the first 128 ms is unchanged.
  return std::min(sampleRate*.45f,std::max(fundamental*1.6f,(1500.f+4600.f*std::pow(v,.75f))*feltOpen
         *std::exp2(-2.0f*feltDarken)*(1.f-.23f*soft[channel])));
 }
 void startGrain(int vel){
  if(!sound.texture||!sound.textureAmount||playedFrames<grainAt||grain.env>.002f)return;
  const float amount=sound.textureAmount/100.f;
  grainAt=playedFrames+uint64_t(sampleRate*(.30f+random()*.55f)*(1.25f-.55f*amount));
  if(grainCount&&random()>.38f+.52f*amount)return;
  grain={};grain.mode=sound.texture;grain.env=1;grain.pan=(random()-.5f)*.74f;
  grain.amp=(studio?.38f:.60f)*(.025f+.105f*amount)*std::sqrt(amount)*(.72f+.28f*vel/127.f)*(grain.mode==1?2.3f:grain.mode==2?3.5f:2.8f);
  const float tau=grain.mode==1?.013f:grain.mode==2?.032f:.055f;
  grain.decay=std::exp(-1.f/(sampleRate*tau));grainCount++;
 }
 Stereo soundNext(){
  generateMotion();Stereo sum{};
  if(sound.texture&&sound.textureAmount&&playedFrames>=grainAt&&grain.env<=.002f){
   int v=0;for(auto& x:voices)if(x.alive&&x.held)v=std::max(v,x.velocity);
   if(v)startGrain(v);else grainAt=playedFrames+sampleRate/10;
  }
  for(auto& p:particles)if(p.sample.zone){
   auto v=p.sample.next();p.gain=std::min(p.level,p.gain+p.attack);p.level*=p.decay;
   if(p.level<.000015f){p={};continue;}
   p.filtered.l+=p.coef*(v.l-p.filtered.l);p.filtered.r+=p.coef*(v.r-p.filtered.r);
   sum.l+=p.filtered.l*p.gain*(1-p.pan);sum.r+=p.filtered.r*p.gain*(1+p.pan);
  }
  if(grain.env>.001f){
   // Sparse procedurally generated grain, no constant hiss, no hard impulses.
   float x=2*random()-1;grain.low+=.045f*(x-grain.low);
   grain.high+=(grain.mode==1?.47f:grain.mode==2?.19f:.30f)*(x-grain.high);
   float attack=std::min(1.f,++grain.age/(sampleRate*(grain.mode==1?.0015f:.003f)));
   const float ms=1000.f*grain.age/sampleRate;
   // Small clustered crackles: distinct vinyl tick, woody snap or ember.
   const float cluster=grain.mode==1?1.f:grain.mode==2?(.55f+.45f*std::exp(-std::pow((ms-17.f)/5.f,2.f))):(.30f+.70f*std::pow(.5f+.5f*std::cos(ms*.47f),3.f));
   float g=(grain.high-grain.low)*grain.env*attack*cluster*grain.amp;grain.env*=grain.decay;
   sum.l+=g*(1-grain.pan);sum.r+=g*(1+grain.pan);
  }
  return sum;
 }
 std::array<StereoEQ,4> eq{};
 Room hall;
 Ambience ambience;
 Milieu milieu;
 float stage=.55f;bool roomMuted=false;
 // Pre-delay and four discrete early reflections. The room answers after the
 // direct sound instead of with it: no delayed copy of the dry signal is ever
 // added, so the bass stays anchored and the mono sum survives.
 static constexpr unsigned preSize=8192,preMask=preSize-1;
 std::array<Stereo,preSize> pre{};unsigned preCursor=0,preTap=0;std::array<unsigned,4> earlyTap{};
 static constexpr unsigned look=64;
 public:
 // The dry signal is delayed by exactly the limiter's look-ahead and by nothing
 // else: the room, the early reflections and the grains all sit on the wet side.
 // Studio bypasses the limiter, so an export carries no such delay.
 static constexpr unsigned latencySamples(){return look;}
 private:
 std::array<Stereo,look> delay{};unsigned cursor=0;
 // Max tree over the look-ahead line. The limiter needs the loudest sample in
 // the window every sample; scanning sixty-four of them cost more than the
 // whole voice loop at low polyphony. Six comparisons on write, one read.
 std::array<float,look*2> peakTree{};bool fpReady=false;
 float limiter=1,releaseCoef=.999f;uint64_t dropped=0;
 static uint32_t u32(const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
 static float smooth(float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);}
 void release(Voice& v,float seconds=.16f){
  if(!v.alive)return;
  v.held=false;v.releasing=true;v.release=std::exp(-1.f/(sampleRate*seconds));
  // A damper lands on the string and kills the top of the spectrum first, so
  // the voicing closes while the level falls. A note-off then sounds like felt
  // arriving, not like a fader being pulled.
  v.coefTarget=1-std::exp(-2*pi*std::min(v.hz,480.f)/sampleRate);
  v.coefGlide=1-std::exp(-1.f/(sampleRate*.02f));
 }
 float half(int ch)const{return std::clamp((pedal[ch]-22)/41.f,0.f,1.f);}
 void dampVoice(Voice& v,int releaseVelocity=64){
  if(!v.alive||v.releasing)return;
  mechanics.damp(v.channel,v.note,v.velocity,(playedFrames-v.began)/float(sampleRate),half(v.channel));
  // A key lifted slowly lets the damper rest on the string a moment longer.
  const float rv=std::clamp(releaseVelocity/127.f,0.f,1.f);
  release(v,(.14f+.42f*half(v.channel))*(1.22f-.36f*rv));
 }
 float pedalOpen()const{
  float p=0;for(int ch=0;ch<16;ch++)p=std::max(p,std::clamp((pedal[ch]-22)/41.f,0.f,1.f));
  return p;
 }
 Felt feltFor(float velocity)const{return feltResponse(feltAmount(feltDarken,velocity));}
 float voiceCoef3(int note,int velocity,int channel)const{
  const Felt f=feltFor(velocity/127.f);
  return 1-std::exp(-2*pi*std::min(sampleRate*.45f,cutoff(note,velocity,channel)*f.cutoff)/sampleRate);
 }
 // Undamped strings that are not being struck: the octave and the twelfth of
 // every sounding note, lowest first. A played note already rings through its
 // own recording, so it is never doubled here.
 void updateResonance(){
  int notes[Sympathetic::maxLines];unsigned n=0,order=0,sounding[128];
  for(auto& v:voices)if(v.alive&&v.note>=21&&v.note<=108)sounding[order++]=v.note;
  std::sort(sounding,sounding+order);
  auto add=[&](int note){
   if(n>=Sympathetic::maxLines||note<21||note>104)return;
   for(unsigned i=0;i<order;i++)if(sounding[i]==note)return;
   for(unsigned i=0;i<n;i++)if(notes[i]==note)return;
   notes[n++]=note;
  };
  for(unsigned i=0;i<order;i++){add(sounding[i]+12);add(sounding[i]+19);}
  const float wet=.70f*(.45f+.55f*sound.depth/100.f)*(1.f-.35f*feltDarken);
  sympathetic.setChord(notes,n,pedalOpen(),wet);
  resActive=n>0;
 }
 // Slow, independent pitch drift of the two strings. It is what stops a held
 // note from sounding like a loop and what makes the beating evolve.
 void updateDrift(){
  for(auto& v:voices){
   if(!v.alive)continue;
   if(random()<.35f){v.driftTarget=1.f+(random()-.5f)*.0011f;v.partnerDriftTarget=1.f+(random()-.5f)*.0011f;}
   v.drift+=(v.driftTarget-v.drift)*.06f;
   v.partnerDrift+=(v.partnerDriftTarget-v.partnerDrift)*.06f;
   v.sample.step=v.baseStep*v.drift;
   if(v.partner.zone)v.partner.step=v.partnerStep*v.partnerDrift;
  }
 }
 void setup(){
  eq[0].setup(true,false,125,2.7f,.707f,sampleRate);
  eq[1].setup(false,false,260,.8f,.82f,sampleRate);
  eq[2].setup(false,false,1800,-1.05f,.72f,sampleRate);
  eq[3].setup(true,true,4200,-1.2f,.707f,sampleRate);
  hall.setRate(sampleRate);
  ambience.setRate(sampleRate);
  milieu.setRate(sampleRate);
  preTap=std::clamp(unsigned(.011f*sampleRate),1u,preMask/2);
  const float early[4]={.004f,.007f,.012f,.019f};
  for(unsigned i=0;i<4;i++)earlyTap[i]=std::clamp(preTap+unsigned(early[i]*sampleRate),1u,preMask);
  releaseCoef=std::exp(-1.f/(sampleRate*.180f));
  sympathetic.setRate(sampleRate);
 }
public:
 bool load(const uint8_t* p,size_t bytes){
  if(bytes<20||std::memcmp(p,"OPNO",4)!=0||u32(p+4)!=4)return false;
  const uint32_t count=u32(p+8),rate=u32(p+12),layers=u32(p+16);
  if(!count||layers<1||layers>3||(rate!=44100&&rate!=48000))return false;
  size_t at=20;std::array<float,3> edges{0,0,0};
  for(uint32_t l=0;l+1<layers;l++){
   if(at+4>bytes)return false;
   edges[l]=float(u32(p+at));at+=4;
   if(edges[l]<1.f||edges[l]>127.f)return false;
  }
  if(bytes<at+88*layers*12)return false;
  std::array<std::array<KeyInfo,128>,3> keyResult{};
  for(int n=21;n<=108;n++)for(uint32_t l=0;l<layers;l++){
   auto cents=u32(p+at),offset=u32(p+at+4),db=u32(p+at+8);at+=12;
   if(cents>200||offset>rate/10||db>2000)return false;
   keyResult[l][n]={std::exp2((int(cents)-100)/1200.f),std::pow(10.f,(int(db)-1000)/2000.f),offset};
  }
  std::vector<Zone> result;result.reserve(count);std::array<std::array<bool,128>,3> covered{};
  for(uint32_t i=0;i<count;i++){
   if(at+20>bytes)return false;
   uint32_t lo=u32(p+at),hi=u32(p+at+4),root=u32(p+at+8),layer=u32(p+at+12),n=u32(p+at+16);at+=20;
   if(lo>hi||hi>108||lo<21||root>108||root<21||layer>=layers||n<2||n>rate*14u||size_t(n)*4>bytes-at)return false;
   for(uint32_t k=lo;k<=hi;k++){if(covered[layer][k]||keyResult[layer][k].offset>=n-1)return false;covered[layer][k]=true;}
   Zone z;z.lo=int(lo);z.hi=int(hi);z.root=int(root);z.layer=int(layer);z.pcm.resize(size_t(n)*2);
   for(size_t k=0;k<z.pcm.size();k++){uint16_t raw=uint16_t(p[at+2*k])|(uint16_t(p[at+2*k+1])<<8);int v=raw<32768?int(raw):int(raw)-65536;z.pcm[k]=int16_t(v);}
   at+=size_t(n)*4;result.push_back(std::move(z));
  }
  if(at!=bytes)return false;
  for(uint32_t l=0;l<layers;l++)for(int n=21;n<=108;n++)if(!covered[l][n])return false;
  reset();zones=std::make_shared<const std::vector<Zone>>(std::move(result));keyInfo=keyResult;bankRate=rate;
  layerCount=int(layers);layerEdges=edges;
  for(auto& x:map)x.fill(nullptr);
  for(const auto& z:*zones)for(int n=z.lo;n<=z.hi;n++)map[z.layer][n]=&z;
  setup();return true;
 }
 bool ready()const{return zones&&!zones->empty();}
 size_t zoneCount() const {return zones?zones->size():0;}
 int layers() const {return layerCount;}
 bool loadMechanics(const uint8_t* p,size_t size){if(!mechanics.load(p,size))return false;mechanics.setRate(sampleRate,studio);return true;}
 // Retune the existing pitched voices and future notes together; preserve
 // actual pitchless hammer/key/pedal recordings. No added latency or pitch-shift effect.
 void setTuning(int hz){
  hz=std::clamp(hz,415,455);if(hz==tuningHz)return;
  const double ratio=hz/440.,change=ratio/tuningRatio;
  for(auto& v:voices)if(v.alive&&v.sample.zone){v.baseStep*=change;v.partnerStep*=change;}
  for(auto& p:particles)if(p.sample.zone)p.sample.step*=change;
  mechanics.setTuning(ratio);tuningHz=hz;tuningRatio=ratio;updateResonance();
 }
 int tuning()const{return tuningHz;}
 void setTone(uint32_t code){
  if(code==toneCode)return;tone=ToneDesign::decode(code);toneCode=code;
  const float slider=tone.felt/100.f;
  feltOpen=std::exp2(std::clamp(.5f-slider,0.f,1.f)*1.1f);
  feltDarken=std::clamp((slider-.5f)*2.f,0.f,1.f);
  mechanics.setDesign(tone.mechanicalSpace/100.f,(tone.mechanicalPitch-50)*.08f);
  mechanics.setFelt(feltDarken);
  sympathetic.setVoicing(feltDarken);
  for(auto& v:voices)if(v.alive&&!v.releasing){
   v.hz=cutoff(v.note,v.velocity,v.channel);
   v.coefTarget=1-std::exp(-2*pi*v.hz/sampleRate);
   v.coefGlide=1-std::exp(-1.f/(sampleRate*.09f));
   v.feltStage=feltFor(v.velocity/127.f).cutoff<.98f;
   v.coef3=voiceCoef3(v.note,v.velocity,v.channel);
  }
  updateResonance();
 }
 void setSound(uint32_t code){
  if(code==soundCode)return;
  auto next=SoundDesign::decode(code);
  if(next.motion!=sound.motion||next.motionAmount!=sound.motionAmount){fadeParticles();motionAt=playedFrames;motionIndex=0;}
  if(next.texture!=sound.texture||next.textureAmount==0)grain.decay=.97f;
  sound=next;soundCode=code;mechanics.setLevel(sound.mechanics/66.f);updateResonance();
 }
 bool loadMilieu(const uint8_t* p,size_t n){return milieu.loadFactory(p,n);}
 bool loadPersonal(const uint8_t* p,size_t n){return milieu.loadPersonal(p,n);}
 void setMilieu(uint32_t code){milieu.set(code);}
 bool auditionGrain(unsigned family,unsigned ordinal){return !studio&&milieu.audition(family,ordinal);}
 void stopGrainAudition(){milieu.stopAudition();}
 unsigned milieuGrains()const{return milieu.generated();}
 unsigned milieuCount()const{return milieu.factoryCount();}
 void setAmbience(uint32_t code){ambienceCode=code;ambience.set(code);}
 unsigned resonanceLines()const{return sympathetic.active();}
 float resonanceLevel()const{return sympathetic.level();}
 unsigned generatedParticles()const{return particleCount;}
 unsigned generatedGrains()const{return grainCount;}
 bool mechanicsReady()const{return mechanics.ready();}
 size_t mechanicsCount()const{return mechanics.count();}
 uint64_t mechanicalEvents()const{return mechanics.events();}
 unsigned mechanicalVoices()const{return mechanics.active();}
 // Read-only bank metadata is immutable after load. The offline instance
 // shares the recordings, not a byte of the real-time playback state.
 std::unique_ptr<PianoCore> studioCopy()const {
  if(!ready())return {};
  auto p=std::make_unique<PianoCore>();p->zones=zones;p->map=map;p->keyInfo=keyInfo;p->bankRate=bankRate;p->layerCount=layerCount;p->layerEdges=layerEdges;
  p->voiceLimit=128;p->studio=true;p->mechanics.shareFrom(mechanics);p->milieu.shareFactory(milieu);p->setRate(48000);return p;
 }
 void setRate(unsigned rate){sampleRate=std::clamp(rate,8000u,192000u);setup();reset();mechanics.setRate(sampleRate,studio);}
 void reset(){for(auto& v:voices)v={};sustain.fill(false);soft.fill(0);pedal.fill(0);mechanics.reset();playedFrames=0;clearSound();delay.fill({});peakTree.fill(0);fpReady=false;cursor=0;limiter=1;dropped=0;hall.clear();hall.setDepth(sound.depth/100.f);pre.fill({});preCursor=0;stage=sound.depth/100.f;roomMuted=false;ambience.clear();ambience.mute(false);milieu.clear();sympathetic.clear();resActive=false;for(auto& f:eq)f.clear();}
 unsigned active()const{unsigned n=0;for(auto& v:voices)if(v.alive)n++;return n;}
 uint64_t lost()const{return dropped;}
 void event(int status,int a,int b){
  int command=status&0xf0,ch=status&15;if(a<0||a>127||b<0||b>127)return;
  if(command==0xb0){
   if(a==64){
    int old=pedal[ch];bool next=b>=64;pedal[ch]=b;mechanics.pedalMove(ch,b);
    if(sustain[ch]&&!next){for(auto& v:voices)if(v.alive&&v.channel==ch&&!v.held)dampVoice(v);}
    else if(!next&&old!=b){for(auto& v:voices)if(v.alive&&v.channel==ch&&v.releasing)v.release=std::exp(-1.f/(sampleRate*(.14f+.42f*half(ch))));}
    sustain[ch]=next;updateResonance();
   }
   else if(a==67)soft[ch]=b/127.f;
   else if(a==120||a==123){milieu.panic();for(auto& v:voices)if(v.alive&&v.channel==ch)release(v,.008f);sustain[ch]=false;pedal[ch]=0;mechanics.clearChannel(ch);fadeParticles(ch);}
   else if(a==121){sustain[ch]=false;soft[ch]=0;pedal[ch]=0;mechanics.clearChannel(ch);for(auto& v:voices)if(v.alive&&v.channel==ch&&!v.held)release(v,.08f);}
   return;
  }
  if(command==0x80||(command==0x90&&b==0)){mechanics.noteOff(ch,a,b);for(auto& v:voices)if(v.alive&&v.note==a&&v.channel==ch&&v.held){v.held=false;if(!sustain[ch])dampVoice(v,b);}updateResonance();return;}
  if(command!=0x90||a<21||a>108)return;
  if(roomMuted){hall.clear();pre.fill({});roomMuted=false;ambience.mute(false);}
  // The recorded take nearest to this dynamic plays the note. See Voicing.hpp
  // for why two takes are never summed.
  const float effective=std::clamp(float(b)-18.f*soft[ch],1.f,127.f);
  const float vel=effective/127.f;
  const int layer=primaryLayer(effective,layerCount,layerEdges.data(),(random()-.5f)*3.f);
  const Zone* zone=map[layer][a];if(!zone)return;
  const Felt felt=feltFor(vel);
  mechanics.noteOn(ch,a,b,felt.tilt);startGrain(b);milieu.note(a,b);
  for(auto& v:voices)if(v.alive&&v.note==a&&v.channel==ch&&v.held)release(v,.025f);
  Voice* v=nullptr;for(unsigned i=0;i<voiceLimit;i++)if(!voices[i].alive){v=&voices[i];break;}
  if(!v){for(unsigned i=0;i<voiceLimit;i++)if(voices[i].releasing&&voices[i].gain<.00015f){v=&voices[i];break;}}
  if(!v){++dropped;return;}
  const float depth=sound.depth/100.f;
  // A fixed physical keyboard perspective; no position jumps on held notes.
  const float registerPan=std::clamp((a-64)/43.f,-1.f,1.f);
  const float position=registerPan*(.20f+.42f*depth)*(a<45?.65f:1.f);
  const auto& tuning=keyInfo[layer][a];
  
  // Noct already supplies a gentle harmonic profile, so the engine only adds
  // the continuous part the recordings cannot carry: velocity dynamics, felt,
  // and the strike-to-strike variation of a real action.
  const float hz=cutoff(a,b,ch);
  const float detune=1.f+(random()-.5f)*.0007f;
  const float jitter=1.f+(random()-.5f)*.05f;
  *v={};v->note=a;v->channel=ch;v->held=true;v->alive=true;v->velocity=b;v->began=playedFrames;
  v->baseStep=double(bankRate)/sampleRate*std::exp2((a-zone->root)/12.0)*tuning.pitch*tuningRatio*detune;
  const double start=double(tuning.offset)+double(random()*sampleRate*.0006f);
  v->sample={zone,start,v->baseStep,tuning.trim*jitter};
  v->target=(studio?.38f:.98f)*velocityGain(vel)*felt.level;
  v->attack=v->target/(sampleRate*(.0018f+.002f*(1-vel))*felt.attack);
  v->hz=hz;
  v->coef=v->coefTarget=1-std::exp(-2*pi*hz/sampleRate);
  v->coefGlide=1.f;
  v->feltStage=felt.cutoff<.98f;
  const auto sheen=sheenResponse(feltAmount(feltDarken,vel/127.f),float(sampleRate));
  v->sheenGain=sheen.gain;v->sheenDecay=sheen.decay;v->sheenEnv=1.f;
  const auto presence=presenceResponse(vel,feltDarken);
  v->presenceGain=presence.gain;
  v->presenceCoef=1-std::exp(-2*pi*1200.f/sampleRate);
  v->coef3=1-std::exp(-2*pi*std::min(sampleRate*.45f,hz*felt.cutoff)/sampleRate);
  v->left=std::cos((position+1)*pi/4)*1.41421356f;v->right=std::sin((position+1)*pi/4)*1.41421356f;
  v->width=.55f+(.32f+.20f*depth)*smooth((a-33)/36.f);
  // Soft attacks and the resonant bass receive more indirect sound.
  // Bright attacks retain their close perspective and localization.
  v->roomSend=.75f+.40f*(1.f-vel)+.18f*(1.f-smooth((a-40)/40.f));
  // Second string of the same choir, a little off pitch: this is what makes a
  // sustained note breathe instead of repeating one recorded phase. Skipped
  // under voice pressure so polyphony is never traded away.
  if(a>=28&&a<=96&&active()<voiceLimit*3/4){
   const float cents=(.35f+.80f*random())*(random()<.5f?-1.f:1.f);
   v->partnerStep=v->baseStep*std::exp2(cents/1200.f);
   // Both strings of the choir start together, as one hammer strikes them:
   // only the detune separates them, and the beating grows over the note.
   v->partner={zone,start,v->partnerStep,tuning.trim*.12f};
   v->partnerInc=1.f/(sampleRate*.035f);
   v->partnerMax=1.f-.55f*soft[ch];   // una corda strikes two strings, not three
  }
  updateResonance();
 }
 void panic(){for(auto& v:voices)if(v.alive)release(v,.005f);sustain.fill(false);pedal.fill(0);mechanics.panic();fadeParticles();grain.decay=.96f;roomMuted=true;hall.panic();ambience.mute(true);milieu.panic();sympathetic.panic();pre.fill({});resActive=false;}
 // Denormals cost hundreds of cycles each on x86 and on the slower ARM cores,
 // and every decaying filter in here walks straight into them: a room tail that
 // has fallen to 1e-39 is still multiplying. Flushing them to zero changes
 // nothing anyone can hear and removes the cliff.
 static void flushDenormals(){
#if defined(__SSE__)
  _mm_setcsr(_mm_getcsr()|0x8040);   // flush-to-zero and denormals-are-zero
#elif defined(__aarch64__)
  uint64_t fpcr;
  __asm__ __volatile__("mrs %0, fpcr":"=r"(fpcr));
  __asm__ __volatile__("msr fpcr, %0"::"r"(fpcr|(1ull<<24)));
#endif
 }
 void render(float* out,int frames){
  // Once per stream, not per callback: writing the FP control register costs
  // more than the two instructions it looks like, and the flag only has to
  // follow the thread the callback lives on.
  if(!fpReady){flushDenormals();fpReady=true;}
  for(int i=0;i<frames;i++){
   ++playedFrames;Stereo x{},send{};
   if(!(playedFrames&31u))updateDrift();
   for(unsigned j=0;j<voiceLimit;j++){auto& v=voices[j];if(!v.alive)continue;
    Stereo a=v.sample.next();if(!v.sample.zone){v={};continue;}
    // The partner advances from the first sample: gating the read on the gain
    // would leave it frozen at zero and silent for ever.
    if(v.partner.zone){
     const Stereo b=v.partner.next();a.l+=b.l*v.partnerGain;a.r+=b.r*v.partnerGain;
     if(v.partnerGain<v.partnerMax)v.partnerGain=std::min(v.partnerMax,v.partnerGain+v.partnerInc);
    }
    if(v.releasing)v.gain*=v.release;else v.gain=std::min(v.target,v.gain+v.attack);
    if(v.releasing&&v.gain<.00008f){v={};continue;}
    v.coef+=(v.coefTarget-v.coef)*v.coefGlide;
    v.pole1.l+=v.coef*(a.l-v.pole1.l);v.pole1.r+=v.coef*(a.r-v.pole1.r);
    v.pole2.l+=v.coef*(v.pole1.l-v.pole2.l);v.pole2.r+=v.coef*(v.pole1.r-v.pole2.r);
    float l=.84f*v.pole1.l+.16f*v.pole2.l,r=.84f*v.pole1.r+.16f*v.pole2.r;
    // Felt is one extra pole, so the rolloff steepens with the voicing
    // instead of just losing level.
    if(v.feltStage){v.pole3.l+=v.coef3*(l-v.pole3.l);v.pole3.r+=v.coef3*(r-v.pole3.r);l=v.pole3.l;r=v.pole3.r;}
    // The felt surface keeps the top the pole just removed, for a moment only.
    // Taken as the complement of what was removed, not as a band of the raw
    // sample: a band fights the phase of the felt's own residual and ends up
    // darkening the note. Added before the gain, so it follows the note's
    // attack and dies with its release.
    if(v.sheenGain>0){
     l+=(a.l-l)*v.sheenEnv*v.sheenGain;r+=(a.r-r)*v.sheenEnv*v.sheenGain;
     v.sheenEnv*=v.sheenDecay;
    }
    // The shelf sits above 1.2 kHz, where the takes still have something to
    // give: a shelf higher up would have nothing to lift, which is what the
    // first attempt measured.
    if(v.presenceGain>0){
     v.presenceLP.l+=v.presenceCoef*(l-v.presenceLP.l);v.presenceLP.r+=v.presenceCoef*(r-v.presenceLP.r);
     l+=(l-v.presenceLP.l)*v.presenceGain;r+=(r-v.presenceLP.r)*v.presenceGain;
    }
    float mid=.5f*(l+r),side=.5f*(l-r)*v.width;
    const float left=(mid+side)*v.gain*v.left,right=(mid-side)*v.gain*v.right;
    x.l+=left;x.r+=right;send.l+=left*v.roomSend;send.r+=right*v.roomSend;
   }
   // Free strings answer the soundboard. Fed by the whole piano, not by one
   // note, so a chord blooms on the octave and twelfth strings it did not
   // strike.
   if(resActive){
    const Stereo wet=sympathetic.process(x);
    x.l+=wet.l;x.r+=wet.r;send.l+=wet.l*.8f;send.r+=wet.r*.8f;
   }
   for(auto& f:eq)x=f.process(x);
   // MIDI-controlled virtual room: pre-delay, four discrete early reflections,
   // then the eight-line feedback tail. The note position stays in the direct
   // stereo field and no delayed copy of the dry signal is added, so the bass
   // stays anchored and mono compatibility is preserved.
   stage+=.001f*(sound.depth/100.f-stage);
   hall.setDepth(stage);
   const Stereo living=milieu.process(std::max(std::abs(x.l),std::abs(x.r)),tuningHz,studio);
   x.l+=living.l;x.r+=living.r;send.l+=living.l*.65f;send.r+=living.r*.65f;
   pre[preCursor]=send;
   const Stereo preOut=pre[(preCursor-preTap)&preMask];
   const Stereo er0=pre[(preCursor-earlyTap[0])&preMask],er1=pre[(preCursor-earlyTap[1])&preMask];
   const Stereo er2=pre[(preCursor-earlyTap[2])&preMask],er3=pre[(preCursor-earlyTap[3])&preMask];
   preCursor=(preCursor+1)&preMask;
   const float early=.09f+.30f*stage;
   x.l+=early*(er0.l+er1.r*.72f+er2.l*.52f+er3.r*.38f);
   x.r+=early*(er0.r+er1.l*.72f+er2.r*.52f+er3.l*.38f);
   const Stereo tail=hall.process(preOut);
   x.l+=tail.l;x.r+=tail.r;
   if(!(playedFrames&63u))hall.flush();
   const auto detail=mechanics.next();const auto coloration=soundNext();x.l+=detail.l+coloration.l;x.r+=detail.r+coloration.r;
   // The beds sit under everything and go through the same ceiling, so they can
   // never push the piano past it.
   const Stereo bed=ambience.next();x.l+=bed.l;x.r+=bed.r;
   // Keep float headroom for the separate offline mastering pass.
   if(studio){out[2*i]=x.l;out[2*i+1]=x.r;continue;}
   // Monitoring trim. The voices sum hot: one fortissimo note already reaches
   // 0.97 here, a four-note chord 2.34, so the previous +2.5 dB of makeup asked
   // the limiter for eleven decibels on every chord. Trimming the output is what
   // buys the headroom back; the device volume is the right place to be loud.
   x.l*=.45f;x.r*=.45f;
   // Auditions are temporary dry monitor signals, not part of a Studio take.
   // Use the same physical output stream and final safety limiter as piano.
   const float audition=milieu.auditionSample();x.l+=audition;x.r+=audition;
   // Soft knee, not a wall. A brickwall limiter riding five decibels on every
   // fortissimo chord squashes exactly the attack that makes a piano a piano --
   // that is the saturation that was audible. Here the output curve leaves the
   // signal alone below 0.50 and approaches 0.78 asymptotically above it, so a
   // loud chord is compressed smoothly instead of being clamped, and the
   // ceiling is still never crossed. The curve and its slope are continuous at
   // the knee, so there is no corner to hear either.
   const Stereo old=delay[cursor];
   unsigned node=look+cursor;
   peakTree[node]=std::max(std::abs(x.l),std::abs(x.r));
   while(node>1){node>>=1;const float a=peakTree[node<<1],b=peakTree[(node<<1)|1];peakTree[node]=a>b?a:b;}
   const float peak=peakTree[1];
   const float knee=.52f,range=.255f;   // asymptote 0.775: the ramp lag adds
                                        // a hair, and the ceiling must hold
   float target=1.f;
   if(peak>knee)target=std::min(1.f,(knee+range*(1.f-std::exp(-(peak-knee)/range)))/peak);
   // Linear travel, not proportional: a proportional step only ever approaches
   // its target, so the peak would arrive before the gain did.
   if(target<limiter){limiter-=2.f/float(look);if(limiter<target)limiter=target;}
   else limiter=1-(1-limiter)*releaseCoef;
   delay[cursor]=x;cursor=(cursor+1)%look;out[2*i]=old.l*limiter;out[2*i+1]=old.r*limiter;
  }
 }
};
}
