#pragma once
#include "Vehicle.hpp"

namespace autodromo::collision {
constexpr float cg=Suspension::cgHeight;
inline simd_quatf roadFrame(const Pose& p) {
    return simd_mul(simd_quaternion(-p.heading,V3{0,1,0}),
           simd_mul(simd_quaternion(p.roadRoll,V3{0,0,1}),simd_quaternion(p.roadPitch,V3{1,0,0})));
}
inline simd_quatf orientation(const Pose& p) {
    if(p.tumble.active) return p.tumble.orientation;
    return simd_mul(roadFrame(p),
           simd_mul(simd_quaternion(p.roll,V3{0,0,1}),simd_quaternion(p.pitch,V3{1,0,0})));
}
struct Hull {
    static constexpr V3 half{Vehicle::halfWidth,.676f,Vehicle::halfLength};
    V3 origin,center;
    std::array<V3,3> axis;
    explicit Hull(const Pose& p) {
        const auto q=orientation(p);
        V3 up{0,1,0};
        if(!p.tumble.active) up=simd_act(roadFrame(p),up);
        origin=xz(p.position,p.height)+up*(cg+p.heave);
        axis={simd_act(q,V3{1,0,0}),simd_act(q,V3{0,1,0}),simd_act(q,V3{0,0,1})};
        center=origin+axis[1]*(half.y-cg);
    }
    float extent(V3 n) const {
        return half.x*std::abs(simd_dot(axis[0],n))+half.y*std::abs(simd_dot(axis[1],n))
              +half.z*std::abs(simd_dot(axis[2],n));
    }
    V3 corner(unsigned i) const {
        return center+axis[0]*(i&1?half.x:-half.x)+axis[1]*(i&2?half.y:-half.y)+axis[2]*(i&4?half.z:-half.z);
    }
    // Apply inverse inertia scaled by mass, expressed in world axes.
    V3 inverse(V3 torque) const {
        constexpr float d=.206f;
        return axis[0]*(simd_dot(axis[0],torque)/(d*d+(square(half.y)+square(half.z))/3.f))
              +axis[1]*(simd_dot(axis[1],torque)/((square(half.x)+square(half.z))/3.f))
              +axis[2]*(simd_dot(axis[2],torque)/(d*d+(square(half.x)+square(half.y))/3.f));
    }
    float response(V3 arm,V3 unitNormal) const {
        auto cross=simd_cross(arm,unitNormal);
        return 1+simd_dot(cross,inverse(cross));
    }
};
struct Contact3D {
    V3 normal{};
    float depth{10.f};
    bool hit{};
};
// A face axis alone misses edge/edge separations on crests and banking.
inline Contact3D test(const Hull& a,const Hull& b,bool grounded=false) {
    Contact3D contact;
    auto delta=b.center-a.center;
    auto overlap=[&](V3 n) {
        float l=simd_length_squared(n);
        if(l<1.e-9f) return true;
        n/=std::sqrt(l);
        float distance=simd_dot(delta,n);
        float depth=a.extent(n)+b.extent(n)-std::abs(distance);
        if(depth<=0) return false;
        // All axes still have veto power. When both cars are carried by
        // the road, resolve a deep overlap sideways instead of teleporting
        // a chassis below its own suspension or over the other car.
        if(depth<contact.depth && (!grounded || std::abs(n.y)<.74f))
            contact={distance<0?-n:n,depth,true};
        return true;
    };
    for(unsigned i=0;i<3;++i) if(!overlap(a.axis[i]) || !overlap(b.axis[i])) return {};
    for(auto u:a.axis) for(auto v:b.axis) if(!overlap(simd_cross(u,v))) return {};
    return contact;
}
}
