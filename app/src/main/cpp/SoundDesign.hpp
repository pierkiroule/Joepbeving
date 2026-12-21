#pragma once
#include <algorithm>
#include <cstdint>

namespace organique {
// One integer makes UI updates atomic. The same value is saved in each take.
constexpr uint32_t defaultSound=66u|(35u<<9)|(25u<<18);
struct SoundDesign {
 int mechanics=66,motion=0,motionAmount=35,texture=0,textureAmount=25,depth=55;
 static SoundDesign decode(uint32_t x){
  const auto d=(x>>25)&127u;
  return {int(std::min(100u,x&127u)),int(std::min(2u,(x>>7)&3u)),int(std::min(100u,(x>>9)&127u)),int((x>>16)&3u),int(std::min(100u,(x>>18)&127u)),d?int(std::min(100u,d-1)):55};
 }
};
constexpr uint32_t defaultTone=50u|(50u<<7)|(50u<<14);
struct ToneDesign {
 int felt=50,mechanicalSpace=50,mechanicalPitch=50;
 static ToneDesign decode(uint32_t x){return {int(std::min(100u,x&127u)),int(std::min(100u,(x>>7)&127u)),int(std::min(100u,(x>>14)&127u))};}
};
}
