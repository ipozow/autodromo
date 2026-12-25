#include "Vehicle.hpp"
#include "Tire.hpp"
#include <algorithm>
#include <cmath>

namespace autodromo {
namespace {
constexpr float dt = float(FixedClock::period);
constexpr float gears[] = {-3.15f,3.04f,2.16f,1.62f,1.29f,1.06f,.878f};
constexpr float engineRPM(float speed, int gear, float finalDrive) {
    return std::abs(speed * gears[gear] * finalDrive) * 60.f / (tau * Vehicle::radius);
}
}

Pose interpolate(const Pose& a, const Pose& b, float f) {
    Pose p = b;
    p.position = a.position + (b.position-a.position)*f;
    p.heading = a.heading + angleDiff(b.heading,a.heading)*f;
    p.height=std::lerp(a.height,b.height,f);
    p.roadPitch=std::lerp(a.roadPitch,b.roadPitch,f);
    p.roadRoll=std::lerp(a.roadRoll,b.roadRoll,f);
    p.speed = std::lerp(a.speed,b.speed,f);
    p.lateral = std::lerp(a.lateral,b.lateral,f);
    p.yawRate = std::lerp(a.yawRate,b.yawRate,f);
    p.slip = std::lerp(a.slip,b.slip,f);
    p.roll = std::lerp(a.roll,b.roll,f);
    p.pitch = std::lerp(a.pitch,b.pitch,f);
    p.heave = std::lerp(a.heave,b.heave,f);
    p.steer = std::lerp(a.steer,b.steer,f);
    for(int i=0;i<4;++i) {
        p.wheels[i].angle = a.wheels[i].angle + angleDiff(b.wheels[i].angle,a.wheels[i].angle)*f;
        p.wheels[i].compression = std::lerp(a.wheels[i].compression,b.wheels[i].compression,f);
        p.wheels[i].lift = std::lerp(a.wheels[i].lift,b.wheels[i].lift,f);
        p.wheels[i].steer = std::lerp(a.wheels[i].steer,b.wheels[i].steer,f);
    }
    return p;
}
void Vehicle::groundFrame() {
    if(!track_.elevated()) return;
    V2 gradient=contact_.road.gradient(), f=direction(p_.heading);
    p_.height=contact_.height();
    p_.roadPitch=std::atan(simd_dot(gradient,f));
    p_.roadRoll=std::atan(simd_dot(gradient,rightOf(f)));
}
void Vehicle::reset(float s, float offset) {
    Station st = track_.at(s);
    p_ = {};
    p_.position = st.at(std::clamp(offset,-st.leftWall+1.2f,st.rightWall-1.2f));
    p_.heading = std::atan2(st.forward.x,-st.forward.y);
    contact_ = track_.project(p_.position);
    groundFrame();
    ride_={};
    ride_.model=model_;
    for(int i=0;i<4;++i) {
        auto delta=wheelOffset(i);
        auto here=p_.position+delta.y*st.forward+delta.x*rightOf(st.forward);
        auto patch=track_.project(here,contact_.segment);
        p_.wheels[i].surface=patch.surface;
        p_.wheels[i].lift=ride_.hubs[i].height=Track::elevation(patch.offset,patch.road.width);
        p_.wheels[i].load=Suspension::staticLoad(i,model_);
        ride_.heave+=ride_.hubs[i].height*.25f;
    }
    p_.heave=ride_.heave;
    for(int i=0;i<4;++i) p_.wheels[i].compression=ride_.travel(i);
    last_ = p_;
    shiftTime_ = 0;
    driveLimiter_=1;
}

void AeroWake::include(const Pose& follower,const Pose& leader) {
    if(follower.speed<=12 || leader.speed<=12) return;
    V2 delta=leader.position-follower.position;
    if(simd_length_squared(delta)>=square(85.f)) return;
    V2 axis=direction(leader.heading);
    float gap=simd_dot(delta,axis);
    if(gap<=2.5f) return;
    float parallel=saturate((simd_dot(axis,direction(follower.heading))-.95f)*25.f);
    float height=leader.height-follower.height-gap*std::tan(leader.roadPitch);
    float flow=saturate((std::min(leader.speed,follower.speed)-12.f)/18.f);
    float near=saturate((gap-2.5f)*.5f)*square(saturate((85-gap)/80));
    float strength=flow*parallel*near*saturate(1-square(height/(1.45f+.04f*gap)));
    float side=simd_dot(delta,rightOf(axis));
    // The low-pressure region spreads and fades downstream. The loss of
    // aerodynamic load recovers sooner as the car moves out to overtake.
    float drag=strength*saturate(1-square(side/(1.94f+.04f*gap)));
    float down=strength*saturate(1-square(side/(1.29f+.026f*gap)));
    dragLoss=std::max(dragLoss,.25f*drag);
    downforceLoss=std::max(downforceLoss,.14f*down);
}

void Vehicle::step(Controls in,AeroWake wake) {
    last_ = p_;
    auto& p = p_;
    const auto& car=spec(model_);
    const float gravityLoad=car.weight();
    float u = p.speed, v = p.lateral, r = p.yawRate;
    const float speed = std::abs(u);
    const float motion=p.groundSpeed();
    V2 fwd = direction(p.heading), right = rightOf(fwd);
    // A broadside slide can carry the car through zero forward speed.
    // Brake first and only change drive direction once it actually stops.
    bool changing=in.reverse?p.gear>0:(in.throttle>0 && p.gear<0);
    bool opposing=(changing && motion>.35f) || (in.reverse && u>.35f) ||
                  (!in.reverse && in.throttle>0 && u<-.35f);
    if (motion <= .35f) {
        if (in.reverse) p.gear = -1;
        else if (p.gear<0 && in.throttle>0) p.gear = 1;
    }
    p.brake = damp(p.brake,opposing?1.f:saturate(in.brake),26,dt);
    float throttle = (opposing || in.brake>.01f || in.handbrake) ? 0 : saturate(in.reverse ? 1 : in.throttle);
    p.throttle = damp(p.throttle,throttle,throttle>p.throttle?9:23,dt);
    float requested = steeringLock(p,in.steer)*std::clamp(in.steer,-1.f,1.f);
    bool unwinding = std::abs(requested)<std::abs(p.steer) || requested*p.steer<0;
    if(in.centering>0 && requested==0)
        p.steer *= 1.f-saturate(in.centering);
    else
        p.steer = damp(p.steer, requested, unwinding?12:6.5f, dt);

    shiftTime_ = std::max(0.f,shiftTime_-dt);
    int gear = std::max(p.gear,0);
    const float drivenSpeed=.5f*(p.wheels[2].speed+p.wheels[3].speed)*radius;
    float wheelRPM = engineRPM(drivenSpeed,gear,car.finalDrive);
    if (gear > 0 && shiftTime_ == 0) {
        int next = gear;
        if (wheelRPM > car.shiftRPM && gear<6 && p.brake<.08f && engineRPM(u,gear,car.finalDrive)>car.shiftRPM-1080) ++next;
        else if (gear>1 && engineRPM(u,gear,car.finalDrive)<car.shiftRPM-4180 && engineRPM(u,gear-1,car.finalDrive)<car.shiftRPM-630) --next;
        if (next != gear) {
            p.gear = gear = next;
            shiftTime_ = car.shiftSeconds;
            wheelRPM = engineRPM(drivenSpeed,gear,car.finalDrive);
        }
    }
    float rpm = std::max(wheelRPM, 940 + p.throttle*2050);
    p.rpm = damp(p.rpm,std::min(rpm,car.redline+100),shiftTime_>0?21:13,dt);
    // Rear axle torque with a progressive slip limiter and viscous coupling.
    float drive = car.torque(p.rpm) * p.throttle * gears[gear] * car.finalDrive * .92f;
    float spin = std::max(0.f,(drivenSpeed-u)*std::copysign(1.f,drive)/std::max(speed,3.f));
    // A finite control bandwidth avoids alternating traction cuts at launch.
    driveLimiter_=damp(driveLimiter_,1.f/(1.f+130.f*square(std::max(0.f,spin-.085f))),52.f,dt);
    drive*=driveLimiter_;
    const float coupling=std::clamp(7.5f*(p.wheels[2].speed-p.wheels[3].speed),-125.f,125.f);
    p.torqueCut=shiftTime_ > .03f || wheelRPM > car.redline || (gear==0 && speed>13);
    if(p.torqueCut) drive=0;

    constexpr float base = front+rear;
    const float downforce = .5f*1.225f*car.downArea*u*u*(1-wake.downforceLoss);
    const float rolling = .014f*gravityLoad + (1-p.throttle)*(.32f*speed*speed+9*speed);
    const float brakeForce = p.brake * gravityLoad * car.brakeForce;
    float fx = 0, fy = 0, mz = 0, scrub = 0;
    std::array<float,4> loads;
    const V2 slope=contact_.road.gradient();
    const float upFactor=1.f/std::sqrt(1.f+simd_length_squared(slope));
    const V2 gradeForce=-gravityLoad*upFactor*slope;
    const float advance=simd_dot(fwd*u+right*v,contact_.road.forward);
    const float normalCorrection=(upFactor-1.f)*9.80665f+square(advance)*contact_.road.verticalCurve;

    for (int i=0; i<4; ++i) {
        auto& w = p.wheels[i];
        bool ahead = i<2;
        float side = wheelOffset(i).x, along = wheelOffset(i).y;
        V2 here = p.position + along*fwd + side*right;
        Contact patch = track_.project(here,contact_.segment);
        w.surface = patch.surface;
        float surface=Track::elevation(patch.offset,patch.road.width);
        // The chassis coordinates follow the local tangent plane. Only the
        // departure from it is a displacement input to a suspension corner.
        if(track_.elevated())
            surface+=patch.height()-p.height-simd_dot(slope,here-p.position);
        w.load = loads[i] = ride_.load(i,surface);
        float mu = Track::grip(w.surface);
        if(w.surface==Surface::asphalt || w.surface==Surface::kerb) mu*=car.grip;

        // Wheel-centre velocities and approximate Ackermann steering.
        float angle = ahead ? std::atan2(std::tan(p.steer)*base,base-side*std::tan(p.steer)) : 0;
        w.steer=angle;
        float c=std::cos(angle), s=std::sin(angle);
        float wheelU = u-r*side, wheelV = v+r*along;
        float longitudinal = c*wheelU + s*wheelV;
        float lateral = c*wheelV - s*wheelU;
        float slipAngle = std::atan2(lateral,std::max(2.4f,std::abs(longitudinal)));
        bool paved=w.surface!=Surface::grass && w.surface!=Surface::gravel;
        auto patchGrip=cornering(slipAngle,w.slipRatio,ahead,paved);
        float capacity=w.load*mu*loadFactor(w.load,Suspension::staticLoad(i,model_))*patchGrip.grip;
        // Relaxation length for side force, with a bounded response at walking speed.
        float response = std::max(speed,9.f)/.28f;
        w.sideForce=w.load>0?damp(w.sideForce,capacity*patchGrip.lateral,response,dt):0;
        bool rearLock=in.handbrake && !ahead;
        // Once the handbrake has stopped a wheel the patch scrubs in
        // the direction opposite the full sliding velocity, including
        // the lateral component as the chassis rotates through 90°.
        if(rearLock && w.speed==0)
            w.sideForce=-capacity*lateral/std::max(.6f,std::hypot(longitudinal,lateral));
        float sideDemand=std::min(rearLock?capacity:.97f*capacity,std::abs(w.sideForce));
        float maxLong=std::sqrt(std::max(0.f,square(capacity)-square(sideDemand)));
        // Simplified anti-lock guard for the service brakes. The handbrake bypasses it.
        float resistance=std::min((ahead?.31f:.19f)*brakeForce,.92f*maxLong)+rolling*(w.load/gravityLoad);
        if(rearLock) resistance+=.55f*gravityLoad;
        if(patch.surface==Surface::gravel) resistance+=.075f*w.load;
        if(patch.surface==Surface::grass) resistance+=.037f*w.load;
        float applied=ahead?0.f:drive*.5f+(i==2?-coupling:coupling);
        auto patchForce=rollWheel(w.speed,longitudinal,applied,resistance*radius,maxLong,
                                  patch.surface==Surface::gravel?.24f:patch.surface==Surface::grass?.205f:.145f,radius,car.wheelInertia,dt);
        float longForce=patchForce.force;
        w.speed=patchForce.angularSpeed;
        w.slipRatio=patchForce.slipRatio;
        float maxSide = std::sqrt(std::max(0.f,square(capacity)-square(longForce)));
        float sideForce = std::clamp(w.sideForce,-maxSide,maxSide);
        w.longitudinalForce=longForce;
        w.lateralForce=sideForce;
        float x = c*longForce - s*sideForce, y = s*longForce + c*sideForce;
        fx += x;
        fy += y;
        mz += along*y - side*x;
        w.slip = saturate(patchGrip.scrub + 2.9f*std::max(0.f,std::abs(w.slipRatio)-.075f));
        scrub = std::max(scrub, w.slip*saturate(w.load/1400.f));
        w.angle = std::remainder(w.angle + dt*.5f*(w.speed+last_.wheels[i].speed),tau);
    }
    ride_.step(loads,fx,fy,downforce,normalCorrection);
    p.roll=ride_.roll;
    p.pitch=ride_.pitch;
    p.heave=ride_.heave;
    for(int i=0;i<4;++i) {
        p.wheels[i].lift=ride_.hubs[i].height;
        p.wheels[i].compression=ride_.travel(i);
    }
    fx-=.5f*1.225f*car.dragArea*u*speed*(1-wake.dragLoss);
    fx+=simd_dot(gradeForce,fwd);
    fy+=simd_dot(gradeForce,right);
    p.slip = damp(p.slip, scrub*saturate(motion*.15f), 18, dt);
    p.longitudinalG = damp(p.longitudinalG,fx/gravityLoad,14,dt);
    p.lateralG = damp(p.lateralG,fy/gravityLoad,14,dt);
    // Apply the impulse once in the old body frame. Rotate its result
    // into the new frame exactly. A first-order yaw cross term injects
    // kinetic energy at large yaw rates, most noticeably during a spin.
    p.yawRate += (mz/car.yawInertia-.19f*r)*dt;
    float rotation=.5f*(p.yawRate+r)*dt;
    float c=std::cos(rotation), s=std::sin(rotation);
    float along=u+fx/car.mass*dt, across=v+fy/car.mass*dt;
    p.speed = c*along+s*across;
    p.lateral = c*across-s*along;
    // A car sliding sideways still has momentum even as its longitudinal
    // speed crosses zero. Only damp the final settling motion at rest.
    if (motion < 1 && throttle==0) {
        float fade = std::exp(-15.f*dt*(1-motion));
        p.lateral *= fade;
        p.yawRate *= fade;
        bool hold=track_.elevated() && motion<.16f && (in.brake>.22f || in.handbrake);
        if ((hold || p.speed*u<=0 || std::abs(p.speed)<.018f) && std::abs(p.lateral)<.06f) {
            p.speed = p.lateral = p.yawRate = 0;
            for(auto& w:p.wheels) w.sideForce=w.speed=w.slipRatio=0;
        }
    }
    p.heading = std::remainder(p.heading + rotation,tau);
    fwd=direction(p.heading);
    right=rightOf(fwd);
    p.position += (fwd*(p.speed*std::cos(p.roadPitch))+right*(p.lateral*std::cos(p.roadRoll)))*dt;
    p.impact*=std::exp(-dt*12.f);
    contact_ = track_.project(p.position,contact_.segment);
    V2 normal = rightOf(contact_.road.forward) * std::copysign(1.f,contact_.offset);
    float extent = 1.0f*std::abs(simd_dot(right,normal)) + 2.24f*std::abs(simd_dot(fwd,normal));
    float penetration = std::abs(contact_.offset)+extent-contact_.road.boundary(contact_.offset);
    if (penetration>0) {
        p.position -= (penetration+.002f)*normal;
        V2 velocity = p.speed*fwd + p.lateral*right;
        float out = std::max(0.f,simd_dot(velocity,normal));
        if(out>.65f && out/12.f>p.impact) {
            p.impact=saturate(out/12.f);
            p.impactPan=std::clamp(simd_dot(right,normal),-1.f,1.f);
        }
        velocity = (velocity - 1.12f*out*normal) * (1.f-std::min(.25f,.018f*out));
        p.speed = simd_dot(fwd,velocity);
        p.lateral = simd_dot(right,velocity);
        p.yawRate *= .64f;
        contact_ = track_.project(p.position,contact_.segment);
    }
    groundFrame();
}

bool Vehicle::resolveContact(Vehicle& b) {
    const V2 separation=b.p_.position-p_.position;
    if(simd_length_squared(separation)>25.f || std::abs(p_.height-b.p_.height)>2.1f) return false;
    const auto f=direction(p_.heading),r=rightOf(f),g=direction(b.p_.heading),h=rightOf(g);
    auto extent=[](V2 n,V2 forward,V2 right) {
        return halfLength*std::abs(simd_dot(n,forward))+halfWidth*std::abs(simd_dot(n,right));
    };
    V2 normal{};
    float depth=6;
    for(auto axis:{f,r,g,h}) {
        float d=simd_dot(separation,axis);
        float overlap=extent(axis,f,r)+extent(axis,g,h)-std::abs(d);
        if(overlap<=0) return false;
        if(overlap<depth) { depth=overlap; normal=d>=0?axis:-axis; }
    }
    const auto& aSpec=spec(model_);
    const auto& bSpec=spec(b.model_);
    float invA=1.f/aSpec.mass,invB=1.f/bSpec.mass;
    float turnA=1.f/aSpec.yawInertia,turnB=1.f/bSpec.yawInertia;
    V2 tangent=rightOf(normal);
    float lateral=simd_dot(separation,tangent),ta=extent(tangent,f,r),tb=extent(tangent,g,h);
    float overlapCenter=.5f*(std::max(-ta,lateral-tb)+std::min(ta,lateral+tb));
    auto armA=normal*(extent(normal,f,r)-.5f*depth)+tangent*overlapCenter;
    auto armB=armA-separation;
    V2 va=f*p_.speed+r*p_.lateral,vb=g*b.p_.speed+h*b.p_.lateral;
    V2 relative=vb+rightOf(armB)*b.p_.yawRate-va-rightOf(armA)*p_.yawRate;
    float closing=-simd_dot(relative,normal);
    if(closing>0) {
        auto cross=[](V2 a,V2 v){return simd_dot(rightOf(a),v);};
        auto inverseMass=[&](V2 axis){
            return invA+invB+square(cross(armA,axis))*turnA+square(cross(armB,axis))*turnB;
        };
        float j=1.08f*closing/inverseMass(normal);
        float jt=std::clamp(-simd_dot(relative,tangent)/inverseMass(tangent),-.28f*j,.28f*j);
        V2 impulse=normal*j+tangent*jt;
        va-=impulse*invA;vb+=impulse*invB;
        p_.speed=simd_dot(va,f);p_.lateral=simd_dot(va,r);
        b.p_.speed=simd_dot(vb,g);b.p_.lateral=simd_dot(vb,h);
        p_.yawRate=std::clamp(p_.yawRate-cross(armA,impulse)*turnA,-5.f,5.f);
        b.p_.yawRate=std::clamp(b.p_.yawRate+cross(armB,impulse)*turnB,-5.f,5.f);
        if(closing>.5f) {
            float hit=saturate(closing/11);
            if(hit>p_.impact){p_.impact=hit;p_.impactPan=simd_dot(normal,r);}
            if(hit>b.p_.impact){b.p_.impact=hit;b.p_.impactPan=-simd_dot(normal,h);}
        }
    }
    V2 correction=normal*((depth+.001f)/(invA+invB));
    p_.position-=correction*invA;
    b.p_.position+=correction*invB;
    contact_=track_.project(p_.position,contact_.segment);
    b.contact_=b.track_.project(b.p_.position,b.contact_.segment);
    groundFrame();
    b.groundFrame();
    return true;
}

Controls Vehicle::benchmarkInput(float pace,float line) const {
    float u = std::max(0.f,p_.speed);
    float dist = contact_.road.distance;
    const bool mount=track_.elevated();
    float targetSpeed = mount ? 72.f : 46.f;
    for(int i=0; i<=(mount?420:120); i+=4) {
        auto point=track_.at(dist+i);
        float k = std::abs(point.curvature);
        // Brake earlier on the descent to Forest's Elbow and into the Chase.
        float allowed = mount ?
            std::sqrt(std::max(0.f,6.4f/std::max(k,.0001f)+10.6f*std::max(0,i-16)
                +19.61f*(point.height-contact_.road.height))) :
            std::sqrt(5.4f/std::max(k,.0001f) + 9.f*std::max(0,i-14));
        targetSpeed = std::min(targetSpeed,allowed);
    }
    targetSpeed*=pace;
    V2 rel = track_.at(dist+7+u*.63f).at(line)-p_.position;
    float k = 2*simd_dot(rel,rightOf(direction(p_.heading)))/std::max(1.f,simd_length_squared(rel));
    float yawError = k*u-p_.yawRate;
    float angle=std::atan((front+rear)*k)+.11f*yawError;
    float steer=angle/steeringLock(p_,angle);
    return {saturate((targetSpeed-u)*.65f),saturate((u-targetSpeed)*.34f),std::clamp(steer,-1.f,1.f)};
}
}
