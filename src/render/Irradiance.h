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
enum : unsigned { ProbeExtent=256, ProbeLevels=6, ProbeSide=16, ProbeTerms=9 };
struct Irradiance {
    // RGB holds the nine diffuse coefficients. In the driver's view,
    // w stores three RGB triplets (windscreen, left door, right door).
    Float4 coefficient[ProbeTerms];
};
static_assert(ProbeTerms==3*3,"Nine spherical harmonic coefficients required");
// View-independent incoming directions expressed in chassis space.
// A positive cosine to the eighth weights the visible part of each
// opening. The convolution divides by its integrated solid angle.
inline Float4 openingWeights(float x,float y,float z) {
    Float4 w={.473f*y-.881f*z, .367f*y-.93f*x, .367f*y+.93f*x, 0};
#ifdef __METAL_VERSION__
    w=metal::saturate(w);
#else
    w=simd_clamp(w,Float4{},Float4{1,1,1,1});
#endif
    w*=w;
    w*=w;
    return w*w;
}
inline Float4 openingLight(AD_UNIFORM Irradiance& field,unsigned index) {
    return Float4{field.coefficient[3*index].w,field.coefficient[3*index+1].w,field.coefficient[3*index+2].w,0};
}
// Cube face coordinates in [-1,1], with v increasing down the image.
// Share the same inverse projection for the sky triangle and cubature.
inline Float4 probeDirection(unsigned face,float u,float v) {
    switch(face) {
        case 0:return Float4{1,-v,-u,0};
        case 1:return Float4{-1,-v,u,0};
        case 2:return Float4{u,1,v,0};
        case 3:return Float4{u,-1,-v,0};
        case 4:return Float4{u,-v,1,0};
        default:return Float4{-u,-v,-1,0};
    }
}
inline Float4 probeRay(unsigned lane,unsigned face) {
    float u=(float(lane%ProbeSide)+.5f)*(2.f/float(ProbeSide))-1.f;
    float v=(float(lane/ProbeSide)+.5f)*(2.f/float(ProbeSide))-1.f;
#ifdef __METAL_VERSION__
    float r=metal::rsqrt(1+u*u+v*v);
#else
    float r=1/std::sqrt(1+u*u+v*v);
#endif
    Float4 ray=probeDirection(face,u,v)*r;
    ray.w=(4.f/(ProbeSide*ProbeSide))*r*r*r;
    return ray;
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
    auto light=probe.coefficient[0]
        + n.x*(probe.coefficient[1]+n.y*probe.coefficient[4]+n.x*probe.coefficient[7])
        + n.y*(probe.coefficient[2]+n.z*probe.coefficient[5]+n.y*probe.coefficient[8])
        + n.z*(probe.coefficient[3]+n.x*probe.coefficient[6]);
    light.w=0;
    return light;
}
#ifndef __METAL_VERSION__
static_assert(sizeof(Irradiance)==16*ProbeTerms);
}
#endif
#undef AD_UNIFORM
