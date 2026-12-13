#pragma once
#include "Frame.h"
#ifdef __METAL_VERSION__
#define AD_UNIFORM constant
#else
#include <cmath>
#define AD_UNIFORM const
namespace autodromo {
#endif

// Projection of max(0, dot(n,w)) onto degrees 0, 1 and 2. By the addition
// theorem the kernel is 1/4 + c/2 + 5/32 (3 c*c - 1), c=dot(n,w).
// Use n.z^2 = 1 - n.x^2 - n.y^2 for nine Cartesian coefficients.
enum : unsigned { ProbeSide=16, ProbeTerms=9 };
struct Irradiance {
    Float4 coefficient[ProbeTerms]; // RGB integrated over solid angle, w unused
};
inline Float4 probeRay(unsigned lane,unsigned face) {
    float u=(float(lane%ProbeSide)+.5f)*(2.f/float(ProbeSide))-1.f;
    float v=(float(lane/ProbeSide)+.5f)*(2.f/float(ProbeSide))-1.f;
#ifdef __METAL_VERSION__
    float r=metal::rsqrt(1+u*u+v*v);
#else
    float r=1/std::sqrt(1+u*u+v*v);
#endif
    float omega=(4.f/(ProbeSide*ProbeSide))*r*r*r;
    // One direction on each face of a cube, sampled at texel centres.
    switch(face) {
        case 0:return Float4{r,-v*r,-u*r,omega};
        case 1:return Float4{-r,-v*r,u*r,omega};
        case 2:return Float4{u*r,r,v*r,omega};
        case 3:return Float4{u*r,-r,-v*r,omega};
        case 4:return Float4{u*r,-v*r,r,omega};
        default:return Float4{-u*r,-v*r,-r,omega};
    }
}
inline float diffuseWeight(unsigned k,Float4 d) {
    constexpr float a=.46875f;
    switch(k) {
        case 0:return .09375f+a*d.z*d.z;
        case 1:return .5f*d.x;
        case 2:return .5f*d.y;
        case 3:return .5f*d.z;
        case 4:return 2*a*d.x*d.y;
        case 5:return 2*a*d.y*d.z;
        case 6:return 2*a*d.z*d.x;
        case 7:return a*(d.x*d.x-d.z*d.z);
        default:return a*(d.y*d.y-d.z*d.z);
    }
}
inline Float4 probeLight(AD_UNIFORM Irradiance& probe,Float4 n) {
    return probe.coefficient[0]
        + n.x*(probe.coefficient[1]+n.y*probe.coefficient[4]+n.x*probe.coefficient[7])
        + n.y*(probe.coefficient[2]+n.z*probe.coefficient[5]+n.y*probe.coefficient[8])
        + n.z*(probe.coefficient[3]+n.x*probe.coefficient[6]);
}
#ifndef __METAL_VERSION__
static_assert(sizeof(Irradiance)==16*ProbeTerms);
}
#endif
#undef AD_UNIFORM
