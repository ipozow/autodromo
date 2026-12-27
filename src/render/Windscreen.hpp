#pragma once
#include "core/Math.hpp"
#include "sim/Cars.hpp"

namespace autodromo::windscreen {
// Glass, wiper geometry and animation use the same coordinates in metres.
// X runs from -1 to 1 across the varying width, z from nose to tail.
inline float crown(float z) {
    float front=saturate((z+1.09f)/1.13f),rear=saturate((1.54f-z)/1.13f);
    return 1.286f-.59f*std::pow(1-front,1.46f)-.462f*std::pow(1-rear,1.35f)-.028f*square(z-.21f);
}
inline float halfWidth(float z) {
    return .732f-.125f*saturate((crown(z)-.78f)*2);
}
inline float stretch(Car car) {return car==Car::cala?1.205f:1.f;}
inline V3 surface(float x,float z,Car car) {
    float y=crown(z)-.044f*x*x;
    return {x*halfWidth(z),y>.76f?.76f+(y-.76f)*stretch(car):y,z};
}
inline V3 pivot(float side,Car car) {
    return surface(side*.082f,-1.013f,car)+V3{0,.028f,0};
}
inline V3 axis(float side,Car car) {
    // Axles fitted to the curved glass. The clearance along a rigid
    // blade varies by under 5 mm over the full travel on either canopy.
    return car==Car::cala?unit(V3{.020f*side,1,-.910f}):unit(V3{.010f*side,1,-.755f});
}
inline V3 blade(float side,float t,Car car) {
    auto p=surface(side*(.119f+.765f*t),-.947f+.041f*t+.047f*t*t,car);
    return p+V3{0,.011f,0};
}
inline constexpr float sweepAngle=1.f;
inline M4 pose(float side,Car car,float sweep01) {
    V3 p=pivot(side,car);
    return translation(p)*rotation(-side*sweepAngle*saturate(sweep01),axis(side,car))*translation(-p);
}
}
