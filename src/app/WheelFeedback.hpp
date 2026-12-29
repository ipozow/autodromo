#pragma once
#include "sim/Vehicle.hpp"

namespace autodromo {
// Return a signed fraction of the wheel's nominal torque. Long frames,
// unplugging and pausing must never leave a sustained motor command.
class SteeringFeel {
    float filtered_{};
public:
    void stop() {filtered_=0;}
    float sample(const Pose& car,float gain,float seconds) {
        if(!(seconds>0 && seconds<.1f && gain>0 && std::isfinite(gain)) ||
           car.damage.wrecked() || car.tumble.active) {stop();return 0;}
        float speed=saturate(car.groundSpeed()/7.f);
        float rack=0;
        for(unsigned i=0;i<2;++i) {
            const auto& w=car.wheels[i];
            // Pneumatic trail falls as contact patches start to slide.
            rack-=w.lateralForce*(1.f-.75f*w.slip)/9600.f;
            if(w.surface==Surface::kerb)
                rack+=(i?1:-1)*.16f*std::clamp((w.load-3400)/2600.f,-1.f,1.f);
        }
        float target=speed*(rack-.23f*car.steer)-.19f*car.impactPan*car.impact;
        if(!std::isfinite(target)) {stop();return 0;}
        float limit=std::min(.30f,gain);
        float delta=std::clamp(target,-1.f,1.f)*limit-filtered_;
        // Ramp torque in either direction, but honour a lower user limit
        // immediately, even in a high-load turn at high refresh rates.
        filtered_=std::clamp(filtered_+std::clamp(delta,-seconds*1.8f,seconds*1.8f),-limit,limit);
        return filtered_;
    }
};
}
