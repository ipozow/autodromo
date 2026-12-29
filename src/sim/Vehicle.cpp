#include "Vehicle.hpp"
#include "ContactDynamics.hpp"
#include "Tire.hpp"
#include "RoadFilm.h"
#include "WaterLine.hpp"
#include "RideSurface.hpp"
#include <algorithm>
#include <cmath>
#include <type_traits>
#include <stdexcept>

namespace autodromo {
namespace {
constexpr float dt = float(FixedClock::period);
constexpr float yawBrakeWeight=.075f, stabilityFeedback=.02f;
constexpr float engineRPM(float speed,int gear,const Specification& car) {
    return std::abs(speed * car.gearRatio(gear) * car.finalDrive) * 60.f / (tau * Vehicle::radius);
}
float smooth(float t) {
    t=saturate(t);
    return t*t*(3-2*t);
}
void sweepTread(Wheel& w,float oldOmega,float vx,float vy,float radius,
                float normal,bool paved,float wet) {
    float tread=.5f*(w.speed+oldOmega)*radius;
    float travel=treadExposure(vx,vy,tread,w.load/normal,dt);
    w.pickup=paved?remainingPickup(w.pickup,wet,travel):
             collectPickup(w.pickup,travel,w.surface==Surface::grass,wet);
}
float wheelSteer(const Pose& p,int i) {
    if(i>=2) return 0;
    constexpr float base=Vehicle::front+Vehicle::rear;
    const float side=Vehicle::wheelOffset(i).x;
    const float tangent=std::tan(p.steer);
    const float angle=std::atan2(tangent*base,base-side*tangent);
    // A crushed front corner can bend its steering link. The offset
    // belongs to that wheel, even with the steering rack centered.
    const float panel=i?p.damage.right:p.damage.left;
    const float tire=p.damage.tires[i];
    if(panel<=.24f || tire<=.35f) return angle;
    const float bend=smooth((tire-.35f)/.55f)*smooth((panel-.24f)/.26f);
    return angle+std::copysign(degrees(.65f)*bend,side);
}
float counterTravel(const Pose& p) {
    const float beta=std::abs(p.lateral)/std::max(8.f,p.speed);
    return smooth((beta-.030f)/.078f)*smooth((p.speed-8)/9);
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
    if(a.tumble.active && b.tumble.active)
        p.tumble.orientation=simd_slerp(a.tumble.orientation,b.tumble.orientation,f);
    p.steer = std::lerp(a.steer,b.steer,f);
    p.fuelL=std::lerp(a.fuelL,b.fuelL,f);
    p.clutch=std::lerp(a.clutch,b.clutch,f);
    p.dirt=std::lerp(a.dirt,b.dirt,f);
    p.battery = std::lerp(a.battery,b.battery,f);
    p.powerKW = std::lerp(a.powerKW,b.powerKW,f);
    // Only interpolate the age of the same impact. A fresh contact has
    // already resolved at its new world-space point.
    if(b.strike.active() && simd_equal(a.strike.origin,b.strike.origin) && a.strike.age<=b.strike.age)
        p.strike.age=std::lerp(a.strike.age,b.strike.age,f);
    for(int i=0;i<4;++i) {
        p.wheels[i].angle = a.wheels[i].angle + angleDiff(b.wheels[i].angle,a.wheels[i].angle)*f;
        p.wheels[i].compression = std::lerp(a.wheels[i].compression,b.wheels[i].compression,f);
        p.wheels[i].lift = std::lerp(a.wheels[i].lift,b.wheels[i].lift,f);
        p.wheels[i].steer = std::lerp(a.wheels[i].steer,b.wheels[i].steer,f);
        p.wheels[i].tireC=std::lerp(a.wheels[i].tireC,b.wheels[i].tireC,f);
        p.wheels[i].brakeC=std::lerp(a.wheels[i].brakeC,b.wheels[i].brakeC,f);
        p.wheels[i].deflation=std::lerp(a.wheels[i].deflation,b.wheels[i].deflation,f);
        p.wheels[i].pickup=std::lerp(a.wheels[i].pickup,b.wheels[i].pickup,f);
        p.wheels[i].wear=std::lerp(a.wheels[i].wear,b.wheels[i].wear,f);
        p.wheels[i].kPa=std::lerp(a.wheels[i].kPa,b.wheels[i].kPa,f);
        p.wheels[i].swept=std::lerp(a.wheels[i].swept,b.wheels[i].swept,f);
        p.wheels[i].friction=std::lerp(a.wheels[i].friction,b.wheels[i].friction,f);
        // Hold the discrete ABS observation with absActive and wheel speed.
        // Blend effort only across continuous pad contact, so a switch to
        // pure regeneration cannot leave a caliper active for an extra key.
        auto before=a.brakes[i].pad,after=b.brakes[i].pad;
        if(before && after && before!=after && f>=0 && f<=1)
            p.brakes[i].pad=std::uint8_t(std::lerp(float(before),float(after),f)+.5f);
    }
    return p;
}
float Vehicle::weatherGrip(float wet,Surface surface,float metresPerSecond) {
    if(!wet) return 1;
    const float speed=std::abs(metresPerSecond);
    // Film builds progressively faster than the tread can evacuate water.
    // Painted kerbs and a saturated grass verge lose adhesion sooner.
    const float film=smooth((speed-8.f)/44.f);
    if(surface==Surface::grass) return 1-wet*(.40f+.10f*film);
    if(surface==Surface::gravel) return 1-wet*(.14f+.08f*film);
    const float paint=surface==Surface::kerb?.17f:surface==Surface::runoff?.08f:0.f;
    return 1-wet*(.19f+paint+.22f*film+.08f*smooth((speed-48.f)/26.f));
}

float Vehicle::steeringLock(const Pose& p,float input) {
    const float speed=std::abs(p.speed);
    const float normal=.047f+.505f/(1+square(speed/10.8f));
    if(p.speed<=8 || p.lateral*input<=0) return normal;
    // Only an explicit countersteer request can use the expanded rack.
    // As the yaw subsides, give the driver finer resolution around the
    // catch point. There is no automatic steering angle or yaw correction.
    float beta=std::atan2(std::abs(p.lateral),p.speed);
    float extra=std::min(.32f,std::max(0.f,beta-degrees(2.5f))*1.28f)*saturate((speed-8)/9);
    float yawIntoSlide=-p.yawRate*std::copysign(1.f,p.lateral);
    float caught=smooth(1-yawIntoSlide/.35f)*(1-smooth((beta-.18f)/.12f));
    float lock=std::min(.552f,normal+extra)*(1-.70f*counterTravel(p)*caught);
    return std::max(.60f*normal,lock);
}

void Vehicle::groundFrame() {
    if(!track_.elevated()) return;
    const auto section=rideSurface(track_,contact_,p_.position);
    V2 gradient=section.gradient,f=direction(p_.heading);
    p_.height=float(section.height);
    p_.roadPitch=std::atan(simd_dot(gradient,f));
    p_.roadRoll=std::atan(simd_dot(gradient,rightOf(f)));
}
void Vehicle::reset(float s, float offset) {
    place(s,offset,spec(model_).electric()?0:setup_.fuel);
}

void Vehicle::balanceFuel() {
    ride_.balance(fuelDelta());
    p_.pitch=ride_.pitch;
    p_.heave=ride_.heave;
    for(int i=0;i<4;++i) {
        auto& w=p_.wheels[i];
        w.lift=ride_.hubs[i].height;
        w.load=Suspension::staticLoad(i,model_)*(runningMass()/spec(model_).mass);
        w.compression=ride_.travel(i);
    }
}

void Vehicle::place(float s,float offset,double litres) {
    Station st = track_.at(s);
    p_ = {};
    previousShift_=0;
    fuelL_=litres;
    p_.fuelL=float(fuelL_);
    if(spec(model_).electric()) p_.rpm=0;
    chargeKWh_=spec(model_).batteryKWh;
    carcassC_.fill(p_.wheels[0].tireC);
    brakePressure_.fill(1.f);
    p_.brakes.fill({0,0});
    treadWater_.fill(0);
    tractionTrim_=0;
    p_.position = st.at(std::clamp(offset,-st.leftWall+1.2f,st.rightWall-1.2f));
    p_.heading = std::atan2(st.forward.x,-st.forward.y);
    contact_ = track_.project(p_.position);
    groundFrame();
    ride_={};
    ride_.model=model_;
    ride_.configure(setup_);
    const auto ref=rideSurface(track_,contact_,p_.position);
    for(int i=0;i<4;++i) {
        auto delta=wheelOffset(i);
        auto here=p_.position+delta.y*st.forward+delta.x*rightOf(st.forward);
        auto patch=track_.project(here,contact_.segment);
        p_.wheels[i].kPa=float(setup_.cold(i));
        p_.wheels[i].surface=patch.surface;
        p_.wheels[i].lift=ride_.hubs[i].height=rideInput(track_,patch,here,p_.position,ref);
        ride_.heave+=ride_.hubs[i].height*.25f;
    }
    balanceFuel();
    last_ = p_;
    shiftTime_ = 0;
    driveLimiter_=1;
}

void Vehicle::setSetup(Setup setup) {
    if(!setup.valid()) throw std::invalid_argument("Reglaje fuera de rango");
    if(spec(model_).electric()) setup.transmission=Transmission::automatic;
    setup_=setup;
    ride_.configure(setup_);
}

bool Vehicle::refuel() {
    if(p_.groundSpeed()>.35f || p_.damage.wrecked()) return false;
    const auto& engine=spec(model_);
    if(engine.electric()) {
        chargeKWh_=engine.batteryKWh;
        p_.battery=1;
    } else {
        fuelL_=48;
        p_.fuelL=48;
    }
    balanceFuel();
    last_=p_;
    return true;
}

bool Vehicle::service(Compound next) {
    if(next>Compound::automatic || !refuel()) return false;
    if(next!=Compound::automatic) setup_.compound=next;
    p_.damage.tires={};
    for(int i=0;i<4;++i) {
        auto& w=p_.wheels[i];
        ride_.hubs[i].height+=Damage::flatRadiusLoss*w.deflation;
        w.lift=ride_.hubs[i].height;
        w.deflation=w.pickup=w.wear=0;
        w.kPa=float(setup_.cold(i));
        w.tireC=carcassC_[i]=22;
        treadWater_[i]=0;
        w.compression=ride_.travel(i);
    }
    last_=p_;
    return true;
}

void Vehicle::recover(float s,float offset) {
    const auto damage=p_.damage;
    const auto wheels=p_.wheels;
    const auto carcass=carcassC_;
    const float peak=p_.strike.peakDeltaV;
    const float dirt=p_.dirt;
    const double remaining=chargeKWh_;
    place(s,offset,fuelL_);
    p_.strike.peakDeltaV=peak;
    p_.damage=damage;
    p_.dirt=dirt;
    carcassC_=carcass;
    for(int i=0;i<4;++i) {
        p_.wheels[i].steer=wheelSteer(p_,i);
        p_.wheels[i].tireC=wheels[i].tireC;
        p_.wheels[i].brakeC=wheels[i].brakeC;
        p_.wheels[i].pickup=wheels[i].pickup;
        p_.wheels[i].wear=wheels[i].wear;
        p_.wheels[i].kPa=wheels[i].kPa;
    }
    if(damage.wrecked()) {p_.rpm=0;p_.torqueCut=true;}
    for(int i=0;i<4;++i) if(damage.punctured(i)) {
        p_.wheels[i].deflation=1;
        p_.wheels[i].kPa=0;
        ride_.hubs[i].height-=Damage::flatRadiusLoss;
        p_.wheels[i].lift=ride_.hubs[i].height;
        ride_.heave-=Damage::flatRadiusLoss*.25f;
    }
    p_.heave=ride_.heave;
    for(int i=0;i<4;++i) p_.wheels[i].compression=ride_.travel(i);
    if(spec(model_).electric()) {
        chargeKWh_=remaining;
        p_.battery=float(remaining/spec(model_).batteryKWh);
    }
    last_=p_;
}

void Vehicle::strike(float deltaV,V2 directionToContact,V2 arm) {
    // The normal impulse per unit mass distinguishes a fast brush along
    // a wall from a direct hit. Rubs below this threshold leave no damage.
    if(deltaV<=.80f) return;
    auto& d=p_.damage;
    const auto fwd=direction(p_.heading),right=rightOf(fwd);
    const float nx=simd_dot(directionToContact,fwd),ny=simd_dot(directionToContact,right);
    const float x=std::clamp(simd_dot(arm,fwd)/halfLength,-1.f,1.f);
    const float y=std::clamp(simd_dot(arm,right)/halfWidth,-1.f,1.f);
    auto& hit=p_.strike;
    hit.peakDeltaV=std::max(hit.peakDeltaV,deltaV);
    if(deltaV>2.f && (hit.age>=.15f || deltaV>hit.deltaV)) {
        hit.origin=p_.position+arm-directionToContact*.035f;
        hit.normal=directionToContact;
        hit.gradient=fwd*std::tan(p_.roadPitch)+right*std::tan(p_.roadRoll);
        hit.height=p_.height+simd_dot(hit.gradient,hit.origin-p_.position);
        auto tangent=rightOf(directionToContact);
        hit.carry=tangent*simd_dot(tangent,fwd*p_.speed+right*p_.lateral);
        hit.age=0;
        hit.deltaV=deltaV;
    }
    const float crush=(deltaV-.80f)/16.f;
    const float dent=.40f*crush+.95f*square(crush);
    auto deform=[&](float& panel,float direct,float local) {
        panel=saturate(panel+dent*(.73f*std::max(0.f,direct)+.27f*std::max(0.f,local)));
    };
    deform(d.front,nx,x);
    deform(d.rear,-nx,-x);
    deform(d.right,ny,y);
    deform(d.left,-ny,-y);
    // A direct side hit has much less crush space. Mechanical loss
    // accumulates, even when a second impact lands on a different sector.
    d.drive=saturate(d.drive+square(std::max(0.f,deltaV-4.f)/(13.f-2.5f*std::abs(ny))));
    for(int i=0;i<4;++i) {
        const float nearEnd=.5f+.5f*(i<2?x:-x);
        const float nearSide=.5f+.5f*(i%2?y:-y);
        const float proximity=nearEnd*nearSide;
        const float impulse=std::max(0.f,deltaV-2.f)*(1.f+.38f*std::abs(ny));
        d.tires[i]=saturate(d.tires[i]+proximity*square(impulse/8.6f));
    }
    for(int i=0;i<2;++i) p_.wheels[i].steer=wheelSteer(p_,i);
    // Tripping on a wheel below the centre of mass converts part of
    // the dissipated lateral work into lift and rotation. A frontal
    // crash without a lateral impulse stays on its wheels.
    float lateral=std::abs(ny)*deltaV;
    if(d.wrecked() && lateral>19.5f && !p_.tumble.active) {
        auto& t=p_.tumble;
        // Transfer the current centre of mass and road-frame momentum
        // before the free solver takes over. The ground reference on a
        // bank is not directly below the CG in world coordinates.
        collision::Hull chassis(p_);
        collision::ContactBody previous(chassis,chassis.origin,p_,ride_,runningMass(),yawInertia());
        t.orientation=collision::orientation(p_);
        t.active=true;
        p_.position=horizontal(chassis.origin);
        contact_=track_.project(p_.position,contact_.segment);
        groundFrame();
        p_.heave=chassis.origin.y-collision::cg-p_.height;
        p_.speed=simd_dot(horizontal(previous.velocity),fwd);
        p_.lateral=simd_dot(horizontal(previous.velocity),right);
        t.vertical=previous.velocity.y+std::min(5.1f,.23f*lateral);
        float rate=std::copysign(std::min(9.7f,.36f*lateral),ny);
        t.omega=previous.forward*rate+previous.side*std::clamp(nx*deltaV*.07f,-2.f,2.f)
               +collision::ContactBody::yaw*p_.yawRate;
    }
    if(d.wrecked()) {
        p_.throttle=p_.rpm=p_.powerKW=0;
        p_.torqueCut=true;
        p_.tractionActive=p_.stabilityActive=false;
    }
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

struct Vehicle::Axle {
    float drive{},coupling{},yawBrake{};
    float regenLift{},regenTorque{};
    bool idle{};
};

Vehicle::Axle Vehicle::actuate(Controls in) {
    auto& p = p_;
    auto car=spec(model_);
    car.finalDrive=setup_.tune.finalDrive(car);
    const float gravityLoad=car.weight();
    const auto& damage=p.damage;
    const bool electric=car.electric();
    const bool wrecked=damage.wrecked();
    float u = p.speed, v = p.lateral, r = p.yawRate;
    const float speed = std::abs(u);
    const float motion=p.groundSpeed();
    const bool autoShift=in.pitAssist || setup_.transmission==Transmission::automatic;
    const bool pattern=!electric && !autoShift && in.slot>=-1;
    const bool manualClutch=setup_.transmission==Transmission::clutch && !in.pitAssist;
    p.clutch=manualClutch?saturate(in.clutch):0.f;
    shiftTime_=std::max(0.f,shiftTime_-dt);
    if(pattern && !wrecked && in.slot!=p.gear) {
        // Moving the stick into neutral opens the driveline immediately.
        // Wait for the clutch before engaging a gear. The interlock rejects
        // a direction change in motion or a downshift beyond the rev limit.
        if(!in.slot) p.gear=0;
        else if((!manualClutch || p.clutch>=.72f) && shiftTime_==0) {
            bool directionOK=motion<=.35f || (in.slot>0 && u>=0);
            bool ratioOK=in.slot<=car.topGear() &&
                engineRPM(u,std::max(in.slot,0),car)<car.redline-120;
            p.gear=directionOK && ratioOK?in.slot:0;
            if(p.gear) shiftTime_=car.shiftSeconds;
        }
    } else if(!pattern && !p.gear) {
        // Releasing a shifter in neutral must leave the paddle/keyboard
        // controls usable without selecting reverse while the car moves.
        p.gear=u<-.35f?-1:1;
    }
    // A broadside slide can carry the car through zero forward speed.
    // Brake first and only change drive direction once it actually stops.
    bool changing=in.reverse?p.gear>0:(in.throttle>0 && p.gear<0);
    bool opposing=pattern ? (p.gear*u<-.35f && in.throttle>0) :
                  (changing && motion>.35f) || (in.reverse && u>.35f) ||
                  (!in.reverse && in.throttle>0 && u<-.35f);
    if (!pattern && !wrecked && motion <= .35f) {
        if (in.reverse) p.gear = -1;
        else if (p.gear<0 && in.throttle>0) p.gear = 1;
    }
    p.brake = damp(p.brake,opposing?1.f:saturate(in.brake),26,dt);
    float throttle = (opposing || in.brake>.01f || in.handbrake || wrecked) ? 0 : saturate(!pattern && !in.rack && in.reverse ? 1 : in.throttle);
    p.throttle = damp(p.throttle,throttle,electric?(throttle>p.throttle?14:32):(throttle>p.throttle?9:23),dt);
    float requested = (in.rack?.552f:steeringLock(p,in.steer))*std::clamp(in.steer,-1.f,1.f);
    bool unwinding = std::abs(requested)<std::abs(p.steer) || requested*p.steer<0;
    if(in.centering>0 && requested==0)
        p.steer *= 1.f-saturate(in.centering);
    else {
        // Preserve the original centre crossing. Follow the driver's
        // opposite lock and unwind promptly once they lift the stick.
        float rate=unwinding?12:6.5f;
        if((unwinding?p.steer:requested)*p.lateral>0) {
            rate+=12*counterTravel(p);
            if(!unwinding) rate=std::min(rate,2.6f/std::max(.01f,std::abs(requested-p.steer)));
        }
        // A physical rim has its own travel time and steering ratio.
        // Do not impose the slow gamepad filter on a measured rack.
        p.steer=damp(p.steer,requested,in.rack?76.f:rate,dt);
    }

    int gear = std::max(p.gear,0);
    const float axleSpeed=.5f*(p.wheels[2].speed+p.wheels[3].speed);
    const float drivenSpeed=axleSpeed*radius;
    float wheelRPM = electric?std::abs(axleSpeed)*car.finalDrive*60.f/tau:p.gear?engineRPM(drivenSpeed,gear,car):0.f;
    const int request=std::clamp(in.shift,-1,1);
    const bool pressed=request && request!=previousShift_;
    previousShift_=request;
    if (!pattern && !electric && !wrecked && gear > 0 && shiftTime_ == 0) {
        int next = gear;
        if(!autoShift) {
            if(pressed && (setup_.transmission!=Transmission::clutch || p.clutch>=.72f)) {
                int candidate=std::clamp(gear+request,1,car.topGear());
                if(candidate>gear || engineRPM(drivenSpeed,candidate,car)<car.redline-120) next=candidate;
            }
        } else if (wheelRPM > car.shiftRPM && gear<car.topGear() && p.brake<.08f && engineRPM(u,gear,car)>car.shiftRPM-1080) ++next;
        else if (gear>1 && engineRPM(u,gear,car)<car.shiftRPM-4180 && engineRPM(u,gear-1,car)<car.shiftRPM-630) --next;
        if (next != gear) {
            p.gear = gear = next;
            shiftTime_ = car.shiftSeconds;
            wheelRPM = engineRPM(drivenSpeed,gear,car);
        }
    }
    float rpm = std::max(wheelRPM, 940 + p.throttle*2050);
    if(p.clutch>0 || !p.gear)
        rpm=std::lerp(rpm,940.f+p.throttle*(car.redline-940.f),p.gear?p.clutch:1.f);
    const bool empty=!electric && fuelL_<=0;
    if(wrecked || empty) p.rpm=0;
    else if(electric) p.rpm=wheelRPM;
    else p.rpm = damp(p.rpm,std::min(rpm,car.redline+100),shiftTime_>0?21:13,dt);
    // Rear axle torque with a progressive slip limiter and viscous coupling.
    float drive=car.torque(p.rpm)*p.throttle*car.gearRatio(gear)*car.finalDrive*(electric?.968f:.92f);
    if(electric) drive*=saturate(p.battery/lowCharge)*saturate((car.redline-wheelRPM)/550.f);
    drive*=p.gear?setup_.torque()*(1-p.clutch):0.f;
    float spin = std::max(0.f,(drivenSpeed-u)*std::copysign(1.f,drive)/std::max(speed,3.f));
    // A finite control bandwidth avoids alternating traction cuts at launch.
    driveLimiter_=damp(driveLimiter_,1.f/(1.f+130.f*square(std::max(0.f,spin-.085f))),52.f,dt);
    drive*=driveLimiter_*(1-damage.drive);
    const float coupling=std::clamp(7.5f*(p.wheels[2].speed-p.wheels[3].speed),-125.f,125.f)*setup_.lockRate(p.throttle);
    constexpr float reverseLimit=13.f;
    p.torqueCut=wrecked || empty || (electric && chargeKWh_<=0) || shiftTime_ > .03f ||
                wheelRPM > car.redline || (gear==0 && speed>reverseLimit);
    if(p.torqueCut) drive=0;
    // Taper reverse torque over the final 1 m/s. A hard cutoff alone
    // reapplies full torque every time drag pulls speed below the limit.
    else if(gear==0) drive*=smooth(reverseLimit-speed);

    constexpr float base = front+rear;
    p.tractionActive=p.stabilityActive=p.absActive=false;
    // The axle limiter above only sees the differential's mean speed.
    // Optional traction control also detects an unloaded inside wheel.
    if(aids_.traction && !in.handbrake && drive!=0) {
        const float sign=std::copysign(1.f,drive);
        const float fastest=std::max(sign*p.wheels[2].slipRatio,sign*p.wheels[3].slipRatio);
        float target=.60f*smooth((fastest-.075f)/.115f);
        tractionTrim_=damp(tractionTrim_,target,target>tractionTrim_?58:15,dt);
        drive*=1-tractionTrim_;
        p.tractionActive=tractionTrim_>.015f && p.throttle>.035f;
    } else tractionTrim_=0;
    float yawBrake=0;
    if(aids_.stability && !in.handbrake && !wrecked && u>8 && (r*rear-v)*r>0) {
        float rearSlip=std::atan2(std::abs(r*rear-v),u);
        float limit=9.80665f*car.grip*Track::grip(contact_.surface)*weatherGrip(water_,contact_.surface,motion)/u;
        float desired=std::clamp(u*std::tan(p.steer)/base,-limit,limit);
        float excess=(r-desired*.90f)*std::copysign(1.f,r);
        float intervention=smooth((rearSlip-degrees(3.5f))/degrees(4.f))*smooth(excess/.30f);
        const float untrimmed=drive;
        drive*=1-.48f*intervention;
        yawBrake=yawBrakeWeight*gravityLoad*intervention;
        // Report an actual axle cut. Residual pedal smoothing at the
        // end of a lift can leave a tiny non-zero drive request.
        p.stabilityActive=intervention>stabilityFeedback && std::abs(untrimmed-drive)>.5f;
    }
    // Fixed-ratio motor. A small usable-capacity buffer tapers regeneration
    // near a full pack. Lift-off braking fades at low speed and high sideslip.
    float regenLimit=0,regenLift=0;
    if(electric && !wrecked && !in.handbrake && u>1 && axleSpeed>0 && p.throttle<.08f) {
        float accept=saturate(float((car.batteryKWh-chargeKWh_)/.10));
        float roll=smooth((u-1)/4.f)*saturate(1-p.throttle/.08f);
        float motor=std::min(car.regenKW*1000.f/std::max(.1f,drivenSpeed),.32f*gravityLoad);
        regenLimit=.5f*motor*accept*roll*(1-damage.drive);
        float slide=std::abs(v-r*rear)/u;
        regenLift=std::min(regenLimit,.044f*gravityLoad*(1-smooth((slide-.045f)/.08f)));
    }
    return {drive,coupling,yawBrake,regenLift,regenLimit*radius,throttle==0};
}

void Vehicle::integrateBattery(const Axle& axle) {
    const auto& car=spec(model_);
    const float before=.5f*(last_.wheels[2].speed+last_.wheels[3].speed);
    const float after=.5f*(p_.wheels[2].speed+p_.wheels[3].speed);
    p_.rpm=std::min(20000.f,std::abs(after)*setup_.tune.finalDrive(car)*60.f/tau);
    // A single motor sees one net torque and the differential carrier
    // speed. Overlapping pedal transients cannot both draw and regenerate.
    const double shaftPower=(axle.drive-2*axle.regenTorque)*.5*(before+after);
    const double draw=std::max(0.,shaftPower)/.90;
    const double recovered=axle.regenTorque>0?std::clamp(-shaftPower,0.,1000.*car.regenKW)*.80:0.;
    const double kW=(draw-recovered)*.001+(p_.groundSpeed()>.35f?.35:0.);
    const double next=std::clamp(chargeKWh_-kW*dt/3600.,0.,double(car.batteryKWh));
    p_.powerKW=float((chargeKWh_-next)*3600./dt);
    chargeKWh_=next;
    p_.battery=float(chargeKWh_/car.batteryKWh);
}

void Vehicle::step(Controls in,AeroWake wake,const WaterLine* waterLine) {
    last_=p_;
    if(p_.tumble.active) {
        for(auto& w:p_.wheels) w.swept=0;
        return integrateTumble();
    }
    auto& p=p_;
    const auto& car=spec(model_);
    auto axle=actuate(in);
    const auto& damage=p.damage;
    const float vehicleMass=runningMass();
    const float gravityLoad=vehicleMass*9.80665f;
    const float u=p.speed,v=p.lateral,r=p.yawRate;
    const float speed=std::abs(u),motion=p.groundSpeed();
    V2 fwd=direction(p.heading),right=rightOf(fwd);
    const float trim=setup_.tune.aeroShift();
    const float frontFactor=damage.frontDownforceFactor(trim);
    const float aeroFactor=frontFactor+damage.rearDownforceFactor(trim);
    const float downforce=.5f*1.225f*car.downArea*u*u*(1-wake.downforceLoss)*aeroFactor*setup_.downforce();
    const float rolling=(.014f+.005f*water_)*gravityLoad +
                        (car.electric() || !p.gear?0.f:(1-p.throttle)*(1-p.clutch)*(.32f*speed*speed+9*speed));
    // Brake hydraulics and rotor heat capacity are independent of fuel.
    const float brakeForce=p.brake*car.weight()*car.brakeForce;
    float fx = 0, fy = 0, mz = 0, scrub = 0;
    std::array<float,4> loads;
    std::array<WheelHeat,4> heat;
    const auto ref=rideSurface(track_,contact_,p.position);
    const V2 slope=ref.gradient;
    const float upFactor=1.f/std::sqrt(1.f+simd_length_squared(slope));
    const V2 gradeForce=-gravityLoad*upFactor*slope;
    const float advance=simd_dot(fwd*u+right*v,contact_.road.forward);
    const float normalCorrection=(upFactor-1.f)*9.80665f+square(advance)*contact_.road.verticalCurve;

    // Preview specializes the same solve for scratch contacts. Only the
    // common motor torque may change during that pass.
    auto contactForce=[&](int i,Wheel& w,float& film,float& pressure,float regenOffer,auto preview) {
        bool ahead = i<2;
        float side = wheelOffset(i).x, along = wheelOffset(i).y;
        V2 here = p.position + along*fwd + side*right;
        Contact patch = track_.project(here,contact_.segment);
        w.surface = patch.surface;
        const float surface=rideInput(track_,patch,here,p.position,ref);
        w.deflation=damp(w.deflation,damage.punctured(i)?1.f:0.f,7.5f,dt);
        float collapse=Damage::flatRadiusLoss*w.deflation;
        float rollingRadius=radius-collapse;
        w.load = ride_.load(i,surface-collapse);
        float swept=waterLine && w.surface==Surface::asphalt && water_>0 && w.load>0?
                    waterLine->at(patch.road.distance,patch.offset):0.f;
        if constexpr(!preview) w.swept=swept;
        // The rubber has displaced free water. The aggregate itself
        // remains wet, and the tread still runs at its wet temperature.
        float wetGrip=weatherGrip(water_*(1.f-.22f*swept),w.surface,motion);
        float mu = Track::grip(w.surface)*wetGrip*damage.tireGripFactor(i,w.deflation);
        w.kPa=TireLife::pressure(float(setup_.cold(i)),carcassC_[i],w.deflation);
        mu*=WheelHeat::grip(w.tireC)*TireLife::grip(w.wear,w.kPa)*setup_.grip();
        if(w.surface==Surface::asphalt || w.surface==Surface::kerb)
            mu*=car.grip*Tread::friction(setup_.compound,water_,w.tireC);

        // Wheel-centre velocities and approximate Ackermann steering.
        const float angle=wheelSteer(p,i);
        w.steer=angle;
        float c=std::cos(angle), s=std::sin(angle);
        float wheelU = u-r*side, wheelV = v+r*along;
        float longitudinal = c*wheelU + s*wheelV;
        float lateral = c*wheelV - s*wheelU;
        float slipAngle = std::atan2(lateral,std::max(2.4f,std::abs(longitudinal)));
        bool paved=w.surface!=Surface::grass && w.surface!=Surface::gravel;
        // Use the material present when this part of the tread arrives.
        // Loose ground already has its own friction and rolling resistance.
        if(w.pickup>0 && paved) [[unlikely]] mu*=pickupGrip(w.pickup,water_);
        // The shader samples this same field in world space. Build and
        // drain a short-lived film at each patch to smooth puddle edges.
        // Lift depends on ground speed squared, even with a locked wheel.
        if(water_>0 && paved && w.load>0) {
            const float depth=ponding(here,water_)*roadFilm::standing(swept);
            film=damp(film,depth,depth>film?60.f:40.f,dt);
            const float ground2=square(wheelU)+square(wheelV);
            const float lift=smooth((ground2-square(8.f))/(square(50.f)-square(8.f)));
            mu*=1-.14f*film*lift;
        } else film=0;
        auto patchGrip=cornering(slipAngle,w.slipRatio,ahead,paved,paved?setup_.compound:Compound::road);
        const float staticLoad=Suspension::staticLoad(i,model_);
        float capacity=w.load*mu*loadFactor(w.load,staticLoad)*patchGrip.grip;
        if constexpr(!preview) w.friction=w.load>0?capacity/w.load:0;
        // Relaxation length for side force, with a bounded response at walking speed.
        float response = std::max(speed,9.f)/.28f;
        w.sideForce=w.load>0?damp(w.sideForce,capacity*patchGrip.lateral,response,dt):0;
        bool rearLock=in.handbrake && !ahead;
        float sideDemand=std::min(rearLock?capacity:.97f*capacity,std::abs(w.sideForce));
        float maxLong=std::sqrt(std::max(0.f,square(capacity)-square(sideDemand)));
        const float pedalBrake=setup_.tune.brakeShare(ahead)*brakeForce;
        float requestedBrake=pedalBrake;
        // Brake just the outside front to oppose excessive rotation. There is
        // no injected yaw torque and no change to steering or available grip.
        const bool stabilityBrake=i==(r>0?0:1) && axle.yawBrake>pedalBrake;
        if(stabilityBrake) requestedBrake=axle.yawBrake;
        // The motor replaces the first part of the requested rear braking
        // torque. Only a pedal lift can request more than the service brake.
        if(!ahead) requestedBrake=std::max(requestedBrake,axle.regenLift);
        // Base brake proportioning retains a dry-road pressure ceiling. It
        // cannot anticipate a wet patch. ABS uses the last measured slip to
        // cycle each caliper independently. Modulate gently just past
        // 10% slip. Vent at full rate before reaching the paved peak of
        // 14.5%. A small dead band prevents release / fill chatter.
        float service=std::min(requestedBrake,.92f*maxLong/wetGrip);
        if(aids_.abs && !rearLock && service>1 && std::abs(longitudinal)>2) {
            float lock=-w.slipRatio*std::copysign(1.f,longitudinal);
            if(lock>.100f) {
                float vent=2.f+22.f*saturate((lock-.100f)/.029f);
                pressure=std::max(0.f,pressure-vent*dt);
            } else if(lock<.095f) pressure=std::min(1.f,pressure+8.f*dt);
            service*=pressure;
            if constexpr(!preview) p.absActive|=pressure<.99f;
        } else pressure=1;
        // The driver's pedal may already cover the entire yaw request.
        // Count only added front pressure after grip and ABS limits.
        if constexpr(!preview) {
            if(stabilityBrake && service-pedalBrake*pressure>stabilityFeedback*yawBrakeWeight*gravityLoad)
                p.stabilityActive=true;
        }
        // Thermal fade only limits friction braking. The generator and
        // rolling resistance remain independent of pad temperature.
        float regenerative=ahead?0.f:regenOffer/rollingRadius;
        service-=WheelHeat::fade(w.brakeC)*((setup_.upgrades&brakeKit)?.48f:1.f)*std::max(0.f,service-regenerative);
        float resistance=service+rolling*(w.load/gravityLoad)+.14f*w.deflation*w.load;
        if(rearLock) resistance+=.55f*gravityLoad;
        if(patch.surface==Surface::gravel) resistance+=.075f*w.load;
        if(patch.surface==Surface::grass) resistance+=.037f*w.load;
        float applied=ahead?0.f:axle.drive*.5f+(i==2?-axle.coupling:axle.coupling);
        const float peakSlip=patch.surface==Surface::gravel?.24f:patch.surface==Surface::grass?.205f:.145f;
        auto solve=[&](float longitudinalCapacity) {
            return rollWheel(w.speed,longitudinal,applied,resistance*rollingRadius,longitudinalCapacity,
                             peakSlip,rollingRadius,car.wheelInertia,dt);
        };
        auto patchForce=solve(maxLong);
        if(!patchForce.angularSpeed && (rearLock || service>1) && capacity>0 && (lateral!=0 || w.sideForce!=0)) {
            // A stopped tread scrubs opposite the patch velocity. Resolve
            // the available longitudinal force again after this rotation.
            // The caliper may be too weak to keep the wheel stopped.
            // rollWheel softens friction near rest. Its locked force
            // divided by contact speed has this same finite limit.
            const auto rate=[&](float magnitude) {
                const float peak=std::max(magnitude,3.f*peakSlip);
                return (2.f-magnitude/peak)/peak;
            };
            const float sliding=std::hypot(longitudinal,lateral);
            // Preserve the low-speed contact solve while parking on a grade.
            const float blend=smooth((sliding-.16f)/.44f);
            const float scale=capacity*rate(sliding);
            patchForce=solve(std::lerp(maxLong,scale/rate(std::abs(longitudinal)),blend));
            w.sideForce=std::lerp(w.sideForce,-scale*lateral,blend);
        }
        if(!ahead && axle.regenTorque>0) {
            // Only the torque common to both rear wheels can feed the
            // generator. The calipers absorb the rest, including ABS pulses.
            float available=w.speed>0 && patchForce.angularSpeed>0?service*rollingRadius:0;
            axle.regenTorque=std::min(axle.regenTorque,available);
        }
        if constexpr(preview) return;
        loads[i]=w.load;
        float longForce=patchForce.force;
        w.speed=patchForce.angularSpeed;
        w.slipRatio=patchForce.slipRatio;
        float maxSide = std::sqrt(std::max(0.f,square(capacity)-square(longForce)));
        float sideForce = std::clamp(w.sideForce,-maxSide,maxSide);
        w.longitudinalForce=longForce;
        w.lateralForce=sideForce;
        float brakeNm=(service+(rearLock?.55f*gravityLoad:0.f))*rollingRadius;
        // Static friction can hold the disc without dissipating power.
        // On the tick that locks it, only count the torque actually used.
        if(!w.speed && brakeNm>0) {
            float stop=last_.wheels[i].speed*car.wheelInertia/dt+applied-longForce*rollingRadius;
            brakeNm*=saturate(std::abs(stop)/(resistance*rollingRadius));
        }
        const float treadSpeed=rollingRadius*w.speed;
        float slidingW=std::max(0.f,longForce*(treadSpeed-longitudinal)-sideForce*lateral);
        float rollingW=(.014f+.14f*w.deflation)*w.load*std::abs(treadSpeed);
        heat[i]={brakeNm,slidingW,rollingW};
        if((!paved || w.pickup>0) && w.load>0) [[unlikely]]
            sweepTread(w,last_.wheels[i].speed,longitudinal,lateral,rollingRadius,staticLoad,paved,water_);
        float x = c*longForce - s*sideForce, y = s*longForce + c*sideForce;
        fx += x;
        fy += y;
        mz += along*y - side*x;
        w.slip = saturate(patchGrip.scrub + 2.9f*std::max(0.f,std::abs(w.slipRatio)-.075f));
        scrub = std::max(scrub, w.slip*saturate(w.load/1400.f));
        w.angle = std::remainder(w.angle + dt*.5f*(w.speed+last_.wheels[i].speed),tau);
    };
    // The motor must supply the same torque to both rear wheels. With
    // fading pads the force itself depends on that split. Estimate the
    // common torque symmetrically on copies before integrating either
    // corner. If a wheel would lock, use friction alone for this tick.
    if(axle.regenTorque>0 && (p.wheels[2].brakeC>WheelHeat::fadeStart ||
                             p.wheels[3].brakeC>WheelHeat::fadeStart)) [[unlikely]] {
        const float offered=axle.regenTorque;
        for(int i=2;i<4;++i) {
            auto w=p.wheels[i];
            float film=treadWater_[i],pressure=brakePressure_[i];
            contactForce(i,w,film,pressure,offered,std::true_type{});
        }
    }
    for(int i=0;i<4;++i)
        contactForce(i,p.wheels[i],treadWater_[i],brakePressure_[i],axle.regenTorque,std::false_type{});
    if(car.electric() && !damage.wrecked()) integrateBattery(axle);
    if(!car.electric()) {
        float omega=.25f*(p.wheels[2].speed+p.wheels[3].speed+last_.wheels[2].speed+last_.wheels[3].speed);
        p.litresPerHour=float(fuelRate(car,axle.drive*omega/.92f,p.throttle,p.rpm));
        fuelL_=std::max(0.,fuelL_-p.litresPerHour*dt/3600.);
        p.fuelL=float(fuelL_);
    }
    ride_.payload=fuelDelta();
    ride_.step(loads,fx,fy,downforce,normalCorrection,frontFactor/aeroFactor);
    p.roll=ride_.roll;
    p.pitch=ride_.pitch;
    p.heave=ride_.heave;
    for(int i=0;i<4;++i) {
        p.wheels[i].lift=ride_.hubs[i].height;
        p.wheels[i].compression=ride_.travel(i);
        auto& w=p.wheels[i];
        float spin=.5f*(w.speed+last_.wheels[i].speed);
        heat[i].integrate(w.tireC,carcassC_[i],w.brakeC,car.mass,i<2,spin,
                          i<2?0.f:axle.regenTorque,motion,water_,w.load>0,dt,(setup_.upgrades&brakeKit)!=0);
        w.wear=saturate(w.wear+dt*TireLife::abrasion(heat[i].slidingW,heat[i].rollingW,
                                                     w.tireC,w.kPa,water_)*Tread::wearRate(setup_.compound,water_));
        // The shared motor torque is only final after both rears have
        // been solved. Match the friction term used by the thermal model.
        p.brakes[i]=BrakeContact::measure(brakePressure_[i],heat[i].brakeNm-(i<2?0.f:axle.regenTorque));
    }
    const float loose=.25f*(p.wheels[0].pickup+p.wheels[1].pickup+p.wheels[2].pickup+p.wheels[3].pickup);
    const float wet=water_;
    p.dirt=saturate(p.dirt+dt*motion*((.0032f+.0022f*wet)*loose*(1-p.dirt)-.00013f*wet*p.dirt));
    fx-=.5f*1.225f*(car.dragArea*setup_.drag()+damage.extraDragArea())*u*speed*(1-wake.dragLoss);
    fx+=simd_dot(gradeForce,fwd);
    fy+=simd_dot(gradeForce,right);
    p.slip = damp(p.slip, scrub*saturate(motion*.15f), 18, dt);
    p.longitudinalG = damp(p.longitudinalG,fx/gravityLoad,14,dt);
    p.lateralG = damp(p.lateralG,fy/gravityLoad,14,dt);
    // Apply the impulse once in the old body frame. Rotate its result
    // into the new frame exactly. A first-order yaw cross term injects
    // kinetic energy at large yaw rates, most noticeably during a spin.
    p.yawRate += (mz/yawInertia()-.19f*r)*dt;
    float rotation=.5f*(p.yawRate+r)*dt;
    float c=std::cos(rotation), s=std::sin(rotation);
    float along=u+fx/vehicleMass*dt, across=v+fy/vehicleMass*dt;
    p.speed = c*along+s*across;
    p.lateral = c*across-s*along;
    // A car sliding sideways still has momentum even as its longitudinal
    // speed crosses zero. Only damp the final settling motion at rest.
    if (motion < 1 && axle.idle) {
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
    if(p.strike.active()) p.strike.age=std::min(Impact::lifetime,p.strike.age+dt);
    contact_ = track_.project(p.position,contact_.segment);
    resolveWall();
    groundFrame();
}

void Vehicle::resolveWall(ContactPass pass) {
    auto& p=p_;
    const V2 fwd=direction(p.heading),right=rightOf(fwd);
    // Reject cars away from the barrier before visiting nearby wall spans.
    // The visible wall joins adjacent cross-sections at their own offsets.
    // Its normal can differ substantially from that of the road centerline.
    constexpr float bodyLength=2.24f,bodyWidth=1.f;
    const auto& road=contact_.road;
    float sign=std::copysign(1.f,contact_.offset);
    V2 across=rightOf(road.forward);
    auto extent=[&](V2 n) {
        return bodyLength*std::abs(simd_dot(fwd,n))+bodyWidth*std::abs(simd_dot(right,n));
    };
    if(std::abs(contact_.offset)+extent(across)+.7f<=road.boundary(sign)) return;
    auto stations=track_.stations();
    int count=int(stations.size());
    auto point=[&](int i) {
        auto& s=stations[(i+count)%count];
        return s.at(sign*s.boundary(sign));
    };
    // On an inner hairpin a wall span can be much shorter than the
    // matching centerline span. Allow for both sides of the start seam.
    const int reach=std::abs(road.curvature)>.035f?7:3;
    struct WallHit { V2 normal;float depth; };
    auto barrier=[&]() {
        V2 normal{};
        float penetration=0;
        V2 a=point(contact_.segment-reach);
        for(int j=-reach;j<=reach;++j) {
            auto b=point(contact_.segment+j+1);
            V2 edge=b-a,relative=p.position-a;
            float length=simd_length(edge);
            a=b;
            if(length<1.e-4f) continue;
            V2 tangent=edge/length,n=rightOf(tangent)*sign;
            float df=simd_dot(fwd,n),dr=simd_dot(right,n);
            auto corner=fwd*std::copysign(bodyLength,df)+right*std::copysign(bodyWidth,dr);
            float depth=simd_dot(relative+corner,n);
            if(depth<=penetration) continue;

            // Clip the support point to the finite segment. If its projection
            // lies beyond an end, intersect the perpendicular from that end
            // with the car's two pairs of faces instead of extending the wall.
            float along=simd_dot(relative+corner,tangent);
            if(along<0 || along>length) {
                auto base=along<0?-relative:edge-relative;
                if(std::abs(simd_dot(base,tangent))>extent(tangent)) continue;
                auto farFace=[&](V2 axis,float projection,float half) {
                    float distance=half-std::copysign(1.f,projection)*simd_dot(base,axis);
                    return distance/std::max(.000001f,std::abs(projection));
                };
                depth=std::min(farFace(fwd,df,bodyLength),farFace(right,dr,bodyWidth));
                if(depth<=penetration) continue;
            }
            normal=n;
            penetration=depth;
        }
        return WallHit{normal,penetration};
    };
    auto [normal,penetration]=barrier();
    if (penetration>0) {
        p.position-=(penetration+.002f)*normal;
        // A tight bend can touch a second span at the same corner.
        auto follow=barrier();
        if(follow.depth>0) p.position-=(follow.depth+.002f)*follow.normal;
        if(pass==ContactPass::separate) {
            contact_=track_.project(p.position,contact_.segment);
            return;
        }
        // Blend into the middle of the contacting face on a parallel
        // scrape. Use the wall span normal in world space and a beam
        // height measured from the local road plane.
        auto support=[](float k) {return std::clamp(k/.27f,-1.f,1.f);};
        float along=halfLength*support(simd_dot(fwd,normal));
        float lateralArm=halfWidth*support(simd_dot(right,normal));
        contact_=track_.project(p.position,contact_.segment);
        groundFrame();
        collision::Hull hull(p);
        auto arm=lateralArm*hull.axis[0]-.083f*hull.axis[1]-along*hull.axis[2];
        collision::ContactBody body(hull,hull.origin+arm,p,ride_,runningMass(),yawInertia());
        auto impact=collision::wall(body,xz(normal));
        if(impact.closing>.65f && impact.closing/12.f>p.impact) {
            p.impact=saturate(impact.closing/12.f);
            p.impactPan=std::clamp(simd_dot(right,normal),-1.f,1.f);
        }
        if(impact.closing>0) {
            body.apply(-impact.impulse,p,ride_,6.f);
            // Restore non-penetration if travel stops or a yaw limiter
            // absorbed part of the contact's angular response.
            collision::ContactBody result(hull,hull.origin+arm,p,ride_,runningMass(),yawInertia());
            auto n=xz(normal);
            float blocked=std::max(0.f,simd_dot(result.atPoint(),n));
            float a=simd_dot(n,body.forward),b=simd_dot(n,body.side);
            // The bumper may rebound while the footprint is still sliding
            // into a vertical barrier. Constrain both, including on banks.
            V2 swept=fwd*p.speed+right*p.lateral+rightOf(horizontal(arm))*p.yawRate;
            float footprint=simd_dot(swept,normal);
            float horizontalRate=simd_dot(a*fwd+b*right,normal);
            float correction=std::max(blocked/std::max(.5f,a*a+b*b),
                                      footprint/std::max(.5f,horizontalRate));
            p.speed-=a*correction;
            p.lateral-=b*correction;
            strike(impact.normal/runningMass()+correction,normal,horizontal(arm));
        }
    }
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
    targetSpeed*=pace*std::sqrt(weatherGrip(water_,Surface::asphalt,std::max(u,targetSpeed)));
    V2 rel = track_.at(dist+7+u*.63f).at(line)-p_.position;
    float k = 2*simd_dot(rel,rightOf(direction(p_.heading)))/std::max(1.f,simd_length_squared(rel));
    float yawError = k*u-p_.yawRate;
    float angle=std::atan((front+rear)*k)+.11f*yawError;
    float steer=angle/steeringLock(p_,angle);
    return {saturate((targetSpeed-u)*.65f),saturate((u-targetSpeed)*.34f),std::clamp(steer,-1.f,1.f)};
}
}
