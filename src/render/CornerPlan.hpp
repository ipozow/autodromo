#pragma once
#include "sim/TimeTrial.hpp"

namespace autodromo {
// A plan in metres, rotated to run from left to right and uniformly scaled.
// Include both first-passage lines in the fit, even outside the white lines.
struct CornerPlan {
    static constexpr unsigned count=TurnTrace::count;
    static constexpr float width=254,height=87;
    struct Point {V2 left,right,own,reference;};
    std::array<Point,count> samples{};
    float unitsPerMetre{};

    CornerPlan(const Track& track,const TurnTrace& trace,bool compare) {
        auto start=track.at(trace.start);
        auto chord=track.at(trace.start+trace.length).point-start.point;
        V2 axis=simd_length_squared(chord)>1e-6f?simd_normalize(chord):start.forward;
        V2 normal=rightOf(axis),low{},high{};
        auto project=[&](V2 p) {
            p-=start.point;
            V2 local{simd_dot(p,axis),simd_dot(p,normal)};
            low=simd_min(low,local);
            high=simd_max(high,local);
            return local;
        };
        for(unsigned i=0;i<count;++i) {
            auto road=track.at(trace.start+trace.length*(float(i)/(count-1)));
            auto at=[&](float x){return project(road.point+rightOf(road.forward)*x);};
            samples[i]={at(-road.width),at(road.width),at(trace.lap[i].lateral),
                        at(compare?trace.reference[i].lateral:0.f)};
        }
        V2 size=simd_max(high-low,V2{.01f,.01f});
        unitsPerMetre=std::min(width/size.x,height/size.y);
        auto fit=[&](V2 p){return (p-(low+high)*.5f)*unitsPerMetre+V2{width,height}*.5f;};
        for(auto& p:samples) p={fit(p.left),fit(p.right),fit(p.own),fit(p.reference)};
    }
    V2 at(float fraction,V2 Point::*field) const {
        float t=saturate(fraction)*(count-1);
        auto i=std::min(count-2,unsigned(t));
        auto a=samples[i].*field;
        return a+(samples[i+1].*field-a)*(t-i);
    }
};
}
