#include "../app/src/main/cpp/Studio.hpp"
#include <iostream>
#include <cassert>
#include <fstream>
#include <iterator>
#include <cstdio>
int main(int argc,char**argv){
 assert(argc==2);std::ifstream f(argv[1],std::ios::binary);assert(f);
 std::vector<uint8_t>d((std::istreambuf_iterator<char>(f)),{});organique::PianoCore p;assert(p.load(d.data(),d.size()));d.clear();d.shrink_to_fit();
 const std::vector<organique::StudioEvent> events={{0,0x90,36,82},{150000,0x90,60,78},{300000,0x90,67,86},{620000,0xb0,64,127},{900000,0x80,36,0},{1200000,0x80,60,0},{1400000,0x80,67,0},{2200000,0xb0,64,0}};
 const auto dir=std::string("/tmp/o-studio-test");
 auto a=organique::produce(p,events,2500000,{},dir+"-a"),b=organique::produce(p,events,2500000,{{-1,0},{800000,3},{900000,1}},dir+"-b");
 assert(a.ok&&b.ok&&a.peak<=-1.49&&b.peak<=-1.49&&a.lufs>-35&&b.lufs>-35&&a.lost==0&&b.lost==0);
 std::ifstream x(dir+"-a.wav",std::ios::binary),y(dir+"-b.wav",std::ios::binary);std::vector<char> u((std::istreambuf_iterator<char>(x)),{}),v((std::istreambuf_iterator<char>(y)),{});
 assert(u.size()==44+uint64_t(a.seconds*48000)*6&&u.size()==v.size()&&u!=v);
 assert(!organique::produce(p,events,0,{},dir+"-invalid").ok);assert(p.active()==0&&p.zoneCount()==90);
 for(auto t:{"-a","-b"})for(auto s:{".f32",".wav","-preview.wav",".peaks"})std::remove((dir+t+s).c_str());
 std::cout<<"Studio: independent renderer, tagged mix differs, 24-bit WAV, preview, approximate gated LUFS "<<a.lufs<<", oversampled peak "<<a.peak<<" dBTP, no lost notes\n";
}
