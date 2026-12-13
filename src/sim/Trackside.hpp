#pragma once
#include "Vehicle.hpp"

namespace autodromo {
// Fixed stereo microphone at the panning camera. Its axis stays aimed at
// the apex, so the sound crosses the stereo field even when the lens pans.
struct Trackside {
    static constexpr float soundSpeed=343.f;
    V3 eye{},right{};

    static Trackside at(const Station& apex) {
        float outside=apex.curvature>0?-1.f:1.f;
        V3 listener=apex.world(outside*(apex.boundary(outside)-.73f),5.74f);
        return {listener,xz(apex.forward*outside)};
    }
    static V3 source(const Pose& p) { return xz(p.position,p.height+.62f); }

    struct Arrival {
        Pose emitted{};
        double seconds{-1};
        float distance{},pan{},rate{1};
    };

    // Evaluate only during corner review. The recording is immutable, so
    // seeking does not need a live delay line or any pre-roll on Core Audio.
    template<class Sample>
    Arrival listen(double now,double period,Sample&& read) const {
        double at=now;
        for(int i=0;i<9;++i) {
            double next=now-simd_distance(source(read(at)),eye)/soundSpeed;
            if(next<0) {
                if(now<simd_distance(source(read(0)),eye)/soundSpeed) return {};
                next=0;
            }
            if(std::abs(next-at)<.000003) { at=next; break; }
            at=next;
        }
        const auto p=read(at);
        auto ray=source(p)-eye;
        float distance=simd_length(ray);
        auto axis=unit(ray);
        // Use the *recorded* velocity in three dimensions, including slides,
        // reverse and elevation. The track tangent need not be the car's path.
        double t0=std::max(0.,at-period),t1=std::min(now,at+period);
        V3 velocity=t1>t0?(source(read(t1))-source(read(t0)))/float(t1-t0):V3{};
        float radial=std::clamp(simd_dot(velocity,axis),-110.f,110.f);
        return {p,at,distance,std::clamp(simd_dot(axis,right),-1.f,1.f),
                soundSpeed/(soundSpeed+radial)};
    }
};
}
