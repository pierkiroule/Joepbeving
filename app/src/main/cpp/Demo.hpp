#pragma once
#include "PianoCore.hpp"
#include <vector>
#include <algorithm>

namespace organique {
// Original O•° listening phrase. Built outside the real-time callback;
// the callback only consumes already prepared events.
struct DemoEvent { double time; int status,note,vel; };
inline std::vector<DemoEvent> demoScore(){
 std::vector<DemoEvent> events;
 auto add=[&](double t,int s,int n,int v){events.push_back({t,s+15,n,v});};
 auto note=[&](double t,int n,int v,double d){add(t,0x90,n,v);add(t+d,0x80,n,0);};
 struct Phrase{int bass,low,a,b,c,mel[5];};
 // A quiet set of original voicings: low body, mid-register chords and
 // a small, unhurried top line. Velocity range exposes all three layers.
 const Phrase bars[]={
 {33,45,57,60,64,{69,71,72,76,71}},
 {29,41,53,60,65,{69,67,65,72,69}},
 {36,48,55,60,64,{67,69,72,76,74}},
 {31,43,55,59,62,{71,74,79,76,74}},
 {33,45,57,60,64,{72,71,69,64,69}},
 };
 for(int i=0;i<5;i++){
  const auto& b=bars[i];double t=.25+i*4.65;
  add(t-.07,0xb0,64,0);add(t+.05,0xb0,64,127);
  note(t,b.bass,67+i*2,2.4);note(t+.09,b.low,51,2.0);
  note(t+.35,b.a,46+i,1.9);note(t+.39,b.b,52+i,1.8);note(t+.43,b.c,58,1.6);
  double ts[]={.70,1.46,2.30,3.05,3.89};
  int vs[]={76,62,88,68,54};
  for(int j=0;j<5;j++)note(t+ts[j],b.mel[j],vs[j]-(i==4?8:0),j==4?.55:.66);
  note(t+2.55,b.low,44,1.25);
  note(t+2.61,b.a,42,1.1);note(t+2.65,b.c,49,1.0);
 }
 // Final resonant chord, sustain then natural release.
 double t=23.55;add(t-.06,0xb0,64,0);add(t+.04,0xb0,64,127);
 note(t,33,65,2.9);note(t+.06,45,49,2.7);note(t+.12,57,44,2.4);
 note(t+.16,60,47,2.2);note(t+.20,64,54,2.1);note(t+.29,69,57,2.0);
 add(27.5,0xb0,64,0);

 std::stable_sort(events.begin(),events.end(),[](auto a,auto b){return a.time<b.time;});
 return events;
}
// Demo and live MIDI share precisely one sample engine and limiter.
// No prerecorded MP3 is used; there is no allocation or lock in render().
class DemoPlayer {
 const std::vector<DemoEvent> score=demoScore();
 unsigned rate=48000;
 int position=0;
 size_t index=0;
 bool playing=false;
 int at(size_t n)const{return int(score[n].time*rate+.5);}
public:
 void setRate(unsigned sr){rate=sr;playing=false;position=0;index=0;}
 bool active()const{return playing;}
 void stop(PianoCore& p){if(playing)p.event(0xbf,120,0);playing=false;}
 void start(PianoCore& p){stop(p);position=0;index=0;playing=true;}
 void render(PianoCore& p,float* out,int frames){
  int done=0;
  while(done<frames){
   if(!playing){p.render(out+done*2,frames-done);return;}
   while(index<score.size()&&at(index)<=position){
    const auto& e=score[index++];p.event(e.status,e.note,e.vel);
   }
   int end=std::min(position+frames-done,int(29*rate));
   if(index<score.size())end=std::min(end,at(index));
   const int n=end-position;
   if(n>0){p.render(out+done*2,n);done+=n;position=end;}
   if(position>=int(29*rate))stop(p);
  }
 }
};
}
