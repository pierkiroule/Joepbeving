#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace organique {
// Stereo and pi are declared by PianoCore before this file is included.

// Sympathetic strings, not a reverb. Eight short delay lines stand for the
// free strings whose dampers are up: each is a damped feedback loop at the
// fundamental of one undamped note, driven by the whole piano signal. A real
// string only answers the partials that match its own series, which is
// exactly what a comb loop does, so a C major chord blooms on the C/E/G
// strings an octave up instead of on a synthetic filter bank.
//
// Lines are only assigned to notes that are *not* currently struck: a played
// note already rings through its own recording, so doubling it here would
// comb-filter the attack. Cost is bounded by eight lines, and the bank costs
// nothing while no damper is up.
class Sympathetic {
 public:
  static constexpr unsigned maxLines=8,maxDelay=4096;
 private:
  struct Line {
   unsigned len=0;float at=0,frac=0,fb=0,damper=0,excite=0,pan=0,lp=0,energy=0;
   int note=-1;bool expiring=false;
  };
  std::array<Line,maxLines> line{};
  std::array<std::array<float,maxDelay>,maxLines> memory{};
  unsigned rate=48000;
  float mix=0,mixTarget=0,dampScale=1;
  static double hz(int note){return 440.0*std::exp2((note-69)/12.0);}
  void reset(unsigned i){
   Line& s=line[i];s.len=0;s.at=0;s.frac=0;s.fb=0;s.lp=0;s.energy=0;s.note=-1;s.expiring=false;
   std::fill(memory[i].begin(),memory[i].end(),0.f);
  }
  // Loop-filter gain at f. It is part of the round-trip attenuation, so the
  // feedback has to divide it out or every line would decay too fast.
  double filterGain(float damper,double f)const{
   const double w=2*pi*f/rate;
   const double a=1.0-damper;
   return damper/std::sqrt(1-2*a*std::cos(w)+a*a);
  }
  void tune(unsigned i,int note){
   Line& s=line[i];
   const double f=hz(note);
   s.damper=1-std::exp(-2*pi*std::clamp(3000.f+12.f*float(f),3200.f,14000.f)/rate);
   // The loop filter also adds phase delay; subtract it so the line really
   // rings at f instead of a few cents flat.
   // Interpolating towards the newer sample shortens the loop, so the integer
   // part is rounded up and `frac` is the amount taken back.
   const double delay=std::clamp(double(rate)/f-(1.0-s.damper)/s.damper,8.0,double(maxDelay-2));
   s.len=unsigned(delay)+1;
   s.frac=float(std::clamp(double(s.len)-delay,0.0,.999));
   s.at=0;s.lp=0;s.energy=0;s.note=note;s.expiring=false;
   s.pan=std::clamp((note-64)/44.f,-1.f,1.f)*.45f;
   std::fill(memory[i].begin(),memory[i].end(),0.f);
  }
  // T60 of a free string: long with the pedal down, choked without it, and
  // longer in the bass where the strings carry more energy.
  void feedback(Line& s,float pedal){
   const double f=hz(s.note);
   const float bass=1.f+.55f*std::clamp(float(60.0-f/4.0)/40.f,0.f,1.f);
   const float seconds=(.09f+2.55f*pedal*pedal)*bass;
   const double perLoop=std::pow(.001,1.0/(seconds*f));
   s.fb=float(std::min(.9995,perLoop/filterGain(s.damper,f)));
   // Normalise the excitation on the loop loss so a line answers a matching
   // partial at a predictable level whatever its T60.
   s.excite=float((s.note<48?.85:1.0)*(1.0-s.fb));
  }
 public:
  void setRate(unsigned sr){
   rate=std::clamp(sr,8000u,192000u);
   for(unsigned i=0;i<maxLines;i++)reset(i);
   mix=mixTarget=0;
  }
  void setVoicing(float felt){dampScale=1.f-.55f*std::clamp(felt,0.f,1.f);}
  unsigned active()const{unsigned n=0;for(const auto& s:line)if(s.note>=0)n++;return n;}
  float level()const{return mix;}
  void clear(){
   for(unsigned i=0;i<maxLines;i++)reset(i);
   mix=mixTarget=0;
  }
  // Choke the bank without a click: buffers are emptied and the level returns
  // to zero, so nothing can ring into the next take.
  void panic(){
   for(unsigned i=0;i<maxLines;i++)reset(i);
   mix=mixTarget=0;
  }
  // Undamped notes to model, lowest first, and how open the dampers are.
  // A line keeps its buffer while its note is still wanted, so holding a
  // chord never retunes or re-plucks the bank.
  void setChord(const int* notes,unsigned count,float pedal,float wet){
   const unsigned n=std::min(count,maxLines);
   bool keep[maxLines]={},matched[maxLines]={};
   for(unsigned k=0;k<n;k++)
    for(unsigned i=0;i<maxLines;i++)
     if(!keep[i]&&line[i].note==notes[k]){keep[i]=true;matched[k]=true;break;}
   for(unsigned i=0;i<maxLines;i++)if(line[i].note>=0&&!keep[i])line[i].expiring=true;
   for(unsigned k=0;k<n;k++){
    if(matched[k])continue;
    unsigned slot=maxLines;
    for(unsigned i=0;i<maxLines&&slot==maxLines;i++)if(line[i].note<0)slot=i;
    for(unsigned i=0;i<maxLines&&slot==maxLines;i++)if(line[i].expiring&&line[i].energy<1e-7f)slot=i;
    for(unsigned i=0;i<maxLines&&slot==maxLines;i++)if(line[i].expiring)slot=i;
    if(slot==maxLines)break;
    tune(slot,notes[k]);
   }
   for(auto& s:line){
    if(s.note<0)continue;
    feedback(s,s.expiring?.02f:pedal);
   }
   // Pedal-up resonance is only the undamped treble, so it stays far weaker.
   mixTarget=wet*(.18f+.82f*std::clamp(pedal,0.f,1.f));
  }
  Stereo process(Stereo x){
   mix+=(mixTarget-mix)*.0015f;
   Stereo out{};
   if(mix<1e-6f&&mixTarget<1e-6f)return out;
   const float in=.5f*(x.l+x.r);
   unsigned used=0;
   for(unsigned i=0;i<maxLines;i++){
    Line& s=line[i];
    if(s.note<0||!s.len)continue;
    const unsigned a=unsigned(s.at),b=a+1>=s.len?0:a+1;
    const float y=memory[i][a]+(memory[i][b]-memory[i][a])*s.frac;
    s.at+=1.f;if(s.at>=float(s.len))s.at-=float(s.len);
    s.lp+=s.damper*dampScale*(y-s.lp);
    memory[i][a]=std::clamp(in*s.excite+s.lp*s.fb,-1.5f,1.5f);
    s.energy+=.0004f*(y*y-s.energy);
    out.l+=y*(1-s.pan);out.r+=y*(1+s.pan);
    ++used;
   }
   // Eight unrelated strings add incoherently: normalise on sqrt(count) so a
   // single-note resonance and a full chord bloom at the same level.
   const float norm=mix/std::sqrt(float(std::max(1u,used)));
   out.l*=norm;out.r*=norm;
   // The bank may colour the piano but never lead it.
   out.l=std::clamp(out.l,-.8f,.8f);out.r=std::clamp(out.r,-.8f,.8f);
   return out;
  }
};
}
