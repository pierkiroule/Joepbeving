// Performance and non-regression checks for the live engine.
//
// These are not benchmarks for a leaderboard: they are guard rails. Each number
// below is a promise the engine makes to the callback, and the thresholds are
// set several times looser than what a GitHub runner measures so that a slower
// machine still passes. What they catch is a change that quietly makes the
// audio thread allocate, or that doubles the cost of playing nothing.
#include "../app/src/main/cpp/PianoCore.hpp"
#include <cassert>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <new>
#include <vector>

using namespace organique;

namespace {
std::atomic<long> allocations{0};
std::atomic<bool> counting{false};
}

// The audio callback must never allocate: malloc can take a lock, and a lock can
// be held by a thread the scheduler has just put to sleep. Counting the calls is
// the only way to be sure.
void* operator new(std::size_t n){
 if(counting.load(std::memory_order_relaxed))allocations.fetch_add(1,std::memory_order_relaxed);
 if(void* p=std::malloc(n?n:1))return p;
 throw std::bad_alloc();
}
void* operator new[](std::size_t n){return operator new(n);}
void* operator new(std::size_t n,std::align_val_t a){
 if(counting.load(std::memory_order_relaxed))allocations.fetch_add(1,std::memory_order_relaxed);
 void* p=nullptr;
 if(posix_memalign(&p,std::size_t(a),n?n:1))throw std::bad_alloc();
 return p;
}
void* operator new[](std::size_t n,std::align_val_t a){return operator new(n,a);}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}
void operator delete[](void* p,std::size_t)noexcept{std::free(p);}
void operator delete(void* p,std::align_val_t)noexcept{std::free(p);}
void operator delete[](void* p,std::align_val_t)noexcept{std::free(p);}

namespace {
std::vector<uint8_t> slurp(const char* path){
 std::ifstream f(path,std::ios::binary);
 return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
}
struct Meter {
 double nsPerFrame=0,peak=0;
};
// Renders a fixed span and reports the cost of one sample frame. The block size
// is the one Oboe hands us on a normal device.
Meter measure(PianoCore& p,double seconds,int block=256){
 std::vector<float> out(size_t(block)*2);
 const int frames=int(seconds*48000);
 const auto start=std::chrono::steady_clock::now();
 float peak=0;
 for(int at=0;at<frames;at+=block){
  p.render(out.data(),block);
  for(float v:out)peak=std::max(peak,std::abs(v));
 }
 const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
 return {us/double(frames)*1000.0,peak};
}
}

int main(int argc,char** argv){
 if(argc<3){std::fprintf(stderr,"usage: perf_test piano.bin mechanics.bin\n");return 1;}
 const auto bank=slurp(argv[1]),mech=slurp(argv[2]);
 PianoCore p;
 if(!p.load(bank.data(),bank.size())){std::fprintf(stderr,"bank did not load\n");return 1;}
 if(!p.loadMechanics(mech.data(),mech.size())){std::fprintf(stderr,"mechanics did not load\n");return 1;}
 p.setRate(48000);
 p.setAmbience(0);

 // ---- 1. The callback allocates nothing ---------------------------------
 {
  p.reset();p.event(0xb0,64,127);
  for(int n=24;n<88;n++)p.event(0x90,n,110);
  std::vector<float> out(512);
  p.render(out.data(),256);          // warm up: first touch, first grain, caches
  allocations=0;counting=true;
  for(int i=0;i<32;i++)p.render(out.data(),256);
  counting=false;
  const long count=allocations.load();
  std::printf("Callback: %ld allocations over 32 blocks\n",count);
  assert(count==0);
 }

 // ---- 2. Latency contract -----------------------------------------------
 {
  const unsigned samples=PianoCore::latencySamples();
  const double ms=1000.0*samples/48000.0;
  std::printf("Latency: %u samples of look-ahead, %.2f ms at 48 kHz\n",samples,ms);
  assert(samples<=64);               // growing this is a latency regression
  assert(ms<2.0);
 }

 // ---- 3 and 4. Both rates, playing nothing and playing everything --------
 // A phone runs at whichever rate the device negotiated, so both have to hold.
 for(int rate:{44100,48000}){
  p.setRate(rate);
  p.reset();
  const auto idle=measure(p,2.0);
  // Four times what the reference machine needs, so a slow runner still passes.
  assert(idle.nsPerFrame<1200.0);
  p.reset();p.event(0xb0,64,127);
  for(int n=24;n<88;n++)p.event(0x90,n,110);
  const auto full=measure(p,2.0);
  const double realtime=1.0/(full.nsPerFrame*rate/1e9);
  std::printf("%d Hz: idle %.1f ns, 64 voices %.1f ns per frame, %.1fx real time, peak %.5f\n",
              rate,idle.nsPerFrame,full.nsPerFrame,realtime,full.peak);
  assert(full.peak<=.78001f);
  assert(realtime>3.0);
 }

 // ---- 5. A long tail costs no more than a short one -----------------------
 // Denormals are the classic way for a decaying filter to become slower the
 // quieter it gets. Flushing them keeps the last second as cheap as the first.
 {
  p.setRate(48000);
  p.reset();p.event(0x90,60,100);
  const auto head=measure(p,1.0);
  measure(p,12.0);                    // let everything fall away
  const auto tail=measure(p,1.0);
  std::printf("Tail: %.1f ns per frame against %.1f while sounding\n",tail.nsPerFrame,head.nsPerFrame);
  assert(tail.nsPerFrame<head.nsPerFrame*2.0);
 }

 std::printf("Performance: no allocation in the callback, cost bounded, tail flat.\n");
 return 0;
}
