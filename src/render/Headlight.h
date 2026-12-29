#pragma once
#include "Frame.h"

#ifdef __METAL_VERSION__
#define AD_BEAM constant
#else
#include <bit>
#include <algorithm>
#define AD_BEAM const
namespace autodromo {
#endif

// p is measured in the emitter's tangent frame. A different interval for
// the left and right optical centres leaves a penumbra between the beams.
// A finite aperture softens each edge with distance from the blocker.
inline float beamVisibility(AD_BEAM BeamScreen& screen,unsigned receiver,float x,float z,float height) {
    unsigned bits=screen.mask&~(1u<<receiver);
    if(!bits || z<.01f) return 1.f;
    float left=1.f,right=1.f;
    while(bits) {
#ifdef __METAL_VERSION__
        unsigned i=metal::ctz(bits);
#else
        unsigned i=std::countr_zero(bits);
#endif
        bits&=bits-1;
        Float4 gate=screen.stop[i].gate;
        if(z<=gate.x) continue;
        Float4 b=screen.stop[i].slopes*z;
        float depth=z-gate.x;
        float blur=.051f+depth*gate.y;
        float lo=height-gate.z*z,hi=gate.w*z-height;
#ifdef __METAL_VERSION__
        float h=metal::min(metal::min(lo,hi),depth);
        Float2 sides=metal::min(Float2{x+.67f,x-.67f}-b.xy,b.zw-Float2{x+.67f,x-.67f});
        Float2 pass=metal::saturate(.5f-metal::min(sides,h)*(.5f/blur));
#else
        float h=std::min({lo,hi,depth});
        Float2 sides=simd_min(Float2{x+.67f,x-.67f}-b.xy,b.zw-Float2{x+.67f,x-.67f});
        Float2 pass=simd_clamp(.5f-simd_min(sides,Float2{h,h})*(.5f/blur),Float2{},Float2{1,1});
#endif
        left*=pass.x;
        right*=pass.y;
    }
    return .13f+.435f*(left+right);
}

#ifndef __METAL_VERSION__
}
#endif
#undef AD_BEAM
