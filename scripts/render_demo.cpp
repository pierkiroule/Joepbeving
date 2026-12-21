#include "../app/src/main/cpp/Demo.hpp"
#include <fstream>
#include <iterator>
#include <iostream>
#include <vector>
#include <algorithm>
#include <cstdlib>

// Original short listening phrase. Exactly the same native DSP as Android,
// no added compression, EQ or loudness normalization on the exported sound.
int main(int argc,char**argv){
 if(argc!=3&&argc!=4)return 1;
 std::ifstream f(argv[1],std::ios::binary);
 if(!f)return 2;
 std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)),{});
 organique::PianoCore p;if(!p.load(data.data(),data.size()))return 3;
 constexpr int rate=48000;p.setRate(rate);data.clear();data.shrink_to_fit();
 if(argc==4){std::ifstream m(argv[3],std::ios::binary);if(!m)return 7;std::vector<uint8_t> v((std::istreambuf_iterator<char>(m)),{});if(!p.loadMechanics(v.data(),v.size()))return 8;}
 organique::DemoPlayer demo;demo.setRate(rate);demo.start(p);
 std::ofstream out(argv[2],std::ios::binary);if(!out)return 4;
 std::array<float,256*2> b{};int frame=0;double sum=0;float peak=0;
 while(frame<29*rate){
  int n=std::min(256,29*rate-frame);demo.render(p,b.data(),n);
  for(int j=0;j<n*2;j++){auto x=b[j];if(!std::isfinite(x))return 5;peak=std::max(peak,std::abs(x));sum+=x*x;}
  out.write(reinterpret_cast<const char*>(b.data()),n*2*sizeof(float));frame+=n;
 }
 std::cout<<"Demo: 29 s, stereo, peak "<<20*std::log10(peak)<<" dBFS, RMS "<<10*std::log10(sum/(29*rate*2))<<" dBFS, refused voices "<<p.lost()<<"\n";
 return p.lost()?6:0;
}
