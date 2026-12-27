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

// The overcast dome replaces the sun at full cloud cover. Use the same
// cutoff for direct energy, depth passes and every shadow receiver.
inline bool directSun(float cloudCover) { return cloudCover<1.f; }

// Orthographic solar frustum in metres. The PCF receiver plane uses the same units.
enum SolarMap : unsigned {
    SunRadius=54, SunDepth=317, SunPixels=2048,
    CarSunRadiusCM=270, CarSunDepth=22, CarSunPixels=1024
};
// Opaque ground under Spa and Mount Panorama. The test radius must
// remain inside the continuous, full-resolution terrain around the eye.
enum TerrainGrid : int {
    CellMeters=5, CellsAcross=432, CellsAlong=624, TileMeters=240,
    FullDetailRadius=630, OcclusionRadius=360
};

enum : unsigned { RivalCapacity=5, GuideSamples=32, FragmentLifetimeMs=1650 };
enum WheelWarning : unsigned { LowPressure=1, HotTread=2, BrakeFade=4 };
struct Spectator {
    Float4 seat; // hip position and stature
    Float4 facing; // direction in XZ, phase and signed gesture amplitude
    unsigned palette[4];
};
// Axes are in each spinning wheel's model space. The vertical
// deflection of the tire spring is load/stiffness, in metres like the mesh.
struct TyrePatch {
    Float4 up[4]; // road normal (xyz) and current spring deflection (w)
    Float4 preload; // static spring deflection at the modeled radius
};
struct FrameData {
    Float4x4 vp, inverseVP, lightVP, staticLightVP, carLightVP, model[PartCount], shutterOpen[PartCount];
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
    Float4 lamps[RivalCapacity+1]; // height, grade, front and rear output, player first
    Float4 planes[6];
    Float4 conditions; // water film, blade sweep, wiper cycle phase, car ID
    Float4 roadPlane; // banked normal below this car, w enables wet vehicle reflections on the main view
    Float4 panels; // crush fraction at nose, tail, left and right
    Float4 tyres; // pressure loss in FL, FR, RL, RR order
    TyrePatch patch;
    Float4 rotors; // brake disc temperature (C), same order as tyres
    unsigned warning[4]; // WheelWarning mask per corner, evaluated by the vehicle's heat model
    Float4 power; // mechanical loss, battery charge, signed power fraction, EV
    Float4 readout; // engine rpm or signed kW, upshift fraction, enabled and acting aid masks
    Float4 column; // local wheel centre and steering column rise per metre of run
    Float4 route; // first sample, length (0 disables), step and car distance from first
    Float2 guide[GuideSamples]; // offset in metres, advisory speed in km/h
    Float4 strike; // world-space contact on road, age in seconds
    Float4 impulse; // outward XZ, current and peak normal impulse per kg (m/s)
    Float4 slide; // incident tangent velocity XZ, contact-plane gradient XZ
    Float4 pickup; // loose material on FL, FR, RL, RR treads
    Float4 valley; // local terrain origin (XZ), inverse spacing, available radius (0 disables)
    Float4 carSunFilter; // light-space half extents, normal offset (m), depth bias
    Float4 spray[2]; // cumulative water from rival tyres, by side and time before this frame
};
// The ghost does not read shadow transforms, timing or the shutter history.
// playerSpace maps the player's real body to an ellipsoid of unit radius.
struct GhostData {
    Float4x4 vp, playerSpace, model[PartCount];
    Float4 eyeExposure, sunBrake, localEyeOpacity, panels, tyres;
    TyrePatch patch;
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
static_assert(sizeof(TyrePatch)==5*16);
static_assert(sizeof(FrameData) == sizeof(TyrePatch)+16*(4*(5+2*PartCount)+34+2*RivalCapacity+6+GuideSamples/2));
static_assert(sizeof(GhostData)==sizeof(TyrePatch)+16*(4*(2+PartCount)+5));
static_assert(sizeof(OverlayVertex)==32);
}
#endif
