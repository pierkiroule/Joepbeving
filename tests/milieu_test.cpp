#include "../app/src/main/cpp/PianoCore.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
using namespace organique;
static uint32_t settings(unsigned mask,unsigned p=70,unsigned v=65,unsigned r=50){return mask|(p<<5)|(v<<12)|(r<<19);}
static void u32(std::vector<uint8_t>& b,unsigned n){for(int i=0;i<4;i++)b.push_back(uint8_t(n>>(8*i)));}
int main(int argc,char** argv){
 assert(argc>=2);
 std::ifstream f(argv[1],std::ios::binary);std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)),{});
 Milieu m;m.setRate(48000);
 assert(m.loadFactory(bytes.data(),bytes.size()));assert(m.factoryCount()>=20);
 assert(!m.loadFactory(bytes.data(),bytes.size()-1));
 // Every individual recorded grain is available at its original duration,
 // even with the adaptive engine disabled; audition cannot schedule a reply.
 m.set(0);unsigned heard=0;
 for(unsigned category=0;category<4;category++){
  for(unsigned index=0;m.audition(category,index);index++){
   double e=0;for(int i=0;i<48000;i++){float x=m.auditionSample();assert(std::abs(x)<=.72f);e+=x*x;}
   assert(e>.001);assert(m.auditionSample()==0);assert(m.generated()==0);heard++;
  }
 }
 assert(heard==m.factoryCount());assert(!m.audition(4,0));assert(!m.audition(5,0));
 assert(m.audition(0,0));for(int i=0;i<1200;i++)m.auditionSample();
 m.stopAudition();for(int i=0;i<301;i++)m.auditionSample();assert(m.auditionSample()==0);
 // A different hardware output rate also plays the one-shot once.
 m.setRate(44100);assert(m.audition(1,0));double e=0;for(int i=0;i<44100;i++){float x=m.auditionSample();e+=x*x;}assert(e>.001);assert(m.auditionSample()==0);m.setRate(48000);

 auto energy=[&](int n,float piano=0.f){double e=0;for(int i=0;i<n;i++){auto x=m.process(piano,432,false);assert(std::isfinite(x.l)&&std::isfinite(x.r));assert(std::abs(x.l)<.30f&&std::abs(x.r)<.30f);e+=x.l*x.l+x.r*x.r;}return e;};
 m.set(settings(15));assert(energy(48000)==0);
 m.note(60,40);assert(energy(6000)==0);double quiet=energy(48000);assert(quiet>0.001);assert(m.generated()>0);
 energy(120000);assert(energy(48000)<1e-10);
 m.clear();m.note(60,40);double normal=energy(54000);m.clear();m.note(60,40);double ducked=energy(54000,.8f);assert(ducked<normal*.2);
 for(unsigned cat=0;cat<4;cat++){
  m.clear();m.set(settings(1u<<cat));m.note(57,60);assert(energy(54000)>0.001);
 }
 m.set(0);m.clear();m.note(60,90);assert(energy(96000)==0);assert(m.generated()==0);
 // A previously silent personal family only sounds after a valid snapshot is loaded.
 m.set(settings(16));m.note(60,50);assert(energy(54000)==0);
 std::vector<uint8_t> b={'M','V','G','1'};u32(b,1);u32(b,4);u32(b,4800);
 for(int i=0;i<4800;i++){int16_t v=int16_t(6000*std::sin(i*.1));b.push_back(uint8_t(v));b.push_back(uint8_t(uint16_t(v)>>8));}
 assert(m.loadPersonal(b.data(),b.size()));assert(m.personalCount()==1);
 assert(m.audition(4,0));assert(!m.audition(4,1));double personalEnergy=0;for(int i=0;i<48000;i++){float v=m.auditionSample();personalEnergy+=v*v;}assert(personalEnergy>0.001);assert(m.auditionSample()==0);
 assert(!m.loadPersonal(b.data(),b.size()-1));
 m.note(60,50);assert(energy(54000)>0.001);m.panic();energy(96000);assert(energy(48000)<1e-10);
 assert(m.loadPersonal(nullptr,0)&&m.personalCount()==0);
 // Settings and captures do not leak across studio sessions.
 Milieu copy;copy.shareFactory(m);assert(copy.factoryCount()==m.factoryCount()&&copy.personalCount()==0);
 std::cout<<"Audition: "<<heard<<" factory grains and personal snapshot — OK\n";
 std::cout<<"Milieu: "<<m.factoryCount()<<" recorded grains, quiet="<<quiet<<", duck ratio="<<ducked/normal<<" — OK\n";
}
