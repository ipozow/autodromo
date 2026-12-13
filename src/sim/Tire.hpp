#pragma once
#include "core/Math.hpp"

namespace autodromo {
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
