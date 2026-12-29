#pragma once
#include "Track.hpp"

namespace autodromo {
enum class PitPhase : unsigned { track, approach, lane, stopped, exit, merge };

// Dimensions in metres along the surveyed centre line. The pit apron is
// bounded by the same guard rail as the racing surface. Its handedness,
// elevation, box markings and trajectory all come from this layout.
struct PitLane {
    static constexpr float entry=-124,limit=-72,blend=16,release=88;
    static constexpr float speed=15.6f;
    static constexpr unsigned boxes=6;
    static constexpr float box(unsigned i) {return -10.f-7.6f*i;}
    static constexpr bool apron(float s) {return s>=entry && s<release+10;}
    const float side;
    explicit PitLane(const Track& track):side(track.mountain()?-1.f:1.f) {}
    float center(const Station& at) const {
        return side*.5f*(at.width+at.boundary(side)+.4f);
    }
    static float transition(float from,float to,float s) {
        float t=saturate((s-from)/(to-from));
        return t*t*(3.f-2.f*t);
    }
    float path(const Station& ahead,float s,float origin) const {
        float offset=std::lerp(origin,center(ahead),transition(entry,limit,s));
        return std::lerp(offset,side*2.7f,transition(blend,release,s));
    }
};
}
