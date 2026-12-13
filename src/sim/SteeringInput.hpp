#pragma once
#include "core/FixedClock.hpp"
#include "core/Math.hpp"

namespace autodromo {
// Converts a held left/right key to a steering command in simulation time.
// No track, reference lap or render-rate input. The stick is already analog.
class SteeringInput {
    int direction_{};
    int ticks_{};
    static float ease(float x) {
        float t=saturate(x);
        return t*t*(3.f-2.f*t);
    }
public:
    float step(float analog,int keys,float speed) {
        constexpr int first=FixedClock::hz/8,full=first+FixedClock::hz/2;
        if(!keys) {
            reset();
            return analog;
        }
        if(keys!=direction_) ticks_=0;
        direction_=keys;
        ticks_=std::min(full,ticks_+1);
        // Give a short press immediate, finer control at high speed. Holding
        // the key restores the entire range of the existing virtual rack.
        float fast=ease((std::abs(speed)-14.f)/35.f);
        float held=ease(float(ticks_-first)/(full-first));
        float gain=1.f-.69f*fast*(1.f-held);
        return std::clamp(analog+keys*gain,-1.f,1.f);
    }
    void reset() {ticks_=direction_=0;}
};
}
