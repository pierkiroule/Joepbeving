#pragma once
#include <algorithm>
#include <cmath>

namespace organique {
// Pure, allocation-free response curves shared by the live engine and the
// offline renderer. Every value here is a function of MIDI input and of the
// two UI codes, so the same key press always produces the same voicing.

// Velocity to linear gain. The recorded takes are level-matched, so this
// curve carries the whole musical range: about -28 dB at MIDI 20 up to 0 dB
// at MIDI 127, close to the ~30 dB a real grand covers between pp and ff.
inline float velocityGain(float v){
 const float p=std::pow(std::clamp(v,0.f,1.f),.80f);
 return std::exp2(-6.f*(1.f-p));
}
// Effective velocity after the soft pedal, kept continuous so the timbre
// never jumps when the una corda moves.
inline float softVelocity(float velocity,float soft){return velocity-18.f*std::clamp(soft,0.f,1.f);}

// The recorded takes change at these effective velocities. Exactly one take
// is played at a time: summing two takes of the same string cancels partials
// wherever their phases disagree, which is measurably worse than the small
// timbre step it would smooth. Continuity comes from the velocity-driven
// voicing instead (see PianoCore::cutoff).
constexpr float layerEdge[2]={52.f,86.f};
// jitter is added to the effective velocity before the comparison, so a player
// sitting exactly on a boundary does not get the same take every time. The
// seam stops being a threshold one can hear and becomes part of the note-to-note
// variation of a real action.
inline int primaryLayer(float eff,float jitter=0.f){
 const float e=eff+jitter;
 return e<layerEdge[0]?0:e<layerEdge[1]?1:2;
}

// Felt is a continuous voicing, not a second instrument: it darkens the
// spectrum, slows the hammer contact and trims a little level. 0 is the
// open Noct piano, 1 is fully felted.
struct Felt {float cutoff=1,attack=1,level=1,tilt=1;};
inline Felt feltResponse(float amount){
 const float f=std::clamp(amount,0.f,1.f);
 Felt r;
 r.cutoff=std::exp2(-2.6f*f);  // extra lowpass pole: x0.16 at full felt
 r.attack=1.f+2.4f*f;          // longer contact, softer onset
 r.level=1.f-.16f*f;
 r.tilt=1.f-.30f*f;            // the felt also swallows the action noise
 return r;
}
// The felt is heard most on soft playing, where the hammer barely lifts.
inline float feltAmount(float felt,float velocity){
 const float f=std::clamp(felt,0.f,1.f),softness=1.f-std::clamp(velocity,0.f,1.f);
 return std::clamp(f*(.55f+.45f*softness),0.f,1.f);
}
}
