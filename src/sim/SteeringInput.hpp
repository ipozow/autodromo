#pragma once
#include "Vehicle.hpp"
#include <mutex>
#include <utility>

namespace autodromo {
struct DrivingKeys {
    int direction{}; // last held direction, −1 left, +1 right
    bool throttle{},brake{};
};

enum class DriveKey : std::uint8_t { w,s,a,d,up,down,left,right,count };

// AppKit owns presses. Either AppKit or the independent keyboard callback
// can release a physical key. Neither producer needs to touch the renderer.
class DrivingKeyboard {
    std::mutex mutex_;
    std::array<unsigned,unsigned(DriveKey::count)> held_{};
    unsigned order_{};
    int tap_{};
    unsigned last(DriveKey a,DriveKey b) const {
        return std::max(held_[unsigned(a)],held_[unsigned(b)]);
    }
    int direction() const {
        auto left=last(DriveKey::a,DriveKey::left),right=last(DriveKey::d,DriveKey::right);
        return (right>left)-(left>right);
    }
public:
    struct Sample { DrivingKeys keys; int tap; };
    void change(DriveKey key,bool down) {
        if(key==DriveKey::count) return;
        std::lock_guard lock(mutex_);
        auto& physical=held_[unsigned(key)];
        if(bool(physical)==down) return;
        int previous=direction();
        physical=down?++order_:0;
        // Preserve a tap shorter than a tick. Releasing an overlapping
        // direction must never manufacture another tap of the older key.
        if(auto current=direction();down && current!=previous) tap_=current;
    }
    Sample consume() {
        std::lock_guard lock(mutex_);
        return {{direction(),last(DriveKey::w,DriveKey::up)!=0,last(DriveKey::s,DriveKey::down)!=0},
                std::exchange(tap_,0)};
    }
    void clear() {
        std::lock_guard lock(mutex_);
        held_={};
        order_=tap_=0;
    }
};

// Shape digital inputs in simulation time. The only feedback comes from
// the driver's own car. The racing line, ghost and opponents are unknown.
class SteeringInput {
    int direction_{},ticks_{},returnTicks_{};
    bool tapOnly_{};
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
public:
    static constexpr int centerTicks=FixedClock::hz/10;
    void press(int key) {direction_=key;ticks_=returnTicks_=0;tapOnly_=key!=0;}
    void reset() {press(0);}
    void cancel() {
        // A tap entirely between samples starts after the physical
        // release. Its short impulse counts toward the return deadline.
        if(direction_) returnTicks_=centerTicks-(tapOnly_?ticks_:0);
        direction_=ticks_=0;
        tapOnly_=false;
    }
    float step(float analog,int keys,const Pose& p) {
        constexpr int first=FixedClock::hz/8,full=first+FixedClock::hz/2;
        // Replay only taps that began and ended between samples. A
        // direction already seen down must stop commanding on release,
        // even if held for one tick during a rapid reversal.
        if(keys && keys!=direction_) press(keys);
        if(keys || analog) tapOnly_=false;
        if(tapOnly_ && ticks_<FixedClock::hz/60) keys=direction_;
        if(!keys) {
            cancel();
            if(analog || !p.steer) returnTicks_=0;
            return analog;
        }
        ticks_=std::min(full,ticks_+1);
        float fast=ease((std::abs(p.speed)-14.f)/35.f);
        float held=ease(float(ticks_-first)/(full-first));
        float gain=1.f-.69f*fast*(1.f-held);
        // Move quickly through centre when the driver catches a slide. Once
        // across, allow finer control on the expanded opposite steering lock.
        float correction=ease((-keys*rearSlip(p)-degrees(1.4f))/degrees(4.f));
        float unwind=ease(-keys*p.steer/degrees(2.f));
        float opposite=std::max(held,std::lerp(.72f,1.f,unwind));
        gain=std::lerp(gain,opposite,correction*ease((p.speed-8)/11));
        return keys*gain;
    }
    Controls apply(Controls input,DrivingKeys keys,const Pose& p) {
        input.steer=step(input.steer,keys.direction,p);
        // Blend linear and quadratic return rates. This gives small taps
        // enough travel while reaching exact centre on the last step.
        if(returnTicks_) {
            float linear=1.f/returnTicks_;
            input.centering=std::lerp(linear,1.f-square(1.f-linear),.5f);
            --returnTicks_;
        }
        if(keys.throttle) input.throttle=std::max(input.throttle,pedal(p));
        if(keys.brake) input.brake=1;
        return input;
    }
};
}
