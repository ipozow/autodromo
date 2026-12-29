#include "ContactDynamics.hpp"
#include "RideSurface.hpp"

namespace autodromo {
namespace {
using collision::Hull;
constexpr float dt=float(FixedClock::period);
V3 velocity(const Pose& p) {
    auto f=direction(p.heading);
    return xz(f*p.speed+rightOf(f)*p.lateral,p.tumble.active?p.tumble.vertical:
                 p.speed*std::sin(p.roadPitch)+p.lateral*std::sin(p.roadRoll));
}
void storeMotion(Pose& p,V3 v) {
    auto f=direction(p.heading);
    p.speed=simd_dot(horizontal(v),f);
    p.lateral=simd_dot(horizontal(v),rightOf(f));
    if(p.tumble.active) {
        p.tumble.vertical=v.y;
        p.yawRate=-p.tumble.omega.y;
    }
}
}

// Semi-implicit integration of the separated chassis. The grounded tire
// solver is fully suspended. Solve the supporting corners together so
// resting on the roof neither generates energy nor snaps the car upright.
void Vehicle::integrateTumble() {
    auto& p=p_;
    auto& t=p.tumble;
    auto v=velocity(p);
    v*=std::exp(-dt*.00053f*simd_length(v));
    v.y-=9.80665f*dt;
    p.position+=horizontal(v)*dt;
    float altitude=p.height+p.heave+v.y*dt;
    t.omega*=std::exp(-.29f*dt);
    float speed=simd_length(t.omega);
    if(speed>1.e-6f) {
        auto dq=simd_quaternion(speed*dt,t.omega/speed);
        t.orientation=simd_normalize(simd_mul(dq,t.orientation));
    }
    p.heading=std::remainder(p.heading-t.omega.y*dt,tau);
    contact_=track_.project(p.position,contact_.segment);
    groundFrame();
    p.heave=altitude-p.height;
    const Hull body(p);
    t.inverted|=body.axis[1].y<-.6f;
    auto gradient=rideSurface(track_,contact_,p.position).gradient;
    auto up=unit(xz(-gradient,1));
    struct Patch { V3 arm,normal;float rebound; };
    std::array<Patch,16> patches;
    unsigned count=0;
    float push=0,wall=0;
    auto sign=std::copysign(1.f,contact_.offset);
    auto inward=xz(-sign*rightOf(contact_.road.forward));
    auto wallBase=xz(contact_.road.at(sign*contact_.road.boundary(sign)),p.height);
    auto add=[&](V3 point,V3 normal,float depth,float& penetration) {
        if(depth<-.002f) return;
        auto arm=point-body.origin;
        float closing=-simd_dot(v+simd_cross(t.omega,arm),normal);
        patches[count++]={arm,normal,closing>1.f?.135f*closing:0};
        if(closing>1.25f) p.impact=std::max(p.impact,saturate(closing/11.f));
        penetration=std::max(penetration,depth);
    };
    for(unsigned i=0;i<8;++i) {
        auto corner=body.corner(i);
        add(corner,up,simd_dot(xz(p.position,p.height)-corner,up),push);
        add(corner,inward,simd_dot(wallBase-corner,inward),wall);
    }
    for(unsigned iteration=0;iteration<5;++iteration) for(unsigned i=0;i<count;++i) {
        auto [arm,n,rebound]=patches[i];
        auto pointVelocity=[&]{return v+simd_cross(t.omega,arm);};
        auto impulse=[&](V3 j){v+=j;t.omega+=body.inverse(simd_cross(arm,j));};
        float closing=rebound-simd_dot(pointVelocity(),n);
        if(closing<=0) continue;
        float j=closing/body.response(arm,n);
        impulse(j*n);
        auto slip=pointVelocity()-n*simd_dot(pointVelocity(),n);
        float magnitude=simd_length(slip);
        if(magnitude>1.e-6f) {
            auto tangent=slip/magnitude;
            auto friction=std::min(.46f*j,magnitude/body.response(arm,tangent));
            impulse(-tangent*friction);
        }
    }
    p.heave+=push/up.y;
    if(wall>0) {
        p.position+=horizontal(inward)*wall;
        contact_=track_.project(p.position,contact_.segment);
        groundFrame();
    }
    if(count && simd_length_squared(v)+simd_length_squared(t.omega)<.000081f) {v={};t.omega={};}
    storeMotion(p,v);
    p.longitudinalG=std::clamp((p.speed-last_.speed)/(9.80665f*dt),-4.f,4.f);
    p.lateralG=std::clamp((p.lateral-last_.lateral)/(9.80665f*dt),-4.f,4.f);
    p.brake=p.throttle=p.rpm=p.powerKW=p.slip=p.litresPerHour=0;
    p.impact*=std::exp(-dt*12.f);
    p.absActive=false;
    if(p.strike.active()) p.strike.age=std::min(Impact::lifetime,p.strike.age+dt);
    for(auto& wheel:p.wheels) {
        wheel.load=wheel.lift=wheel.slip=wheel.compression=0;
        wheel.speed*=std::exp(-dt*.71f);
        wheel.angle=std::remainder(wheel.angle+wheel.speed*dt,tau);
    }
}

bool Vehicle::resolveContact(Vehicle& b,ContactPass pass) {
    using namespace collision;
    if(this==&b || simd_length_squared(b.p_.position-p_.position)>32.f) return false;
    const Hull aBody(p_),bBody(b.p_);
    const bool supported=!p_.tumble.active && !b.p_.tumble.active;
    auto hit=collision::test(aBody,bBody,supported);
    if(!hit.hit) return false;
    const auto n=hit.normal;
    auto contact=point(aBody,bBody,hit,supported);
    ContactBody aContact(aBody,contact,p_,ride_,runningMass(),yawInertia());
    ContactBody bContact(bBody,contact,b.p_,b.ride_,b.runningMass(),b.yawInertia());
    if(pass==ContactPass::impact) {
        auto impact=solve(aContact,bContact,n);
        if(impact.closing>0) {
            auto apply=[&](Vehicle& car,const ContactBody& patch,float sign) {
                patch.apply(-sign*impact.impulse,car.p_,car.ride_);
                auto side=horizontal(n)*sign;
                if(simd_length_squared(side)<.0001f) side=horizontal(patch.arm);
                if(simd_length_squared(side)<.0001f) side=rightOf(direction(car.p_.heading));
                side=simd_normalize(side);
                car.strike(impact.normal*patch.inverseMass,side,horizontal(patch.arm));
                float shock=saturate(impact.closing/11.f);
                if(impact.closing>.5f && shock>car.p_.impact) {
                    car.p_.impact=shock;
                    car.p_.impactPan=simd_dot(side,rightOf(direction(car.p_.heading)));
                }
            };
            apply(*this,aContact,1);
            apply(b,bContact,-1);
        }
    }
    // Correct overlap along each car's feasible translational axes. The
    // sprung coordinates already received their velocity change above.
    // Do not displace a grounded car below the surface on a roof impact.
    auto directionOf=[&](const ContactBody& patch) {
        return (patch.free?n:n-patch.up*simd_dot(n,patch.up))*patch.inverseMass;
    };
    V3 da=directionOf(aContact),db=directionOf(bContact);
    float depth=(hit.depth+.0015f)/std::max(1.e-6f,simd_dot(da+db,n));
    auto move=[&](Vehicle& car,V3 delta) {
        auto& p=car.p_;
        float height=p.height+p.heave;
        p.position+=horizontal(delta);
        auto desired=p.position;
        car.contact_=car.track_.project(p.position,car.contact_.segment);
        if(!p.tumble.active) car.resolveWall(pass);
        car.groundFrame();
        if(p.tumble.active) p.heave=height+delta.y-p.height;
        return p.position-desired;
    };
    auto blockedA=move(*this,-da*depth);
    auto blockedB=move(b,db*depth);
    // Transfer the share blocked by a track wall to the free chassis.
    float lostA=simd_dot(blockedA,horizontal(n)),lostB=-simd_dot(blockedB,horizontal(n));
    if(lostA>0 && simd_dot(db,n)>1.e-6f) move(b,db*(lostA/simd_dot(db,n)));
    if(lostB>0 && simd_dot(da,n)>1.e-6f) move(*this,-da*(lostB/simd_dot(da,n)));
    return true;
}
}
