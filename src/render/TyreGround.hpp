#pragma once
#include "sim/RideSurface.hpp"

namespace autodromo {
// Leave the stand on its level floor. A segment hint keeps a trackside
// query local, including in mirrors where each rival is posed again.
struct WheelGround {
    const Track* track{};
    int segment{-1};
};

// Both normals are in world space. Distances are in metres.
struct KerbContact {
    V3 up;
    float compression;
};

// Project onto the two road cross sections. At an outer bend two
// neighbouring centreline chords can be almost equidistant.
inline Contact surfaceContact(const Track& track,int segment,V2 foot) {
    auto patch=track.project(foot,segment);
    if(!track.elevated()) return patch;
    const auto strip=roadStrip(track.stations(),patch.segment,foot);
    if(!strip) return patch;
    patch.segment=strip->i;
    patch.road=track.at((float(strip->i)+strip->t)*track.spacing());
    patch.offset=simd_dot(foot-patch.road.point,rightOf(patch.road.forward));
    return patch;
}

// Sample the rendered height of the elevated asphalt from Course.cpp.
// Keep the smooth station normal so the tread does not tilt abruptly at
// a triangle boundary. Ignore the decorative paint above the surface.
inline float asphaltHeight(const Track& track,const Contact& patch,V2 foot) {
    auto stations=track.stations();
    const int n=int(stations.size());
    const int i=patch.segment;
    const auto& a=stations[i];
    const auto& b=stations[(i+1)%n];
    // Match the lateral splits and diagonal of each road strip.
    const float x=patch.offset/patch.road.width;
    constexpr float split=Track::asphaltSplit;
    const float left=x< -split?-1.f:x<0?-split:x<split?0.f:split;
    const float right=x< -split?-split:x<0?0.f:x<split?split:1.f;
    const V3 p=a.world(left*a.width);
    const V3 diagonal=b.world(right*b.width)-p;
    const V3 delta=xz(foot-horizontal(p));
    const bool first=simd_cross(delta,diagonal).y>=0;
    const V3 edge=(first?a.world(right*a.width):b.world(left*b.width))-p;
    const V3 normal=simd_cross(edge,diagonal);
    return std::abs(normal.y)>.0001f?p.y-simd_dot(normal,delta)/normal.y:patch.height();
}

// hubHeight = mesh radius + suspension lift. freeRadius includes static
// preload and pressure loss. Preserve genuine clearance when a wheel lifts.
inline KerbContact kerbContact(const Track& track,int segment,V3 hub,V3 up,
                               float hubHeight,float freeRadius,float compression) {
    const V3 foot=hub-up*hubHeight;
    const V2 here=horizontal(foot);
    const auto patch=surfaceContact(track,segment,here);
    const auto& road=patch.road;
    const float x=std::abs(patch.offset);
    const float edge=std::min(x-road.width,road.width+Track::kerbWidth-x);
    KerbContact base{up,compression};
    if(track.elevated() && x<road.width-.15f) {
        base.up=road.normal();
        const float level=asphaltHeight(track,patch,here)-foot.y;
        const float gap=hubHeight*simd_dot(base.up,up)-level*base.up.y;
        base.compression=std::max(0.f,freeRadius-gap);
    }
    // Give the paved shoulder its full width before easing out.
    constexpr float outer=2*(Track::shoulder-Track::halfWidth-Track::kerbWidth);
    const float margin=track.elevated() && x>road.width+Track::kerbWidth?outer:.30f;
    if(edge<=-margin) return base;

    // A 280 mm footprint spans both slopes at the crest. Fit the chord
    // under the shoulders, then raise it just enough to clear the peak.
    constexpr float span=.14f;
    const float a=Track::elevation(x-span,road.width);
    const float b=Track::elevation(x+span,road.width);
    const float slope=(b-a)/(2*span);
    const float peak=road.width+(Track::kerbPeak-Track::halfWidth)-x;
    float rise=.5f*(a+b);
    if(std::abs(peak)<span) rise=std::max(rise,Track::kerbHeight-peak*slope);

    // The nearest centerline segment can end before the projected foot.
    // Carry the grade to the actual contact to avoid a step on steep bends.
    const V2 grade=road.gradient();
    const V2 outward=rightOf(road.forward)*std::copysign(1.f,patch.offset);
    const V3 normal=unit(xz(-(grade+outward*slope),1));
    const float height=patch.height()-foot.y+simd_dot(grade,here-road.at(patch.offset))+rise;
    const float distance=hubHeight*simd_dot(normal,up)-height*normal.y;
    const float loaded=std::max(0.f,freeRadius-distance);

    // Fade at the edges of the footprint, including paved runoff.
    const float xFade=saturate((edge+margin)/(.5f*margin));
    const float f=xFade*xFade*(3-2*xFade);
    return {unit(base.up+(normal-base.up)*f),std::lerp(base.compression,loaded,f)};
}
}
