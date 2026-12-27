#pragma once
#include "Vehicle.hpp"

namespace autodromo {
inline constexpr float tireOverlap=.18f; // metres past the kerb
inline bool beyondTrackLimits(const Track& track,float d,const Pose& pose) {
    // The physics step already sampled the four surfaces. Any tire on
    // asphalt or kerb clears the timer, even under braking or wheel lift.
    for(const auto& w:pose.wheels)
        if(w.surface==Surface::asphalt || w.surface==Surface::kerb) return false;
    // Only reproject when all four centres were outside. Use the local
    // width at each wheel, including wider grid and pit straights.
    auto forward=direction(pose.heading);
    int hint=int(d/track.spacing());
    for(unsigned i=0;i<pose.wheels.size();++i) {
        auto ref=Vehicle::wheelOffset(i);
        auto patch=track.project(pose.position+ref.y*forward+ref.x*rightOf(forward),hint);
        if(std::abs(patch.offset)<=patch.road.width+Track::kerbWidth+tireOverlap) return false;
    }
    return true;
}
}
