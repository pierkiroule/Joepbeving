#include "../app/src/main/cpp/Demo.hpp"
#include <cassert>
#include <fstream>
#include <iterator>
#include <iostream>
int main(int argc,char**argv){
 assert(argc==2);std::ifstream f(argv[1],std::ios::binary);
 assert(f);std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)),{});
 organique::PianoCore p;assert(p.load(data.data(),data.size()));
 data.clear();data.shrink_to_fit();
 organique::DemoPlayer demo;
 std::array<float,193*2>b{};
 for(unsigned rate:{44100u,48000u}){
  p.setRate(rate);demo.setRate(rate);demo.start(p);assert(demo.active());
  unsigned frames=0;double sum=0;float peak=0;
  while(frames<rate*29+193){
   demo.render(p,b.data(),193);frames+=193;
   for(float x:b){assert(std::isfinite(x)&&std::abs(x)<=.78001f);sum+=x*x;peak=std::max(peak,std::abs(x));}
  }
  assert(!demo.active()&&p.lost()==0&&sum>1&&peak>.05);
  demo.start(p);for(int k=0;k<200;k++)demo.render(p,b.data(),193);
  assert(demo.active()&&p.active()>0);
  demo.stop(p);assert(!demo.active());
  for(int k=0;k<140;k++)demo.render(p,b.data(),193);
  assert(p.active()==0);
  std::cout<<"Demo "<<rate<<" Hz: 29 s, odd blocks, repeat/stop, no lost voices, peak "<<peak<<"\n";
 }
}
