#pragma once
#include "Frame.h"

#ifdef __METAL_VERSION__
#define LENS_CLAMP metal::clamp
#else
#include <algorithm>
namespace autodromo {
#define LENS_CLAMP std::clamp
#endif

// A signed circle of confusion in pixels. A near surface is positive.
// Reciprocal depth is affine in the resolved, reversed depth sample.
inline float defocus(float z,Float4 projection,Float4 lens) {
    float inverse=(z+projection.x)/projection.y;
    float delta=inverse-LENS_CLAMP(inverse,lens.x,lens.y);
    return LENS_CLAMP(delta*lens.z,-lens.w,lens.w);
}
#ifndef __METAL_VERSION__
// Use a 24 mm sensor height and a thin lens, with a focus tolerance
// around the subject. Focal length is from the final projection so the
// result follows aspect correction, zoom and adaptive rendering.
inline Float4 focusLens(float distance,float stop,float tolerance,float focalPixels,float height) {
    if(distance<.35f || stop<.5f || focalPixels<=0 || height<1) return {};
    float length=.024f*focalPixels/height;
    float radius=length/(2.f*stop);
    float projection=radius*focalPixels*distance/std::max(.2f,distance-length);
    float far=distance+tolerance,near=std::max(.29f,distance-tolerance);
    return {1.f/far,1.f/near,projection,8.2f*(height/1080.f)};
}
}
#endif
#undef LENS_CLAMP
