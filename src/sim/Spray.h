#pragma once
// The particles and the receiving windscreen use the same mean plume.
// The visible particles have additional turbulence around this envelope.
#ifndef __METAL_VERSION__
#include "TireTrail.hpp"
namespace autodromo {
#endif
namespace spray {
inline float radius(float strength,float age) {return .18f+.38f*strength+1.74f*age;}
inline float travel(float age) {return age<2.9f/7.71f?age*7.71f:2.9f;}
inline float suspended(float age) {
    float u=saturate((age-.13f)/.81f);
    return 1.f-u*u*(3.f-2.f*u);
}
// Sample the integral of incident flux at four distances back in time.
// Each row is cumulative on one half of the windscreen, in seconds.
enum : int { recent=3, shortRun=10, medium=24, full=56, rate=40 };
#ifdef __METAL_VERSION__
using Row=metal::float4;
#else
using Row=V4;
#endif
inline float collected(Row history,float seconds) {
    float age=seconds*float(rate);
    return history.x*saturate(age/float(recent))
        +(history.y-history.x)*saturate((age-float(recent))/(shortRun-recent))
        +(history.z-history.y)*saturate((age-float(shortRun))/(medium-shortRun))
        +(history.w-history.z)*saturate((age-float(medium))/(full-medium));
}
}
#ifndef __METAL_VERSION__
struct SpraySample {
    V2 rate{};
    V4 left{},right{};
    static SpraySample mix(const SpraySample& a,const SpraySample& b,float t) {
        return {a.rate+(b.rate-a.rate)*t,a.left+(b.left-a.left)*t,a.right+(b.right-a.right)*t};
    }
};
class SprayMeter {
    static_assert(spray::rate==TireTrail::hz && FixedClock::hz%TireTrail::hz==0);
    static constexpr int stride=FixedClock::hz/TireTrail::hz;
    std::array<V2,spray::full> history_{};
    unsigned head_{};
    SpraySample previous_{},current_{};
public:
    // Count only the water the car actually drives through. A car now on
    // another line can leave mist here. A stationary neighbour emits none.
    static V2 measure(const Pose& car,Car model,std::span<const TireTrail> sources) {
        if(car.speed<=0) return {};
        V2 forward=direction(car.heading);
        V3 side=xz(rightOf(forward),car.roadRoll+car.roll);
        float lift=model==Car::cala?.047f:0.f;
        V3 center=xz(car.position+forward*.607f,car.height+car.heave+1.023f+lift+.607f*(car.roadPitch+car.pitch));
        V2 sum{};
        for(auto& source:sources) source.rearSpray(38,[&](V3 a,V3 b,float strength,float age) {
            // Select the local part of a trail before computing its density.
            if(simd_distance_squared(b,center)>square(15.f)) return;
            V3 path=b-a;
            float step=simd_length(path);
            if(step<.008f || step>3.5f) return;
            float radius=spray::radius(strength,age);
            V3 delta=a+path*(.5f+spray::travel(age))-center;
            delta+=V3{.53f,1.06f,.17f}*age+V3{0,.5f*radius,0};
            // The horizontal extent includes the width swept by a tyre
            // during one sample. Weight by path length, not point count.
            float h=square(radius*1.26f)+.22f*square(step);
            if(std::abs(delta.y)>radius+.38f*std::abs(side.y)) return;
            V2 x=V2{delta.x,delta.x}+V2{.38f,-.38f}*side.x;
            V2 y=V2{delta.y,delta.y}+V2{.38f,-.38f}*side.y;
            V2 z=V2{delta.z,delta.z}+V2{.38f,-.38f}*side.z;
            V2 q=simd_max(V2{},1.f-y*y/square(radius)-(x*x+z*z)/h);
            sum+=q*q*(step*strength*spray::suspended(age)/h);
        });
        V2 pressure=sum*(1.42f*saturate(car.speed/36.f));
        return pressure/(1.f+pressure);
    }
    // Record once per trail sample. Recompute the finite sums so the last
    // drop always drains to exactly zero, even during a long event.
    void push(V2 flux) {
        previous_=current_;
        history_[head_]=flux;
        V2 total{};
        constexpr int times[]{spray::recent,spray::shortRun,spray::medium,spray::full};
        int n=0;
        for(unsigned k=0;k<4;++k) {
            while(n<times[k]) {
                total+=history_[(head_+spray::full-n)%spray::full];
                ++n;
            }
            current_.left[k]=total.x/float(spray::rate);
            current_.right[k]=total.y/float(spray::rate);
        }
        current_.rate=V2{current_.left.x,current_.right.x}*(float(spray::rate)/float(spray::recent));
        head_=(head_+1)%spray::full;
    }
    SpraySample sample(int ticks) const {
        return SpraySample::mix(previous_,current_,float(1+ticks%stride)/stride);
    }
};
}
#endif
