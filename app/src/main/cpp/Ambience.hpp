#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace organique {
// Three beds under the piano: a worn record, a fire, rain. Everything is
// synthesised sample by sample -- no recordings, no loops, so the texture never
// repeats and it costs no asset.
//
// Each bed is built the way the real thing is: a noise floor with a shape, plus
// a sparse stream of transients whose rate, size and brightness vary over time.
// A constant hiss with regular ticks sounds like a machine; the irregularity is
// what makes it sound like a room.
class Ambience {
 // xorshift32: one multiply-free step per sample, good enough for noise and
 // reproducible from a seed.
 struct Rng {
  uint32_t s;
  float next(){s^=s<<13;s^=s>>17;s^=s<<5;return float(int32_t(s))*(1.f/2147483648.f);}
  float uni(){return .5f*next()+.5f;}
  float expo(){return -std::log(std::max(1e-7f,uni()));}
 };
 // A damped sine: one tick of a stylus or a spark. Phase and envelope advance
 // per sample, so a transient costs three multiplies.
 struct Tick {float phase=0,inc=0,env=0,decay=0,amp=0;};
 void strike(Tick& t,float freq,float ms,float amp){
  t.inc=2*pi*freq/sr;t.decay=std::exp(-1.f/(sr*ms*.001f));t.env=1;t.amp=amp;
 }
 static float tick(Tick& t){
  if(t.env<1e-5f)return 0;
  t.phase+=t.inc;if(t.phase>2*pi)t.phase-=2*pi;
  const float v=std::sin(t.phase)*t.env*t.amp;
  t.env*=t.decay;
  return v;
 }
 struct Channel {
  Rng rng;
  Tick tick;
  float hiss1=0,hiss2=0,body1=0,body2=0,brown=0,lfoInc=0,vinylDens=0,fireDens=0;
 };
 std::array<Channel,2> ch{};
 float sr=0;
 float vinyl=0,fireLevel=0,rainLevel=0,vinylT=0,fireT=0,rainT=0,muted=1;
 // Slow, incommensurate drift so the beds breathe instead of sitting still.
 float wobblePhase=0,gustPhase=0,cracklePhase=0;
public:
 void setRate(float rate,uint32_t seed=0x9e3779b9u){
  if(rate==sr)return;
  sr=rate;
  for(int c=0;c<2;c++){
   ch[c]={};
   ch[c].rng.s=seed+0x85ebca6bu*uint32_t(c+1);
   ch[c].lfoInc=2*pi*float(.05+.04*double(c))/sr;
  }
  wobblePhase=0;gustPhase=1.9f;cracklePhase=0;
 }
 // vinyl / fire / rain, each 0..100
 // Targets, not levels: a slider dragged to zero must fade, not cut.
 void set(uint32_t code){
  vinylT=float(code&127u)/100.f;
  fireT=float((code>>7)&127u)/100.f;
  rainT=float((code>>14)&127u)/100.f;
 }
 void mute(bool m){muted=m?0.f:1.f;}
 // Drop the filters and the scheduled transients, keep the noise sequence, and
 // jump straight to the requested levels: a reset should not inherit the decay
 // of whatever was playing a moment ago.
 void clear(){
  for(auto& c:ch){const uint32_t seed=c.rng.s;c={};c.rng.s=seed;}
  vinyl=vinylT;fireLevel=fireT;rainLevel=rainT;
 }
 bool active()const{return (vinylT>0||fireT>0||rainT>0)&&muted>0;}
 void flush(){for(auto& c:ch){if(std::abs(c.brown)<1e-20f)c.brown=0;}}
 Stereo next(){
  if(!sr||muted<=0)return {};
  const float glide=1.f-std::exp(-1.f/(sr*.030f));
  vinyl+=(vinylT-vinyl)*glide;fireLevel+=(fireT-fireLevel)*glide;rainLevel+=(rainT-rainLevel)*glide;
  // Two slow modulators, incommensurate: the record turns, the rain gusts, the
  // fire swells, and none of them line up.
  wobblePhase+=2*pi*float(.62)/sr;if(wobblePhase>2*pi)wobblePhase-=2*pi;
  gustPhase+=2*pi*float(.11)/sr;if(gustPhase>2*pi)gustPhase-=2*pi;
  cracklePhase+=2*pi*float(.29)/sr;if(cracklePhase>2*pi)cracklePhase-=2*pi;
  const float wobble=1.f+.020f*std::sin(wobblePhase);
  const float gust=.72f+.28f*std::sin(gustPhase)+.10f*std::sin(gustPhase*2.7f);
  const float swell=.80f+.20f*std::sin(cracklePhase)+.08f*std::sin(cracklePhase*3.1f);
  float outL=0,outR=0;
  for(int c=0;c<2;c++){
   Channel& k=ch[c];
   const float white=k.rng.next();
   float sum=0;

   // ---- the record ------------------------------------------------------
   if(vinyl>0){
    // Surface noise: band-limited, never bright, never silent.
    k.hiss1+=(1-std::exp(-2*pi*7200.f/sr))*(white-k.hiss1);
    k.hiss2+=(1-std::exp(-2*pi*180.f/sr))*(k.hiss1-k.hiss2);
    const float surface=(k.hiss1-k.hiss2);
    // Ticks and the occasional pop. The size is cubed, so most are almost
    // nothing and a few stand out -- that is what a scratch sounds like.
    if(k.vinylDens<=0){
     const float big=k.rng.uni()<.045f?1.f:0.f;
     const float size=std::pow(k.rng.uni(),3.f);
     strike(k.tick,big>0?float(160+900*k.rng.uni()):float(1800+4200*k.rng.uni()),
          big>0?float(6+14*k.rng.uni()):float(.7+2.2*k.rng.uni()),
          (big>0?.55f:.30f)*(.15f+.85f*size));
     k.vinylDens=k.rng.expo()/(8.f+52.f*vinyl);
    }
    k.vinylDens-=1.f/sr;
    sum+=(surface*.55f*wobble+tick(k.tick))*.080f*vinyl;
   }

   // ---- the fire --------------------------------------------------------
   if(fireLevel>0){
    // Brown noise for the body of the flame, low-passed and breathing.
    k.brown+=white*.06f;k.brown*=.9975f;
    k.body1+=(1-std::exp(-2*pi*320.f/sr))*(k.brown-k.body1);
    k.body2+=(1-std::exp(-2*pi*70.f/sr))*(k.body1-k.body2);
    const float rumble=(k.body1-k.body2)*1.7f*swell;
    // Sparks: clustered, because a fire crackles in bursts and then goes quiet.
    if(k.fireDens<=0){
     const float pop=k.rng.uni()<.12f?1.f:0.f;
     const float size=std::pow(k.rng.uni(),2.2f);
     strike(k.tick,pop>0?float(120+380*k.rng.uni()):float(700+4200*k.rng.uni()),
          pop>0?float(8+22*k.rng.uni()):float(1+4*k.rng.uni()),
          (pop>0?.60f:.44f)*(.10f+.90f*size));
     // Rate rides the swell: dense when the fire flares, sparse when it settles.
     k.fireDens=k.rng.expo()/(6.f+30.f*fireLevel*(.35f+.65f*swell));
    }
    k.fireDens-=1.f/sr;
    sum+=(rumble+tick(k.tick))*.060f*fireLevel;
   }

   // ---- the rain --------------------------------------------------------
   if(rainLevel>0){
    // Two layers: the sheet of water, and the body of it on a roof.
    k.hiss1+=(1-std::exp(-2*pi*8200.f/sr))*(white-k.hiss1);
    k.hiss2+=(1-std::exp(-2*pi*520.f/sr))*(k.hiss1-k.hiss2);
    const float sheet=(k.hiss1-k.hiss2);
    k.body1+=(1-std::exp(-2*pi*240.f/sr))*(white-k.body1);
    // Droplets: dense, tiny, bright. Individually inaudible, together they are
    // the patter; their density is what a gust changes.
    if(k.rng.uni()<(90.f+520.f*rainLevel)*gust/sr){
     strike(k.tick,float(2600+7000*k.rng.uni()),float(.25+.8*k.rng.uni()),
          .05f+.16f*k.rng.uni());
    }
    sum+=((sheet*.34f*gust+k.body1*.55f)+tick(k.tick)*.8f)*.220f*rainLevel;
   }

   if(c==0)outL=sum;else outR=sum;
  }
  return {outL*.5f,outR*.5f};
 }
};
}
