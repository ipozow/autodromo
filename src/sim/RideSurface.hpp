#pragma once
#include "Track.hpp"
#include <optional>

namespace autodromo {
// Nearest centerline chords can exchange places abruptly on a bend.
// Bracket the sample by the actual transverse road sections. Rendering
// and suspension share this coordinate without moving the lap clock.
struct RoadStrip {
    int i,j;
    float a,b,t;
};
inline std::optional<RoadStrip> roadStrip(std::span<const Station> st,int i,V2 q) {
    const int n=int(st.size());
    auto along=[&](int k){return simd_dot(q-st[k].point,st[k].forward);};
    const int next=i+1==n?0:i+1;
    if(along(i)<0) i=(i==0?n-1:i-1);
    else if(along(next)>0) i=next;
    const int j=i+1==n?0:i+1;
    const float a=along(i),b=along(j),span=a-b;
    if(span<.01f) return std::nullopt;
    return RoadStrip{i,j,a,b,saturate(a/span)};
}

// Height and chassis reference plane on the surveyed road. The kerb
// profile is a separate input to each wheel. Keep world heights in
// double until their difference is small enough to resolve tire travel.
struct RideSurface {
    double height{};
    V2 gradient{};
};

inline RideSurface rideSurface(const Track& track,const Contact& patch,V2 q,bool needGradient=true) {
    if(!track.elevated()) return {};
    const auto st=track.stations();
    const int n=int(st.size());
    auto next=[n](int i){return i+1==n?0:i+1;};
    auto prev=[n](int i){return i==0?n-1:i-1;};

    const auto strip=roadStrip(st,patch.segment,q);
    if(!strip) return {patch.height(),patch.road.gradient()};
    const auto [i,j,a,b,u]=*strip;

    // At a constant offset, the bank changes the rise and the inside
    // of a bend has a shorter run. Both adjoining strips use this same
    // centered difference and therefore agree on the slope at a join.
    struct Section {double height;float grade,inverseRun;V2 gradient;};
    auto sample=[&](int k) {
        const auto& s=st[k];
        const auto& lo=st[prev(k)];
        const auto& hi=st[next(k)];
        const float y=simd_dot(q-s.point,rightOf(s.forward));
        const V2 delta=hi.point-lo.point+y*rightOf(hi.forward-lo.forward);
        const float run=simd_dot(delta,s.forward);
        const float inv=run>.01f?1/run:0;
        const float grade=inv?(hi.height-lo.height+y*(hi.bank-lo.bank))*inv:s.grade;
        return Section{double(s.height)+s.bank*y,grade,inv,s.forward*grade+rightOf(s.forward)*s.bank};
    };

    // Cubic Hermite interpolation. a and b are signed distances to
    // the two cuts, so the endpoint derivatives are in metres per metre.
    const auto start=sample(i),end=sample(j);
    const float v=1-u,blend=u*u*(3-2*u);
    const float h0=a*v*v,h1=b*u*u;
    const double z=start.height+(end.height-start.height)*blend+(start.grade*h0+end.grade*h1);
    if(!needGradient) return {z,{}};

    // Interpolate the reference plane separately so its own derivative
    // stays continuous when it is subtracted from all four hub heights.
    const V2 gradient=start.gradient+(end.gradient-start.gradient)*blend
        +(end.gradient-sample(prev(i)).gradient)*(start.inverseRun*h0)
        +(sample(next(j)).gradient-start.gradient)*(end.inverseRun*h1);
    return {z,gradient};
}

inline float rideInput(const Track& track,const Contact& patch,V2 here,V2 center,const RideSurface& frame) {
    const float rise=Track::elevation(patch.offset,patch.road.width);
    if(!track.elevated()) return rise;
    const auto road=rideSurface(track,patch,here,false);
    return rise+float(road.height-frame.height)-simd_dot(frame.gradient,here-center);
}
}
