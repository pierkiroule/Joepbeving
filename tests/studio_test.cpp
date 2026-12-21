#include "../app/src/main/cpp/Studio.hpp"
#include <iostream>
#include <cassert>
#include <fstream>
#include <iterator>
#include <cstdio>
int main(int argc,char**argv){
 assert(argc==2||argc==3);std::ifstream f(argv[1],std::ios::binary);assert(f);
 std::vector<uint8_t>d((std::istreambuf_iterator<char>(f)),{});organique::PianoCore p;assert(p.load(d.data(),d.size()));d.clear();d.shrink_to_fit();
 if(argc==3){std::ifstream m(argv[2],std::ios::binary);assert(m);std::vector<uint8_t> v((std::istreambuf_iterator<char>(m)),{});assert(p.loadMechanics(v.data(),v.size()));}
 const std::vector<organique::StudioEvent> events={{0,0x90,36,82},{150000,0x90,60,78},{300000,0x90,67,86},{620000,0xb0,64,127},{900000,0x80,36,0},{1200000,0x80,60,0},{1400000,0x80,67,0},{2200000,0xb0,64,0}};
 const auto dir=std::string("/tmp/o-studio-test");
 auto a=organique::produce(p,events,2500000,{},dir+"-a"),b=organique::produce(p,events,2500000,{{-1,0},{800000,3},{900000,1}},dir+"-b");
 assert(a.ok&&b.ok&&a.peak<=-1.49&&b.peak<=-1.49&&a.lufs>-35&&b.lufs>-35&&a.lost==0&&b.lost==0);
 std::ifstream x(dir+"-a.wav",std::ios::binary),y(dir+"-b.wav",std::ios::binary);std::vector<char> u((std::istreambuf_iterator<char>(x)),{}),v((std::istreambuf_iterator<char>(y)),{});
 assert(u.size()==44+uint64_t(a.seconds*48000)*6&&u.size()==v.size()&&u!=v);
 // The two PCM containers must decode to the same waveform (apart from
 // independent dither/rounding at 16 bits). Test signed 24-bit values,
 // byte order, block alignment, and actual encoded sample peak.
 std::ifstream q(dir+"-a-preview.wav",std::ios::binary);
 std::vector<uint8_t> sixteen((std::istreambuf_iterator<char>(q)),{});
 assert(sixteen.size()==44+uint64_t(a.seconds*48000)*4);
 assert(uint8_t(u[20])==1&&uint8_t(u[22])==2&&uint8_t(u[32])==6&&uint8_t(u[34])==24);
 assert(sixteen[20]==1&&sixteen[22]==2&&sixteen[32]==4&&sixteen[34]==16);
 size_t ns=(u.size()-44)/3;double maxError=0,encodedPeak=0,energy=0;
 for(size_t i=0;i<ns;i++){
  const auto k=44+3*i,j=44+2*i;
  const uint32_t v=uint8_t(u[k])|(uint32_t(uint8_t(u[k+1]))<<8)|(uint32_t(uint8_t(u[k+2]))<<16);
  int32_t val=v&0x800000u?int32_t(v)-0x1000000:int32_t(v);
  uint32_t z=sixteen[j]|(uint32_t(sixteen[j+1])<<8);
  int32_t val16=z&0x8000u?int32_t(z)-65536:int32_t(z);
  double hi=val/8388607.,lo=val16/32767.;
  maxError=std::max(maxError,std::abs(hi-lo));encodedPeak=std::max(encodedPeak,std::abs(hi));energy+=hi*hi;
 }
 assert(maxError<.00007&&encodedPeak<.709&&energy>.001);
 assert(a.peak<=-2.99&&b.peak<=-2.99);
 // Measure the real sample's fundamental after tuning; do not assume the
 // source recording is precisely at nominal A=440 due to natural stretch.
 std::array<float,480*2> frame{};
 auto frequency=[&](int hz){
  p.setTuning(hz);p.reset();p.event(0x90,69,75);
  std::vector<double> samples;for(int k=0;k<110;k++){
   p.render(frame.data(),480);if(k>=30)for(unsigned j=0;j<480;j++)samples.push_back(.5*(frame[2*j]+frame[2*j+1]));
  }
  double best=0,bestF=0;
  for(double f=420;f<450;f+=.1){
   const double w=2*organique::pi*f/48000,cs=std::cos(w);
   double q1=0,q2=0;for(auto val:samples){double q0=val+2*cs*q1-q2;q2=q1;q1=q0;}
   double magnitude=q1*q1+q2*q2-2*cs*q1*q2;
   if(magnitude>best){best=magnitude;bestF=f;}
  }
  assert(best>0);return bestF;
 };
 double f440=frequency(440),f432=frequency(432);
 assert(std::abs(f432/f440-432./440.)<.001);
 p.reset();
 auto c=organique::produce(p,events,2500000,{},dir+"-c",organique::defaultSound,432);
 assert(c.ok&&c.peak<=-2.99&&c.lost==0);
 std::vector<organique::StudioEvent> dense={{0,0xb0,64,127}};
 for(int n=30;n<78;n++)dense.push_back({1000,0x90,n,127});
 for(int n=30;n<78;n++)dense.push_back({600000,0x80,n,0});
 for(int n=36;n<84;n++)dense.push_back({800000,0x90,n,118});
 for(int n=36;n<84;n++)dense.push_back({1450000,0x80,n,0});
 dense.push_back({1700000,0xb0,64,0});
 auto stress=organique::produce(p,dense,2000000,{{-1,1},{-1,1},{-1,3},{-1,5},{-1,5}},dir+"-stress",organique::defaultSound,432);
 assert(stress.ok&&stress.peak<=-2.99&&stress.lost==0);
 std::cout<<"Dense sustained chords: "<<stress.peak<<" dBTP, "<<stress.lufs<<" LUFS, zero lost notes.\n";
 std::cout<<"Pitch: "<<f440<<" -> "<<f432<<" Hz; PCM16/24 decoded error "<<maxError<<"; sample peak "<<encodedPeak<<"\n";
 assert(!organique::produce(p,events,0,{},dir+"-invalid").ok);assert(p.active()==0&&p.zoneCount()==103);
 for(auto t:{"-a","-b","-c","-stress"})for(auto s:{".f32",".wav","-preview.wav",".peaks"})std::remove((dir+t+s).c_str());
 std::cout<<"Studio: independent renderer, tagged mix differs, 24-bit WAV, preview, approximate gated LUFS "<<a.lufs<<", oversampled peak "<<a.peak<<" dBTP, no lost notes\n";
}
