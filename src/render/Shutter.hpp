#pragma once
#include "render/Frame.h"
#include "sim/Vehicle.hpp"

namespace autodromo {
// A point (y,z) on the outside face of a spinning wheel projects to
// centre + (ty*y + tz*z)/(1 + wy*y + wz*z). Keep the perspective
// denominator for near wheels in a passing shot. Axes are pixels/metre.
inline WheelArc projectWheel(const FrameData& frame,unsigned i,float radians) {
    if(std::abs(radians)<.024f) return {};
    auto mount=Vehicle::wheelOffset(i);
    V3 hub{mount.x+(i%2?1.f:-1.f)*(i<2?.143f:.155f),Vehicle::radius,-mount.y};
    const auto lens=frame.vp*frame.model[HubFrontLeft+i];
    V4 p=lens*vec4(hub,1);
    if(p.w<.53f) return {};
    V2 ndc=p.xy/p.w;
    V2 scale=frame.sizes.xy*V2{.5f,-.5f};
    V2 center=ndc*scale+.5f*frame.sizes.xy;
    auto tangent=[&](V4 b)->V2 {return (b.xy-ndc*b.w)*scale/p.w;};
    V2 y=tangent(lens.columns[1]),z=tangent(lens.columns[2]);
    float major=std::max(simd_length(y),simd_length(z));
    float minor=std::abs(y.x*z.y-y.y*z.x)/std::max(1.f,major);
    float diameter=2.f*major*Vehicle::radius;
    if(diameter<12.f || minor<.116f*major || minor<6.f ||
       center.x< -diameter || center.y< -diameter ||
       center.x>frame.sizes.x+diameter || center.y>frame.sizes.y+diameter) return {};
    float shutter=std::min(1.52f,std::abs(radians));
    float step=shutter/(2*WheelSamples+1);
    float gain=saturate((minor/major-.116f)*5.f);
    return {{center.x,center.y,y.x,y.y},
            {z.x,z.y,lens.columns[1].w/p.w,lens.columns[2].w/p.w},
            {std::cos(step),std::sin(step),shutter,gain}};
}
inline void projectWheels(WheelExposure& arcs,FrameData& f,const Pose& pose,unsigned driver) {
    if(f.shutterSeconds<=0) return;
    f.tireSet.w=2.f+4.f*driver;
    for(unsigned i=0;i<4;++i)
        arcs.items[4*driver+i]=projectWheel(f,i,f.shutterSeconds*pose.wheels[i].speed);
}
}
