#include "../app/src/main/cpp/Demo.hpp"
#include "../app/src/main/cpp/Studio.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc,char** argv){
 assert(argc==3);
 auto read=[](const char* path){std::ifstream f(path,std::ios::binary);assert(f);return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),{});};
 organique::PianoCore p;
 {auto b=read(argv[1]);assert(p.load(b.data(),b.size()));}
 {auto b=read(argv[2]);assert(!p.loadMechanics(b.data(),8));assert(p.loadMechanics(b.data(),b.size()));}
 assert(p.mechanicsCount()==161);
 std::array<float,480*2> b{};
 auto run=[&](int blocks){double e=0;for(int k=0;k<blocks;k++){p.render(b.data(),480);for(float x:b){assert(std::isfinite(x));assert(std::abs(x)<=.78001f);e+=x*x;}}return e;};
 for(unsigned rate:{44100u,48000u}){
  p.setRate(rate);assert(run(4)==0);
  auto events=[&]{return p.mechanicalEvents();};
  auto delta=[&](auto action){const auto before=events();action();return events()-before;};
  // A struck key makes the action speak once; the release adds the key return
  // and the damper landing.
  assert(delta([&]{p.event(0x90,60,70);})==1);assert(run(30)>0);
  assert(delta([&]{p.event(0x80,60,45);})==2);assert(run(20)>0);
  p.reset();
  assert(delta([&]{p.event(0xb0,64,127);})==1);
  assert(delta([&]{p.event(0xb0,64,127);})==0);
  // With the pedal down the strike also wakes the recorded string tails.
  assert(delta([&]{p.event(0x90,48,70);})==3);run(20);
  // Pedal still down: the release is key noise only, the strings keep ringing.
  assert(delta([&]{p.event(0x80,48,35);})==1);assert(p.active()>0);
  // Lifting the pedal drops every damper that is off its key: pedal noise plus
  // the recorded damper landing on the released note.
  assert(delta([&]{p.event(0xb0,64,0);})==2);run(50);
  // Half-pedal travel is audible; a tiny wiggle is not.
  assert(delta([&]{p.event(0xb0,64,20);})==1);run(3);
  assert(delta([&]{p.event(0xb0,64,23);})==0);
  p.panic();run(80);assert(p.active()==0&&p.mechanicalVoices()==0);
  p.setSound(organique::defaultSound|(2u<<7)|(1u<<16));p.reset();
  assert(run(25)==0);p.event(0x90,48,80);p.event(0x90,60,70);p.event(0x90,67,75);assert(run(200)>0);assert(p.generatedParticles()>0);auto n=p.generatedParticles();
  p.event(0x80,48,64);p.event(0x80,60,64);p.event(0x80,67,64);run(200);assert(p.generatedParticles()==n);
  p.panic();run(120);assert(p.active()==0);assert(run(4)<1e-8);
  p.setSound(organique::defaultSound|(1u<<7)|(2u<<16));p.reset();
  for(int j=0;j<8;j++){p.event(0x90,60+j,85);run(120);p.event(0x80,60+j,50);}
  assert(p.generatedParticles()>0&&p.generatedGrains()>0);assert(p.lost()==0);
  p.setSound(organique::defaultSound);p.reset();
 }
 // The space control changes the actual stereo field without phase cancellation.
 auto stereoEnergy=[&](uint32_t settings,int note){
  p.setSound(settings);p.reset();p.event(0x90,note,82);double l=0,r=0,mid=0,side=0;
  for(int j=0;j<90;j++){p.render(b.data(),480);for(int i=0;i<480;i++){
    const float a=b[2*i],c=b[2*i+1];l+=a*a;r+=c*c;mid+=(a+c)*(a+c);side+=(a-c)*(a-c);
  }}
  assert(mid>(l+r)*.25&&side>0);return std::array<double,3>{l,r,side/(l+r)};
 };
 auto near=stereoEnergy(organique::defaultSound|(1u<<25),48);
 auto far=stereoEnergy(organique::defaultSound|(101u<<25),48);
 auto high=stereoEnergy(organique::defaultSound|(101u<<25),84);
 assert(far[0]/far[1]>near[0]/near[1]);
 // The register has to widen the field, but the L/R ratio is not the measure to
 // use for it any more: the recordings of this bank carry their own balance,
 // measured between +2.5 dB and -8.3 dB across the keyboard, and it swamps a
 // pan of a few decibels. The side share is the part the engine controls.
 assert(high[2]>far[2]*1.5);assert(std::abs(far[2]-near[2])>.005);
 p.setSound(organique::defaultSound);p.reset();
 // Test the actual audio difference of every organic particle, rather than
 // just a UI toggle. Long held notes must generate detail, then stop.
 auto phrase=[&](uint32_t sound,uint32_t tone){
  p.setSound(sound);p.setTone(tone);p.reset();p.event(0x90,60,55);
  std::vector<float> out;for(int j=0;j<240;j++){p.render(b.data(),480);out.insert(out.end(),b.begin(),b.end());}
  auto grains=p.generatedGrains();p.event(0x80,60,64);
  for(int j=0;j<100;j++){p.render(b.data(),480);out.insert(out.end(),b.begin(),b.end());}
  assert(p.generatedGrains()==grains);
  return out;
 };
 const auto base=phrase(organique::defaultSound,organique::defaultTone);
 auto rmsdiff=[&](const std::vector<float>& x,const std::vector<float>& y){double sum=0;assert(x.size()==y.size());for(size_t i=0;i<x.size();i++){double d=x[i]-y[i];sum+=d*d;}return std::sqrt(sum/x.size());};
 for(unsigned mode=1;mode<=3;mode++){
  auto other=phrase((organique::defaultSound&~(127u<<18))|(70u<<18)|(mode<<16),organique::defaultTone);
  const auto delta=rmsdiff(base,other);
  // Measured -55 to -57 dBFS on the shipped bank, so the particles are present
  // at about a thousandth of full scale and the three modes stay distinct.
  assert(delta>.0012);std::cout<<"Grain "<<mode<<" RMS difference "<<20*std::log10(delta)<<" dBFS\n";
 }
 auto felt=phrase(organique::defaultSound,(organique::defaultTone&~127u)|100u);
 assert(rmsdiff(base,felt)>.0005);
 auto mechanical=phrase(organique::defaultSound,(organique::defaultTone&~((127u<<7)|(127u<<14)))|(100u<<14));
 assert(rmsdiff(base,mechanical)>.00005);
 p.setTone(organique::defaultTone);p.setSound(organique::defaultSound);p.reset();
 // Correlation control and bass anchoring: strongly anti-phase bass is
 // suppressed, while an in-phase bass remains usable in mono.
 organique::StudioMix monoMix,antiMix;monoMix.set({});antiMix.set({});double mono=0,anti=0;
 for(unsigned i=0;i<96000;i++){float x=.15f*std::sin(2*organique::pi*60*i/48000);
  auto m=monoMix.process({x,x}),a=antiMix.process({x,-x});if(i>=48000){mono+=m.l*m.l+m.r*m.r;anti+=a.l*a.l+a.r*a.r;}}
 assert(mono>0&&anti<mono*.08);
 std::cout<<"Anti-phase 60 Hz energy reduction "<<10*std::log10(anti/mono)<<" dB\n";
 auto studio=p.studioCopy();assert(studio&&studio->mechanicsCount()==161&&studio->mechanicsReady());
 studio->event(0x90,45,65);studio->render(b.data(),480);studio->event(0x80,45,35);assert(studio->mechanicalEvents()==3);
 p.reset();organique::DemoPlayer demo;demo.start(p);for(int i=0;i<2900;i++){demo.render(p,b.data(),480);for(auto x:b)assert(std::isfinite(x)&&std::abs(x)<=.78001f);}assert(p.lost()==0);
 std::cout<<"161 authentic samples, pedal/key events, optional motion and grain, studio bank, silence and stereo peak verified.\n";
}
