#pragma once
#include "Collision.hpp"

namespace autodromo::collision {
// Resolve the overlap at the two bumper beams. On a bank the lateral
// and height axes live in the plane of contact, not in the map plane.
// With one car inverted the chassis overlap itself determines the lever.
inline V3 point(const Hull& a,const Hull& b,Contact3D hit,bool supported) {
    auto n=hit.normal;
    V3 transverse=simd_cross(V3{0,1,0},n);
    if(simd_length_squared(transverse)<.001f) transverse=simd_cross(V3{0,0,1},n);
    transverse=simd_normalize(transverse);
    auto up=simd_cross(n,transverse);
    V3 middle=.5f*(a.center+b.center+n*(a.extent(n)-b.extent(n)));
    auto band=[&](V3 axis,bool beam) {
        float x=simd_dot(a.center-middle,axis),y=simd_dot(b.center-middle,axis);
        float lo=std::max(x-a.extent(axis),y-b.extent(axis));
        float hi=std::min(x+a.extent(axis),y+b.extent(axis));
        if(!beam || hi<=lo) return .5f*(lo+hi);
        // At equal ride heights the beams meet slightly below the CG.
        // A vertical mismatch can put a corner above the opposite beam.
        float rail=.5f*simd_dot(a.origin+b.origin-2*middle-.083f*(a.axis[1]+b.axis[1]),axis);
        return std::clamp(rail,lo,hi);
    };
    return middle+transverse*band(transverse,false)+up*band(up,supported);
}

// Jacobian of a material point with respect to longitudinal, lateral,
// heave, yaw, pitch and roll velocities. A free chassis has a full world
// velocity and inertia tensor instead. Rate changes enter the suspension
// once as impulses and continue through the existing spring/damper solver.
struct ContactBody {
    const Hull& body;
    V3 arm;
    V3 forward{},side{},up{},pitch{},roll{};
    float inverseMass,inverseYaw;
    Suspension::Inertia moments;
    bool free;
    V3 velocity,spin;
    static constexpr V3 yaw{0,-1,0};

    ContactBody(const Hull& hull,V3 contact,const Pose& p,const Suspension& ride,float mass,float inertia)
      :body(hull),arm(contact-hull.origin),inverseMass(1.f/mass),inverseYaw(1.f/inertia),
       moments(ride.inertia()),free(p.tumble.active) {
        auto frame=roadFrame(p);
        forward=simd_act(frame,V3{0,0,-1});
        side=simd_act(frame,V3{1,0,0});
        up=simd_act(frame,V3{0,1,0});
        pitch=body.axis[0];
        roll=-forward;
        if(free) {
            V2 f=direction(p.heading);
            velocity=xz(f*p.speed+rightOf(f)*p.lateral,p.tumble.vertical);
            spin=p.tumble.omega;
        } else {
            velocity=forward*p.speed+side*p.lateral+up*ride.heaveRate;
            spin=yaw*p.yawRate+pitch*ride.pitchRate+roll*ride.rollRate;
        }
    }

    V3 atPoint() const {return velocity+simd_cross(spin,arm);}
    V3 translation(V3 j) const {
        return free?j*inverseMass:j*inverseMass+up*(simd_dot(up,j)*(1.f/moments.body-inverseMass));
    }
    V3 rotation(V3 j) const {
        auto torque=simd_cross(arm,j);
        if(free) return body.inverse(torque)*inverseMass;
        return yaw*(simd_dot(yaw,torque)*inverseYaw)+pitch*(simd_dot(pitch,torque)/moments.pitch)+
               roll*(simd_dot(roll,torque)/moments.roll);
    }
    V3 response(V3 j) const {return translation(j)+simd_cross(rotation(j),arm);}
    void apply(V3 j,Pose& p,Suspension& ride,float maxYaw=5.f) const {
        if(free) {
            V2 f=direction(p.heading);
            V3 v=velocity+translation(j);
            p.speed=simd_dot(horizontal(v),f);
            p.lateral=simd_dot(horizontal(v),rightOf(f));
            p.tumble.vertical=v.y;
            p.tumble.omega=spin+rotation(j);
            p.yawRate=-p.tumble.omega.y;
        } else {
            p.speed+=simd_dot(j,forward)*inverseMass;
            p.lateral+=simd_dot(j,side)*inverseMass;
            V3 torque=simd_cross(arm,j);
            p.yawRate=std::clamp(p.yawRate+simd_dot(yaw,torque)*inverseYaw,-maxYaw,maxYaw);
            // A finite travel stop absorbs extreme hits. Never turn a
            // geometric penetration correction into a spring launch.
            ride.heaveRate=std::clamp(ride.heaveRate+simd_dot(j,up)/moments.body,-3.5f,3.5f);
            ride.pitchRate=std::clamp(ride.pitchRate+simd_dot(pitch,torque)/moments.pitch,-3.8f,3.8f);
            ride.rollRate=std::clamp(ride.rollRate+simd_dot(roll,torque)/moments.roll,-5.f,5.f);
        }
    }
};
struct Strike {
    V3 impulse{};
    float closing{},normal{};
};
inline Strike solvePatch(V3 v,V3 n,float restitution,float mu,const auto& response) {
    float closing=simd_dot(v,n);
    if(closing<=0) return {};
    auto normal=response(n);
    float j=(1+restitution)*closing/simd_dot(normal,n);
    V3 after=v-normal*j;
    V3 slip=after-n*simd_dot(after,n);
    float speed=simd_length(slip);
    V3 impulse=j*n;
    if(speed>1.e-5f) {
        auto tangent=slip/speed;
        auto change=response(tangent);
        float friction=std::min(mu*j,speed/simd_dot(change,tangent));
        // Tangential leverage at a corner can pull the faces together
        // again. Preserve at least a non-closing normal velocity.
        float coupling=simd_dot(change,n);
        if(coupling<0) friction=std::min(friction,restitution*closing/-coupling);
        impulse+=friction*tangent;
    }
    return {impulse,closing,j};
}
inline Strike solve(const ContactBody& a,const ContactBody& b,V3 n) {
    return solvePatch(a.atPoint()-b.atPoint(),n,a.free || b.free?.06f:.08f,.28f,
                      [&](V3 d){return a.response(d)+b.response(d);});
}
inline Strike wall(const ContactBody& a,V3 n) {
    return solvePatch(a.atPoint(),n,.10f,.32f,[&](V3 d){return a.response(d);});
}
}
