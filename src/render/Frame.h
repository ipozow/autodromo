#pragma once
#include "Materials.h"
#ifdef __METAL_VERSION__
using Float4x4 = metal::float4x4;
using Float4 = metal::float4;
using Float2 = metal::float2;
#else
#include <simd/simd.h>
namespace autodromo {
using Float4x4 = simd_float4x4;
using Float4 = simd_float4;
using Float2 = simd_float2;
#endif

// Orthographic solar frustum in metres. The PCF receiver plane uses the same units.
enum SolarMap : unsigned { SunRadius=54, SunDepth=317, SunPixels=2048 };

enum : unsigned { RivalCapacity=5 };
struct Spectator {
    Float4 seat; // hip position and stature
    Float4 facing; // direction in XZ, phase and signed gesture amplitude
    unsigned palette[4];
};
struct FrameData {
    Float4x4 vp, inverseVP, lightVP, staticLightVP, model[PartCount], shutterOpen[PartCount];
    Float4 eyeTime, sun, direct, sky, vehicle, forward, probe;
    // Keep the CPU/MSL ABI explicit. sky.w is sky rotation in turns, direct.w is lens scatter.
    float speedKmh, revFraction;
    int gear;
    float brake;
    unsigned samples, inCabin;
    float heave, shutterSeconds;
    Float4 timing; // milliseconds, lap number, valid timing, last lap milliseconds
    Float4 photometry; // exposure and RGB white balance
    Float4 comparison; // signed delta ms, reference ms, current sector, trial phase
    Float4 sizes; // internal xy, drawable zw
    Float4 race; // seconds since lights out, position, laps, active
    Float4 livery; // linear base paint, competition number (zero on the player)
    Float4 traffic[RivalCapacity]; // world XZ, heading vector XZ for contact shadows
    Float4 planes[6];
};
// The ghost does not read shadow transforms, timing or the shutter history.
// playerSpace maps the player's real body to an ellipsoid of unit radius.
struct GhostData {
    Float4x4 vp, playerSpace, model[PartCount];
    Float4 eyeExposure, sunBrake, localEyeOpacity;
};
// Atlas UVs are positive. The mirror, inset and solids use [-6,-1].
// A disc carries local unit coordinates. A stroke stores its half-width
// in -uv.x and the signed transverse distance in uv.y (display pixels).
enum OverlayUV : int { OverlayDisc=-10, OverlayStroke=-16 };
struct OverlayVertex {
    Float2 position, uv;
    Float4 color;
};

#ifndef __METAL_VERSION__
static_assert(sizeof(FrameData) == 16*(4*(4+2*PartCount)+15+RivalCapacity+6));
static_assert(sizeof(GhostData)==16*(4*(2+PartCount)+3));
static_assert(sizeof(OverlayVertex)==32);
}
#endif
