#pragma once
#include "sim/Race.hpp"
#include <algorithm>
#include <cmath>

namespace autodromo {
// Same two-cut Bus Stop maneuver in the CPU and GPU classification tests.
inline constexpr float busStopOffset=9.25f;

// Approach Spa's chicanes on driver inputs alone. Use 2268 m for Les
// Combes and 6600 m with late=true for the final Bus Stop. A small offset
// stays within the track, a larger one aims beyond both inside kerbs.
inline Controls approachShortcut(Race& race,const Vehicle& player,float centre,float offset,
                                 bool late=false,bool wide=false) {
    auto input=race.scriptedInput();
    float s=player.contact().road.distance;
    if(s<=centre-300 || s>=centre+175) return input;
    float speed=std::max(0.f,player.state().speed);
    auto apex=[&](float at) {
        float x=std::abs(s+7+speed*.63f-at)/(late?44.f:wide?72.f:69.f);
        return x>=1?0.f:.5f+.5f*std::cos(pi*x);
    };
    input=player.benchmarkInput(late?1.16f:wide?1.07f:1.18f,offset*(apex(centre)-apex(centre+(late?54:90))));
    float target=late?8.f:wide?16.f:21.5f;
    input.throttle=std::max(input.throttle,saturate((target-speed)*.65f));
    input.brake=std::min(input.brake,saturate((speed-target)*.34f));
    return input;
}
}
