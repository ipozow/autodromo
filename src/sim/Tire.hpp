#pragma once
#include "core/Math.hpp"

namespace autodromo {
// The normal load defines an upper bound. Increased contact pressure gives
// diminishing returns, particularly on the loaded tyre of a cornering axle.
// These are dimensionless tuning curves for the three fictional road cars.
inline float loadFactor(float normal,float reference) {
    float excess=std::max(0.f,normal/reference-1.18f);
    return 1.f-.11f*excess/(1.f+excess);
}

// Initial slope per radian, normalised by the peak force. The driving
// controller uses the same slopes to estimate the required tyre angles.
constexpr float corneringStiffness(bool front) {return front?14.4f:16.3f;}

struct Cornering {
    float grip;        // peak to sliding friction multiplier
    float lateral;     // signed fraction of the remaining force budget
    float scrub;       // normalised scrub for feedback and contact history
};
inline Cornering cornering(float angle,float ratio,bool front,bool paved) {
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
    float lateral=-std::tanh(corneringStiffness(front)*angle)/std::sqrt(1.f+cross*cross);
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
}
