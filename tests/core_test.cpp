#include "../app/src/main/cpp/PianoCore.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
int main(int argc,char** argv){
 assert(argc==2);std::ifstream f(argv[1],std::ios::binary);assert(f);std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)),{});
 organique::PianoCore p;assert(!p.load(data.data(),8));assert(p.load(data.data(),data.size()));
 // The bank the app ships: Osiris Piano, mic A, two takes, 48 kHz.
 assert(p.zoneCount()==103);assert(p.layers()==2);p.setRate(48000);
 std::array<float,480*2> b{};float peak=0;double energy=0,early=0,late=0;
 auto run=[&](int blocks){double e=0;for(int k=0;k<blocks;k++){p.render(b.data(),480);for(float x:b){assert(std::isfinite(x));assert(std::abs(x)<=.78001f);peak=std::max(peak,std::abs(x));e+=x*x;}}return e;};
 assert(run(3)==0);p.event(0x90,45,90);early=run(10);assert(early>.01);p.event(0xb0,64,127);p.event(0x80,45,0);assert(p.active()>0);energy=run(20);assert(energy>0);p.event(0xb0,64,0);late=run(250);assert(p.active()==0);assert(late>0);
 p.reset();for(int n=21;n<85;n++)p.event(0x90,n,127);assert(p.active()==64);p.event(0x90,108,127);assert(p.lost()==1);assert(run(50)>0);p.panic();run(40);assert(p.active()==0);assert(run(5)<1e-9);
 // Check the actual stereo bank at the two common output rates and across
 // the velocity transition. These tests complement on-device listening.
 for(unsigned rate:{44100u,48000u}){
  p.setRate(rate);
  for(int note:{36,60,84}){
   double softEnergy=0,hardEnergy=0;
   for(int velocity:{30,100}){
    p.reset();p.event(0x90,note,velocity);
    double sum=0,side=0,mid=0;
    for(int k=0;k<30;k++){p.render(b.data(),480);for(int i=0;i<480;i++){
     float l=b[2*i],r=b[2*i+1];assert(std::isfinite(l)&&std::isfinite(r));
     assert(std::abs(l)<=.78001f&&std::abs(r)<=.78001f);
     sum+=l*l+r*r;side+=(l-r)*(l-r);mid+=(l+r)*(l+r);
    }}
    assert(sum>.001&&side>sum*.001&&mid>sum*.1);
    if(velocity==30)softEnergy=sum;else hardEnergy=sum;
   }
   assert(hardEnergy>softEnergy*3);
  }
 }
 std::cout<<"Native DSP: "<<p.zoneCount()<<" stereo regions, "<<p.layers()<<" velocity layers, 44.1/48 kHz, 64 voices, sustain, release, clipping protection verified. Peak "<<peak<<"\n";
}
