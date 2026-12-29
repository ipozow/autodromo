#pragma once
#include "core/Math.hpp"
#include "Setup.hpp"

namespace autodromo {
// The normal load defines an upper bound. Increased contact pressure gives
// diminishing returns, particularly on the loaded tyre of a cornering axle.
// These are dimensionless tuning curves for the fictional road cars.
inline float loadFactor(float normal,float reference) {
    float excess=std::max(0.f,normal/reference-1.18f);
    return 1.f-.11f*excess/(1.f+excess);
}

// Effective metres of fresh rubber through a loaded patch. Sliding a
// locked wheel rubs the same spot. Wheelspin at low road speed presents
// new tread to a smaller area of ground. Allow some additional scrubbing.
inline float treadExposure(float vx,float vy,float treadSpeed,float relativeLoad,float dt) {
    float rubber=std::abs(treadSpeed);
    float ground=std::sqrt(square(vx)+square(vy));
    float scrub=std::sqrt(square(treadSpeed-vx)+square(vy));
    float sweep=.75f*std::min(rubber,ground)+.25f*rubber+.20f*std::min(rubber,scrub);
    return sweep*dt*std::sqrt(std::clamp(relativeLoad,0.f,1.6f));
}
// Wet grass carries soil more readily. Only the empty fraction of the
// tread can collect new material, even when crossing between loose surfaces.
inline float collectPickup(float pickup,float metres,bool grass,float wet) {
    float rate=grass?.115f+.17f*wet:.18f+.08f*wet;
    return pickup+(1.f-pickup)*(-std::expm1(-metres*rate));
}

// Initial slope per radian, normalised by the peak force. The driving
// controller uses the same slopes to estimate the required tyre angles.
constexpr float corneringStiffness(bool front,Compound compound=Compound::road) {
    if(compound==Compound::touring) return front?17.f:24.f;
    return front?14.4f:16.3f;
}

struct Cornering {
    float grip;        // peak to sliding friction multiplier
    float lateral;     // signed fraction of the remaining force budget
    float scrub;       // normalised scrub for feedback and contact history
};
inline Cornering cornering(float angle,float ratio,bool front,bool paved,Compound compound=Compound::road) {
    // The free-rolling lateral curve keeps its small-angle slope. Beyond
    // peak slip the patch slides and regains grip as the tyre straightens.
    float alpha=std::abs(angle);
    float spin=std::abs(ratio);
    float over=std::max(0.f,alpha-(front?.105f:.098f))*(paved?9.1f:5.f);
    float slide=square(over)/(1.f+square(over));
    float lock=std::max(0.f,spin-.15f)*4.8f;
    float loss=std::max(slide,square(lock)/(1.f+square(lock)));
    float grip=1.f-(paved?.29f:.14f)*loss;
    // Use the previous 240 Hz contact to project combined slip onto the
    // friction circle. A spinning driven wheel must give up cornering force.
    float cross=std::max(0.f,spin-.023f)*(front?6.2f:7.3f);
    float lateral=-std::tanh(corneringStiffness(front,compound)*angle)/std::sqrt(1.f+cross*cross);
    float scrub=alpha*3.2f+2.2f*std::max(0.f,alpha-.068f)+1.65f*slide;
    return {grip,lateral,saturate(scrub)};
}

struct RollingContact {
    float angularSpeed;   // rad/s
    float slipRatio;      // positive when the tread drives the chassis forward
    float force;          // N on the chassis, in wheel axes
};

// Solve the wheel's angular momentum and its longitudinal patch force together.
// Freezing Vx for one tick makes the implicit update a monotonic scalar problem.
// The chosen force law is a smooth parabola up to saturation, not tire fit data.
inline RollingContact rollWheel(float omega,float vx,float driveTorque,float brakeTorque,
                                float maxForce,float peakSlip,float radius,float inertia,float dt) {
    const float denominator=std::max(3.f,std::abs(vx));
    const float peak=peakSlip*denominator;
    const float q=inertia/(radius*radius*dt);
    const float brake=brakeTorque/radius;
    const float free=q*(omega*radius)+driveTorque/radius;
    // Static brake torque can hold the wheel without ever spinning it backwards.
    const float a=std::min(1.f,std::abs(vx)/peak);
    const float lockedForce=-std::copysign(maxForce*a*(2-a),vx);
    const float hold=free-lockedForce;
    if(std::abs(hold)<=brake) return {0,-vx/denominator,lockedForce};

    // For s = R*omega_new - Vx, solve q*s + F(s) = demand. Choose the
    // cancellation-free root near zero, and the sliding branch past peak.
    const float demand=free-std::copysign(brake,hold)-q*vx;
    const float magnitude=std::abs(demand);
    float delta,force;
    if(magnitude>=maxForce+q*peak) {
        force=std::copysign(maxForce,demand);
        delta=(demand-force)/q;
    } else {
        const float b=q*peak+2*maxForce;
        const float t=2*magnitude/(b+std::sqrt(std::max(0.f,b*b-4*maxForce*magnitude)));
        delta=std::copysign(t*peak,demand);
        force=std::copysign(maxForce*t*(2-t),demand);
    }
    return {(vx+delta)/radius,delta/denominator,force};
}

// Heat sources at one wheel. The two rear calipers can only be evaluated
// after the axle solver has found the common regenerative torque.
struct WheelHeat {
    float brakeNm,slidingW,rollingW;

    static float loss(float excess) {
        float t=saturate(excess);
        return t*t*(3-2*t);
    }
    static float grip(float tireC) {return 1.f-.18f*loss((tireC-128.f)/60.f);}
    static constexpr float fadeStart=620.f;
    static float fade(float brakeC) {return .39f*loss((brakeC-fadeStart)/160.f);}

    // Three lumped masses exchange energy in watts. Effective heat capacities
    // in J/K scale with the car's mass, with larger rotors at the front.
    void integrate(float& tread,float& carcass,float& rotor,float mass,bool front,
                   float omega,float regenNm,float speed,float wet,bool loaded,float dt,bool ventilated=false) const {
        const float air=22.f-5.f*wet,road=30.f-12.f*wet;
        const float padW=std::max(0.f,brakeNm-regenNm)*std::abs(omega);
        const float hubW=.74f*(rotor-carcass);
        const float rubberW=64.f*(tread-carcass);
        const float treadToAir=(tread-air)*(8.f+.53f*speed+wet*(11.f+.84f*speed));
        const float treadToRoad=loaded?(tread-road)*(10.f+.38f*speed)*(1+wet):0.f;
        const float tireToAir=(carcass-air)*(5.f+.24f*speed);
        // Larger air channels increase forced convection. The track
        // rotor's thicker ring also absorbs more heat per degree.
        float airSpeed=ventilated?1.65f:1.32f;
        const float rotorToAir=(rotor-air)*(11.f+airSpeed*speed+wet*(7.f+.62f*speed));
        const float radiated=6.7e-9f*(square(square(rotor+273.15f))-square(square(air+273.15f)));
        tread+=(.36f*slidingW-rubberW-treadToAir-treadToRoad)*dt/(mass*1.72f);
        carcass+=(.65f*rollingW+rubberW+hubW-tireToAir)*dt/(mass*8.8f);
        float capacity=mass*(front?3.27f:2.49f);
        if(ventilated) capacity*=1.20f;
        rotor+=(.90f*padW-hubW-rotorToAir-radiated)*dt/capacity;
        // Limit the model to its telemetry envelope. Material decomposition
        // and rotor failure beyond these extremes are outside the model.
        tread=std::min(tread,300.f);
        rotor=std::min(rotor,1500.f);
    }
};
}
