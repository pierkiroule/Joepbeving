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
  p.event(0x90,60,70);assert(run(30)>0);p.event(0x80,60,45);assert(p.mechanicalEvents()==2);assert(run(20)>0);
  p.reset();p.event(0xb0,64,127);assert(p.mechanicalEvents()==1);p.event(0xb0,64,127);assert(p.mechanicalEvents()==1);
  p.event(0x90,48,70);assert(p.mechanicalEvents()==3);run(20);
  p.event(0x80,48,35);assert(p.mechanicalEvents()==4);assert(p.active()>0);
  p.event(0xb0,64,0);assert(p.mechanicalEvents()==6);run(50);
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
 auto studio=p.studioCopy();assert(studio&&studio->mechanicsCount()==161&&studio->mechanicsReady());
 studio->event(0x90,45,65);studio->render(b.data(),480);studio->event(0x80,45,35);assert(studio->mechanicalEvents()==2);
 p.reset();organique::DemoPlayer demo;demo.start(p);for(int i=0;i<2900;i++){demo.render(p,b.data(),480);for(auto x:b)assert(std::isfinite(x)&&std::abs(x)<=.78001f);}assert(p.lost()==0);
 std::cout<<"161 authentic samples, pedal/key events, optional motion and grain, studio bank, silence and stereo peak verified.\n";
}
