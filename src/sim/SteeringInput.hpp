#pragma once
#include "Vehicle.hpp"

namespace autodromo {
struct DrivingKeys {
    int direction{}; // last held direction, −1 left, +1 right
    bool throttle{},brake{};
};

// Shape digital inputs in simulation time. The only feedback comes from
// the driver's own car. The racing line, ghost and opponents are unknown.
class SteeringInput {
    int direction_{},ticks_{},released_{};
    static float ease(float x) {
        float t=saturate(x);
        return t*t*(3.f-2.f*t);
    }
    static float rearSlip(const Pose& p) {
        return std::atan2(Vehicle::rear*p.yawRate-p.lateral,std::max(8.f,p.speed));
    }
    static float pedal(const Pose& p) {
        // The digital accelerator has no intermediate travel. Meter it only
        // when a driven tyre spins AND the rear axle is slipping sideways.
        float spin=std::max(p.wheels[2].slipRatio,p.wheels[3].slipRatio);
        if(spin<=.13f || p.speed<=7.f) return 1;
        float slide=ease((std::abs(rearSlip(p))-degrees(1.8f))/degrees(3.5f));
        return 1.f-.60f*ease((spin-.13f)/.20f)*slide*ease((p.speed-7.f)/10.f);
    }
    float release(const Pose& p) const {
        // Approximate the front wheels' tendency to align with their local
        // velocity during a slide. Blend back to centre in the last 150 ms.
        float angle=std::atan2(p.lateral+Vehicle::front*p.yawRate,p.speed);
        float remaining=.5f-float(released_)/FixedClock::hz;
        float weight=ease((std::abs(angle)-degrees(4))/degrees(2.5f))*
                     ease((p.speed-8)/9)*ease(remaining/.15f);
        float target=std::clamp(.55f*angle*weight,-degrees(3.5f),degrees(3.5f));
        return target/Vehicle::steeringLock(p,target);
    }
public:
    void press(int key) {direction_=key;ticks_=released_=0;}
    void reset() {press(0);}
    float step(float analog,int keys,const Pose& p) {
        constexpr int first=FixedClock::hz/8,full=first+FixedClock::hz/2;
        // A tap can begin and end within one 240 Hz tick. Give it a small
        // impulse, immediately interruptible by the opposite direction.
        if(!keys && ticks_<FixedClock::hz/60) keys=direction_;
        if(!keys) {
            if(direction_ && !analog && p.speed>8 && ++released_<=FixedClock::hz/2)
                return release(p);
            reset();
            return analog;
        }
        if(keys!=direction_ || released_) press(keys);
        ticks_=std::min(full,ticks_+1);
        float fast=ease((std::abs(p.speed)-14.f)/35.f);
        float held=ease(float(ticks_-first)/(full-first));
        float gain=1.f-.69f*fast*(1.f-held);
        // Move quickly through centre when the driver catches a slide. Once
        // across, allow finer control on the expanded opposite steering lock.
        float correction=ease((-keys*rearSlip(p)-degrees(1.4f))/degrees(4.f));
        float unwind=ease(-keys*p.steer/degrees(2.f));
        float opposite=std::max(held,std::lerp(.56f,1.f,unwind));
        gain=std::lerp(gain,opposite,correction*ease((p.speed-8)/11));
        return keys*gain;
    }
    Controls apply(Controls input,DrivingKeys keys,const Pose& p) {
        input.steer=step(input.steer,keys.direction,p);
        if(keys.throttle) input.throttle=std::max(input.throttle,pedal(p));
        if(keys.brake) input.brake=1;
        return input;
    }
};
}
