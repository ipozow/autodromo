#pragma once
// Both strokes share a cosine profile. The motor parks between cycles.
// A point swept earlier in the return stroke keeps collecting rain while
// the arms wait, so do not clamp the cycle clock to the motor position.
#ifndef __METAL_VERSION__
#include <cmath>
namespace autodromo {
#endif
namespace wiperClock {
#ifndef __METAL_VERSION__
using std::floor;
#endif
inline constexpr float hz(bool storm) {return storm?1.24f:.72f;}
inline constexpr float drive(bool storm) {return storm?1.02f:1.22f;}
inline float cycle(bool storm,float seconds) {
    float count=seconds*hz(storm);
    return count-floor(count);
}
inline float phase(float cycle,bool storm) {
    float t=cycle*drive(storm);
    return t<1.f?t:1.f;
}
// 'visit' is the position in a full out-and-back stroke (0 to 0.5 on
// the way out). Both visits must fall before the park interval.
inline float sincePass(float cycle,float visit,bool storm) {
    float outward=visit/drive(storm);
    float back=(1.f-visit)/drive(storm);
    float last=cycle>=back?back:(cycle>=outward?outward:back-1.f);
    return (cycle-last)/hz(storm);
}
}
#ifndef __METAL_VERSION__
}
#endif
