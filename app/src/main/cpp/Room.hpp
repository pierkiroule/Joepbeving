#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace organique {
// The tail. Eight delay lines in a loop closed by an orthonormal Hadamard
// matrix: energy preserving, so the loop is stable by construction and the
// per-line gain only has to set one decay time. Each line damps its own
// feedback, so the tail loses its top as it ages -- that, not the level, is
// what separates a studio from a church.
//
// This replaces a delay line read at seven taps with no feedback at all. That
// gave eleven early reflections and then silence, which is why the depth
// control changed nothing one could hear.
class Room {
 static constexpr int L=8,tableSize=1024;
 // Mutually prime lengths, spread over the range a small hall would use.
 static constexpr float msLen[L]={29.7f,37.1f,41.9f,47.3f,53.1f,58.7f,64.3f,71.9f};
 struct Line {
  std::vector<Stereo> mem;unsigned size=0,write=0,base=0,spread=0;
  float gain=1,phase=0,inc=0;Stereo damp{};
 };
 std::array<Line,L> line{};
 std::array<float,tableSize> lfo{};
 // Hadamard on eight lines grows by sqrt(8) per pass; dividing by the same
 // factor makes the matrix orthonormal, so the loop can only lose energy and
 // the per-line gain alone sets the decay time.
 static constexpr float matrix=.35355339f,inGain=.35355339f;
 float sr=0,stage=.55f,wet=.40f,dampCoef=.5f,fadeGain=1;
 bool fading=false;
 static void hadamard(float* v){
  for(int h=1;h<L;h<<=1)
   for(int i=0;i<L;i+=h<<1)
    for(int j=i;j<i+h;j++){const float a=v[j],b=v[j+h];v[j]=a+b;v[j+h]=a-b;}
 }
 void retune(){
  if(!sr)return;
  const float rt60=.60f*std::exp2(2.58f*stage);
  for(int i=0;i<L;i++){
   const float len=float(line[i].base);
   line[i].gain=std::pow(10.f,-3.f*len/(rt60*sr));
  }
  const float fc=6000.f-2600.f*stage;
  dampCoef=1-std::exp(-2*pi*fc/sr);
  wet=.55f+.85f*stage;
 }
public:
 void setRate(float rate){
  if(rate==sr)return;
  sr=rate;
  for(int i=0;i<L;i++){
   Line& n=line[i];
   // The right channel reads the same line a little further along: one tail,
   // two viewpoints, and the image stays open instead of collapsing to mono.
   n.spread=unsigned(9u+29u*unsigned(i));
   n.size=unsigned(std::max(64.f,msLen[i]*sr/1000.f))+n.spread+16;
   n.mem.assign(n.size,Stereo{});
   n.base=n.size-n.spread-12;
   n.write=0;
   n.phase=float(i)*113.f;
   // Slow, incommensurate rates: the tail breathes instead of ringing on one mode.
   n.inc=float(tableSize)*float(.19f+.07f*float(i%4))/sr;
  }
  for(int k=0;k<tableSize;k++)lfo[k]=std::sin(2*pi*float(k)/float(tableSize));
  fadeGain=1;fading=false;
  retune();
 }
 // The depth is smoothed by a one-pole outside, so it arrives here changing by
 // a ten-thousandth per sample. Retuning on every call meant nine transcendental
 // functions per sample -- eight std::pow and two exp -- for a value that settles
 // in a thousand samples and then never moves. Retuning on a real change instead
 // removes them without touching the sound: the coefficients still follow the
 // same path, they are just recomputed at the points where it matters.
 void setDepth(float s){
  const float c=std::clamp(s,0.f,1.f);
  if(sr&&std::abs(c-stage)<.0015f)return;
  stage=c;retune();
 }
 void clear(){
  for(auto& n:line){std::fill(n.mem.begin(),n.mem.end(),Stereo{});n.damp={};}
  fadeGain=1;fading=false;
 }
 // Silence the output over ~10 ms and only then drop the state, so a panic
 // never clicks.
 void panic(){fading=true;}
 void flush(){
  for(auto& n:line){
   if(std::abs(n.damp.l)<1e-20f)n.damp.l=0;
   if(std::abs(n.damp.r)<1e-20f)n.damp.r=0;
  }
 }
 Stereo process(Stereo in){
  if(!sr)return {};

  if(fading){fadeGain*=std::exp(-1.f/(sr*.010f));if(fadeGain<1e-4f){clear();return {};}}
  float dl[L],dr[L];
  for(int i=0;i<L;i++){
   Line& n=line[i];
   const float mod=2.5f*lfo[unsigned(n.phase)&(tableSize-1)];
   float pos=float(n.write)-float(n.base)-mod;
   if(pos<0)pos+=float(n.size);
   const unsigned i0=unsigned(pos);
   unsigned i1=i0+1;if(i1>=n.size)i1=0;
   const float f=pos-float(i0);
   const Stereo a=n.mem[i0],b=n.mem[i1];
   const float vl=a.l+(b.l-a.l)*f;
   float posr=pos+float(n.spread);
   if(posr>=float(n.size))posr-=float(n.size);
   const unsigned j0=unsigned(posr);
   unsigned j1=j0+1;if(j1>=n.size)j1=0;
   const float fr=posr-float(j0);
   const Stereo ar=n.mem[j0],br=n.mem[j1];
   const float vr=ar.r+(br.r-ar.r)*fr;
   n.damp.l+=dampCoef*(vl-n.damp.l);n.damp.r+=dampCoef*(vr-n.damp.r);
   dl[i]=n.damp.l*n.gain;dr[i]=n.damp.r*n.gain;
   n.phase+=n.inc;if(n.phase>=float(tableSize))n.phase-=float(tableSize);
  }
  float outl=0,outr=0;
  for(int i=0;i<L;i++){outl+=dl[i];outr+=dr[i];}
  hadamard(dl);hadamard(dr);
  // One hammer strikes both channels; feeding them to alternate lines keeps the
  // two halves of the tail from collapsing onto the same modes.
  const float il=in.l*inGain,ir=in.r*inGain;
  for(int i=0;i<L;i++){
   Line& n=line[i];
   const float sgn=(i&1)?-1.f:1.f;
   n.mem[n.write]={dl[i]*matrix+(i&1?ir:il)*sgn,dr[i]*matrix+(i&1?il:ir)*sgn};
   if(++n.write>=n.size)n.write=0;
  }
  const float g=wet*fadeGain*(1.f/float(L));
  return {outl*g,outr*g};
 }
};
}
