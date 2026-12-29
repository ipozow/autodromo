#include "Check.hpp"
#include "sim/LapRun.hpp"
#include "sim/Tire.hpp"
#include "sim/SteeringInput.hpp"
#include "sim/RoadFilm.h"
#include "sim/RideSurface.hpp"
#include <array>
#include <cstdio>
#include <string_view>

using namespace autodromo;
namespace {
constexpr unsigned hz=FixedClock::hz;
constexpr std::array conditions{Weather::dry,Weather::rain,Weather::storm};

void checkForces(const Vehicle& car) {
    const auto& p=car.state();
    for(const auto& w:p.wheels) {
        CHECK(w.tireC>=0 && w.tireC<=300 && w.brakeC>=0 && w.brakeC<=1500);
        CHECK(w.deflation>=0 && w.deflation<=1);
        CHECK(w.pickup>=0 && w.pickup<=1);
        const auto speed=car.previous().groundSpeed();
        float mu=Track::grip(w.surface)*Vehicle::weatherGrip(car.weather(),w.surface,speed);
        if(w.surface==Surface::asphalt || w.surface==Surface::kerb) mu*=spec(car.model()).grip;
        CHECK(std::hypot(w.longitudinalForce,w.lateralForce)<=w.load*mu+.01f);
    }
}

void surveyedRide(const Track& track) {
    CHECK(track.elevated());
    // Cross every strip boundary from two sides. Check the banked height
    // to 0.1 mm and the finite-difference longitudinal slope to 2 mrad.
    const auto stations=track.stations();
    for(int i=0;i<int(stations.size());++i) {
        const auto& st=stations[i];
        auto surface=[&](V2 q){return rideSurface(track,track.project(q,i),q);};
        for(float x:{-st.width,0.f,st.width}) {
            const V2 q=st.at(x),d=.02f*st.forward;
            const auto a=surface(q-d),b=surface(q),c=surface(q+d);
            CHECK(std::abs(b.height-(double(st.height)+x*st.bank))<.0001);
            CHECK(std::abs((c.height-a.height)/.04-simd_dot(b.gradient,st.forward))<.002);
            CHECK(std::abs(c.height-2*b.height+a.height)<.00005);
            CHECK(simd_length(c.gradient-2*b.gradient+a.gradient)<.00005f);
        }
    }

    // Fixed analog inputs at The Dipper and the Bus Stop. Include a
    // lift, light braking and a transition to trail braking.
    auto lateral=[](const Pose& p) {
        float total=0;
        for(const auto& w:p.wheels)
            total+=w.longitudinalForce*std::sin(w.steer)+w.lateralForce*std::cos(w.steer);
        return total;
    };
    float peakLoadStep=0,peakForceStep=0;
    const bool spa=track.spa();
    for(auto model:cars) for(auto weather:{Weather::dry,Weather::rain})
        for(float offset:{-1.f,0.f,1.f}) for(int mode:{0,1,2}) {
            Vehicle car(track,model);
            car.setWeather(weather);
            car.reset(spa?6632.f:3454.f,offset);
            const auto& p=car.state();
            const float entry=spa?31.f:33.f;
            for(unsigned j=0;j<5*hz && p.kmh()<entry;++j) car.step({.45f,0,spa?-.25f:-.10f});
            CHECK(p.kmh()>=entry);
            for(unsigned j=0;j<432;++j) {
                Controls input{0,0,spa?-.53f:-.29f};
                if(mode==1) input.brake=.11f;
                if(mode==2) {
                    if(j<170) input.throttle=.14f;
                    else input.brake=.26f;
                }
                car.step(input);
                const auto& prev=car.previous();
                CHECK(!p.impact && !p.strike.peakDeltaV);
                for(int i=0;i<4;++i) {
                    const auto& w=p.wheels[i];
                    CHECK(w.surface==Surface::asphalt && w.load>0);
                    const float d=std::abs(w.load-prev.wheels[i].load);
                    CHECK(d<.10f*Suspension::staticLoad(i,model));
                    peakLoadStep=std::max(peakLoadStep,d);
                }
                const float step=std::abs(lateral(p)-lateral(prev))/spec(model).weight();
                CHECK(step<.04f);
                peakForceStep=std::max(peakForceStep,step);
            }
        }
    std::printf("%s | cornering peak step %.1f N per tire, %.4f g lateral\n",track.name(),peakLoadStep,peakForceStep);
}

void kerbUnload(const Track& panorama) {
    // A true lift must still interrupt all tire forces. Brake while
    // reversing the steering command to return across the same kerb.
    for(int side:{-1,1}) {
        Vehicle car(panorama,Car::filo);
        car.reset(4130,side*(panorama.at(4130).width-1.4f));
        SteeringInput keys;
        const auto& p=car.state();
        for(unsigned j=0;j<10*hz && p.kmh()<55;++j) car.step(keys.apply({},{0,true},p));
        CHECK(p.kmh()>=55 && !p.impact);
        bool touched=false;
        std::array<unsigned,4> airborne{};
        unsigned longest=0;
        for(unsigned j=1;j<=3*hz;++j) {
            int steering=j<=86?side:j<=208?-side:0;
            car.step(keys.apply({},{steering,false,j>126 && j<226},p));
            CHECK(!p.strike.peakDeltaV);
            for(int i=0;i<4;++i) {
                const auto& w=p.wheels[i];
                touched|=w.surface==Surface::kerb;
                if(w.load>0) airborne[i]=0;
                else {
                    CHECK(touched && !w.load && !w.longitudinalForce && !w.lateralForce && !w.sideForce);
                    longest=std::max(longest,++airborne[i]);
                }
            }
        }
        CHECK(longest>=hz/10 && p.kmh()>35);
        for(const auto& w:p.wheels) CHECK(w.surface==Surface::asphalt && w.load>0);
    }
}

void accelerate(Vehicle& car,float kmh) {
    for(unsigned i=0;i<12*hz && car.state().kmh()<kmh;++i) car.step({1});
    CHECK(car.state().impact==0 && car.state().kmh()>=kmh);
}

void brakeOutputs(const Track& track) {
    static_assert(sizeof(BrakeContact)==2);
    for(auto model:cars) for(bool reverse:{false,true}) {
        const auto& design=spec(model);
        Vehicle v(track,model);
        v.setWeather(Weather::storm);
        v.setAids({.abs=true});
        v.reset(reverse?60:-54);
        if(reverse) {
            for(unsigned i=0;i<5*hz && v.state().kmh()<40;++i) v.step({.reverse=true});
            CHECK(v.state().speed< -11);
        } else accelerate(v,90);
        bool intervened=false,locked=false;
        float maxRear=0;
        for(unsigned tick=0;tick<5*hz;++tick) {
            bool hand=!reverse && tick>=hz/4 && tick<hz/2;
            v.step({.brake=1,.handbrake=hand});
            const auto& p=v.state();
            auto mid=v.sample(.5f);
            bool any=false;
            for(int i=0;i<4;++i) {
                auto b=p.brakes[i],prior=v.previous().brakes[i];
                CHECK(b.measured() && b.reduction()>=0 && b.reduction()<=1);
                CHECK(mid.brakes[i].release==b.release && mid.absActive==p.absActive);
                if(prior.pad && b.pad)
                    CHECK(std::abs(mid.brakes[i].pad-.5f*(prior.pad+b.pad))<=.5f);
                else CHECK(mid.brakes[i].pad==b.pad);
                any|=b.release!=0;
                CHECK(b.frictionNm()<=(i<2?3100:6300));
                const auto& w=p.wheels[i];
                const auto& old=v.previous().wheels[i];
                // The observation should reproduce the actual change in
                // rotor heat to within half a torque step and 40 µK for
                // rounding and the unobserved hub temperature.
                float spin=.5f*(w.speed+old.speed),rotor=old.brakeC,tread=22,hub=22;
                WheelHeat{b.frictionNm(),0,0}.integrate(tread,hub,rotor,design.mass,i<2,spin,0,
                    v.previous().groundSpeed(),wetness(v.weather()),w.load>0,1.f/hz);
                float error=.45f*BrakeContact::padStep*std::abs(spin)/(hz*design.mass*(i<2?3.27f:2.49f));
                CHECK(std::abs(rotor-w.brakeC)<error+.00004f);
                if(hand && i>=2) {
                    CHECK(!b.release);
                    maxRear=std::max(maxRear,b.frictionNm());
                    locked|=w.speed==0;
                }
            }
            CHECK(any==p.absActive);
            intervened|=any;
        }
        CHECK(intervened && !v.state().impact && !v.state().speed && !v.state().absActive);
        if(!reverse) CHECK(locked && maxRear>.54f*design.weight()*Vehicle::radius);
        v.recover(0);
        for(auto b:v.state().brakes) CHECK(b.measured() && !b.release && !b.pad);
    }
}

void regenerativeFade(const Track& track) {
    Vehicle launch(track,Car::arco);
    launch.reset(-54);
    accelerate(launch,100);
    // Repeated stops do not heat both rear rotors this far on the Arco E.
    // Preheat only this mutable test car, without a public temperature setter.
    auto& wheels=const_cast<Pose&>(launch.state()).wheels;
    wheels[2].brakeC=wheels[3].brakeC=800;
    for(bool abs:{false,true}) {
        launch.setAids({.abs=abs});
        Vehicle left=launch,right=launch;
        for(unsigned i=0;i<hz/2;++i) {
            left.step({0,1,-.6f});
            right.step({0,1,.6f});
            const auto& l=left.state();
            const auto& r=right.state();
            CHECK(!l.impact && !r.impact);
            CHECK(std::abs(l.kmh()-r.kmh())<.001f);
            CHECK(std::abs(l.yawRate+r.yawRate)<.0001f);
            CHECK(std::abs(l.powerKW-r.powerKW)<.01f);
            for(int j:{2,3}) {
                const auto& a=l.wheels[j];
                const auto& b=r.wheels[5-j];
                CHECK(std::abs(a.longitudinalForce-b.longitudinalForce)<.1f);
                CHECK(std::abs(a.brakeC-b.brakeC)<.01f);
            }
        }
        CHECK(left.state().powerKW< -30 && right.state().powerKW< -30);
        CHECK(left.state().wheels[2].brakeC>780 && right.state().wheels[3].brakeC>780);
    }
}

void reverseLimiter(const Track& track) {
    for(auto model:cars) for(auto weather:conditions) for(bool gravel:{false,true}) {
        Vehicle car(track,model);
        car.setWeather(weather);
        car.reset(60,gravel?-10.2f:0.f);
        // The loose gravel shoulder needs a longer run to reach the governor.
        unsigned settle=(gravel?11:5)*hz;
        for(unsigned i=0;i<settle+2*hz;++i) {
            car.step({.reverse=true});
            const auto& p=car.state();
            CHECK(!p.impact && p.gear==-1);
            if(i<settle) continue;
            CHECK(car.contact().surface==(gravel?Surface::gravel:Surface::asphalt));
            CHECK(!p.torqueCut && p.speed< -12.5f && p.speed> -13.f);
            CHECK(std::abs(p.speed-car.previous().speed)<.0001f);
            if(spec(model).electric()) {
                CHECK(p.powerKW>0 && p.powerKW<30);
                CHECK(std::abs(p.powerKW-car.previous().powerKW)<.1f);
            }
        }
    }
}

void electric(const Track& track) {
    constexpr auto& motor=spec(Car::arco);
    static_assert(motor.electric() && !spec(Car::filo).electric());
    static_assert(motor.torque(0)>0 && motor.torque(0)==motor.torque(4000));
    static_assert(motor.torque(11000)<motor.torque(6000));
    static_assert(motor.peakKW()>300 && motor.peakKW()<400);
    Vehicle ev(track,Car::arco);
    CHECK(ev.state().battery==1 && ev.state().rpm==0 && !ev.state().powerKW);
    double energy=0;
    float peak=0,recovered=0;
    auto tick=[&](Controls command) {
        ev.step(command);
        const auto& p=ev.state();
        CHECK(p.battery>=0 && p.battery<=1 && p.impact==0);
        CHECK(p.gear==1 && !p.torqueCut);
        // The fixed reduction tracks the actual differential carrier, even
        // when the brakes slow the wheels faster than the chassis.
        float axle=.5f*(p.wheels[2].speed+p.wheels[3].speed);
        CHECK(std::abs(p.rpm-std::abs(axle)*motor.finalDrive*60/tau)<.01f);
        CHECK(p.powerKW>=-motor.regenKW);
        energy+=p.powerKW/(3600.*hz);
        peak=std::max(peak,p.powerKW);
        recovered=std::max(recovered,-p.powerKW);
        CHECK(std::abs((1.-p.battery)*motor.batteryKWh-energy)<.00001);
        checkForces(ev);
    };
    for(unsigned i=0;i<8*hz && ev.state().kmh()<100;++i) tick({1});
    CHECK(ev.state().kmh()>=100 && peak>220);
    double kinetic=.5*motor.mass*square(ev.state().speed)/3.6e6;
    CHECK(energy>kinetic && energy<2*kinetic);
    double spent=energy;
    for(unsigned i=0;i<hz/2;++i) tick({});
    CHECK(ev.state().powerKW<0 && ev.state().kmh()<100);
    // Regenerative lift-off dissipates no friction energy in the rear discs.
    for(auto& w:ev.state().wheels) CHECK(std::abs(w.brakeC-22.f)<.05f);
    for(unsigned i=0;i<6*hz && ev.state().speed>0;++i) tick({0,1});
    CHECK(ev.state().wheels[0].brakeC>48 && ev.state().wheels[2].brakeC<30);
    CHECK(!ev.state().rpm && !ev.state().speed && recovered>40);
    CHECK(energy<spent && spent-energy<kinetic);
    auto stopped=ev.state().battery;
    for(unsigned i=0;i<hz;++i) tick({0,1});
    CHECK(ev.state().battery==stopped && ev.state().powerKW==0);
    ev.recover(-50);
    CHECK(ev.state().battery==stopped && ev.previous().battery==stopped);
    for(unsigned i=0;i<hz;++i) ev.step({.reverse=true});
    CHECK(ev.state().gear==-1 && ev.state().speed< -2 && ev.state().powerKW>0);
    CHECK(ev.state().battery<stopped);
    ev.reset();
    CHECK(ev.state().battery==1 && ev.state().gear==1 && !ev.state().rpm);
    std::printf("Arco E | 0-100 %.3f kWh | recovered %.3f kWh | peak %.1f / -%.1f kW\n",
                spent,spent-energy,peak,recovered);
}

// Compare actual mechanics. Aid indicators cannot witness their own effect.
bool sameResponse(const Pose& a,const Pose& b) {
    if(!simd_equal(a.position,b.position) || a.heading!=b.heading || a.steer!=b.steer ||
       a.speed!=b.speed || a.lateral!=b.lateral || a.yawRate!=b.yawRate ||
       a.battery!=b.battery || a.powerKW!=b.powerKW || a.damage!=b.damage) return false;
    for(unsigned i=0;i<4;++i) {
        auto& x=a.wheels[i];
        auto& y=b.wheels[i];
        if(x.speed!=y.speed || x.load!=y.load || x.steer!=y.steer || x.slipRatio!=y.slipRatio ||
           x.longitudinalForce!=y.longitudinalForce || x.lateralForce!=y.lateralForce ||
           x.tireC!=y.tireC || x.brakeC!=y.brakeC || x.deflation!=y.deflation || x.pickup!=y.pickup) return false;
    }
    return true;
}

void checkIndicators(const Vehicle& before,Controls input,const Pose& after) {
    // Replay the exact same 1/240 s from the same state and remove only
    // the aid being reported. Each light must correspond to a real change.
    auto compare=[&](bool DrivingAids::* feature) {
        auto enabled=before.aids();
        CHECK(enabled.*feature);
        enabled.*feature=false;
        Vehicle alternate=before;
        alternate.setAids(enabled);
        alternate.step(input);
        CHECK(after.steer==alternate.state().steer);
        CHECK(!sameResponse(after,alternate.state()));
    };
    if(after.tractionActive) compare(&DrivingAids::traction);
    if(after.stabilityActive) compare(&DrivingAids::stability);
    if(after.absActive) compare(&DrivingAids::abs);
}

void stepAndCheckAids(Vehicle& car,Controls input) {
    Vehicle before=car;
    car.step(input);
    checkIndicators(before,input,car.state());
}

struct Stop {
    unsigned ticks{},traction{},abs{};
    double distance{};
    float spin{},lock{};
};
Stop stop(const Track& track,Car model,Weather weather,DrivingAids aids) {
    Vehicle car(track,model);
    car.setAids(aids);
    car.setWeather(weather);
    car.reset(-54);
    CHECK(car.weather()==weather && car.aids()==aids);
    Stop result;
    while(result.ticks<9*hz && car.state().kmh()<80) {
        stepAndCheckAids(car,{1});
        checkForces(car);
        const auto& p=car.state();
        CHECK(!p.absActive && !p.stabilityActive && p.impact==0);
        result.spin=std::max(result.spin,p.wheels[2].slipRatio);
        result.traction+=p.tractionActive;
        ++result.ticks;
    }
    CHECK(car.state().kmh()>=80 && car.state().kmh()<80.2f);
    for(unsigned i=0;i<7*hz && car.state().speed>0;++i) {
        stepAndCheckAids(car,{0,1});
        checkForces(car);
        const auto& p=car.state();
        CHECK(!p.stabilityActive && p.impact==0);
        result.distance+=simd_distance(p.position,car.previous().position);
        result.abs+=p.absActive;
        for(const auto& w:p.wheels) {
            CHECK(w.surface==Surface::asphalt);
            if(p.speed>3) result.lock=std::max(result.lock,-w.slipRatio);
        }
    }
    CHECK(car.state().speed==0);
    return result;
}

void weatherAndBrakes(const Track& track) {
    for(auto surface:{Surface::asphalt,Surface::kerb,Surface::runoff,Surface::grass,Surface::gravel}) {
        float rain=Vehicle::weatherGrip(Weather::rain,surface,40);
        float storm=Vehicle::weatherGrip(Weather::storm,surface,40);
        CHECK(Vehicle::weatherGrip(Weather::dry,surface,40)==1);
        CHECK(1>rain && rain>storm && storm>0);
        CHECK(storm<Vehicle::weatherGrip(Weather::storm,surface,10));
        CHECK(storm==Vehicle::weatherGrip(Weather::storm,surface,-40));
    }
    CHECK(Vehicle::weatherGrip(Weather::rain,Surface::kerb,18)
         <Vehicle::weatherGrip(Weather::rain,Surface::asphalt,18));
    for(auto model:cars) {
        Stop previous{};
        for(auto weather:conditions) {
            auto manual=stop(track,model,weather,{});
            auto abs=stop(track,model,weather,{.abs=true});
            auto traction=stop(track,model,weather,{.traction=true});
            CHECK(!manual.abs && !manual.traction && !traction.abs && !abs.traction);
            CHECK(manual.distance>previous.distance && manual.ticks>previous.ticks);
            CHECK(traction.traction && traction.ticks>=manual.ticks && traction.spin<manual.spin);
            CHECK(abs.ticks==manual.ticks && abs.abs && abs.lock<.20f);
            if(weather!=Weather::dry) CHECK(manual.lock>.90f);
            if(weather==Weather::dry) CHECK(abs.distance>=manual.distance);
            if(weather==Weather::storm) CHECK(abs.distance<manual.distance);
            std::printf("%-9s | wetness %.2f | 80-0 km/h %.2f m | ABS %.2f m\n",
                        spec(model).name,wetness(weather),manual.distance,abs.distance);
            previous=manual;
        }
    }
}

void lockedSteering(const Track& track) {
    for(auto model:cars) for(auto weather:conditions) {
        Vehicle run(track,model);
        run.setWeather(weather);
        run.reset(-54);
        accelerate(run,80);
        for(bool abs:{false,true}) {
            Vehicle entry=run;
            entry.setAids({.abs=abs});
            // On a damp road the brakes need longer to stop both front wheels.
            for(unsigned i=0;i<(weather==Weather::rain?hz:hz/2);++i) entry.step({0,1});
            const bool locked=!abs && weather!=Weather::dry;
            for(float sign:{-1.f,1.f}) for(bool lift:{false,true}) {
                Vehicle car=entry;
                for(unsigned tick=0;tick<2*hz/5;++tick) {
                    car.step({.brake=lift?0.f:1.f,.steer=sign});
                    checkForces(car);
                    const auto& p=car.state();
                    const auto& a=car.previous();
                    CHECK(!p.impact && p.kmh()>20);
                    for(int i=0;i<4;++i) {
                        auto& wheel=p.wheels[i];
                        if(i<2) {
                            CHECK(wheel.speed>=0);
                            if(!lift || tick>=hz/12) CHECK((wheel.speed==0)==(locked && !lift));
                        }
                        if(wheel.speed || wheel.load<1) continue;
                        // A locked contact resists motion in both directions
                        // at the tire, independent of the steering angle.
                        auto arm=Vehicle::wheelOffset(i);
                        float u=a.speed-a.yawRate*arm.x,v=a.lateral+a.yawRate*arm.y;
                        float c=std::cos(wheel.steer),s=std::sin(wheel.steer);
                        float vx=c*u+s*v,vy=c*v-s*u;
                        float fx=wheel.longitudinalForce,fy=wheel.lateralForce;
                        float dissipation=-(vx*fx+vy*fy);
                        CHECK(dissipation>0 && std::abs(vx*fy-vy*fx)<.001f*dissipation);
                    }
                }
                const auto& p=car.state();
                CHECK(sign*p.steer>.1f);
                if(locked && !lift) CHECK(std::abs(p.yawRate)<.01f);
                else CHECK(sign*p.yawRate>.3f);
            }
        }
    }
}

// At peak slip the force norm equals the combined capacity. Compare to
// the same tire on clean asphalt at the current load and uniform rainfall.
float rearForceRatio(const Vehicle& car,int j) {
    const auto& a=car.previous();
    const auto& w=car.state().wheels[j];
    CHECK(j>=2 && w.surface==Surface::asphalt && w.load>0 && std::abs(w.slipRatio)>=.15f);
    auto shift=Vehicle::wheelOffset(j);
    float u=a.speed-a.yawRate*shift.x,v=a.lateral+a.yawRate*shift.y;
    float angle=std::atan2(v,std::max(2.4f,std::abs(u)));
    auto patch=cornering(angle,a.wheels[j].slipRatio,false,true);
    float mu=Vehicle::weatherGrip(car.weather(),w.surface,a.groundSpeed())*
             Track::grip(w.surface)*spec(car.model()).grip;
    float cap=w.load*mu*loadFactor(w.load,Suspension::staticLoad(j,car.model()))*patch.grip;
    return std::hypot(w.longitudinalForce,w.lateralForce)/cap;
}

// Return across runoff and kerbs without using recovery. The clean
// side stays clean. A new event starts without material on either side.
void rejoin(Vehicle merge,int outer,int side) {
    float initial=merge.state().wheels[outer].pickup;
    bool kerb=false,returned=false;
    for(unsigned k=0;k<4*hz && !returned;++k) {
        merge.step({.36f,0,-.38f*side});
        const auto& q=merge.state();
        CHECK(!q.impact && q.wheels[outer^1].pickup==0);
        auto& w=q.wheels[outer];
        if(w.surface==Surface::kerb && w.pickup>0) kerb=true;
        returned=std::all_of(q.wheels.begin(),q.wheels.end(),[](auto& x){return x.surface==Surface::asphalt;});
        if(returned) CHECK(w.pickup>0 && w.pickup<initial);
    }
    CHECK(kerb && returned);

    merge.reset();
    for(auto& w:merge.state().wheels) CHECK(w.pickup==0);
}

// A stopped wheel slides on the same patch. The dirt that remains
// must reduce the actual peak force, even under the handbrake.
void lockDirtyWheel(Vehicle lock,int j) {
    int samples=0;
    for(unsigned k=0;k<3*hz && lock.state().kmh()<14;++k) lock.step({.72f});
    for(int k=0;k<34;++k) {
        lock.step({.handbrake=true});
        const auto& a=lock.previous().wheels[j];
        const auto& w=lock.state().wheels[j];
        if(a.speed || w.speed) continue;
        CHECK(w.pickup==a.pickup && w.pickup>.01f);
        float expected=pickupGrip(a.pickup,lock.weather())*WheelHeat::grip(a.tireC);
        CHECK(std::abs(rearForceRatio(lock,j)-expected)<.00001f && expected<.999f);
        ++samples;
    }
    CHECK(samples>5);
}

float retainedMaterial(const Track& track,Car model,int side,Weather weather) {
    // Both shoulders are loose just beyond the pit apron.
    const float start=track.spa()?1325.f:105.f;
    const Surface loose=track.spa()?Surface::grass:Surface::gravel;
    // Put just two wheels beyond the paved shoulder, then roll five metres.
    Vehicle car(track,model);
    car.setWeather(weather);
    car.reset(start,side*(track.at(start).width+2.35f));
    int outer=side>0?1:0;
    const auto& p=car.state();
    auto origin=p.position,nose=direction(p.heading);
    for(unsigned k=0;k<hz;++k) car.step({.brake=1});
    for(auto& w:p.wheels) CHECK(w.pickup==0);
    for(unsigned k=0;k<6*hz && simd_dot(p.position-origin,nose)<5;++k) {
        car.step({.88f});
        auto middle=car.sample(.43f);
        for(int i:{outer,outer+2}) {
            auto& w=p.wheels[i];
            auto& prev=car.previous().wheels[i];
            CHECK(w.surface==loose && w.pickup>=prev.pickup && w.pickup<=1);
            CHECK(p.wheels[i^1].pickup==0);
            CHECK(std::abs(middle.wheels[i].pickup-std::lerp(prev.pickup,w.pickup,.43f))<1e-6f);
        }
    }
    auto dirty=p.wheels;
    CHECK(!p.impact && simd_dot(p.position-origin,nose)>=5);
    CHECK(dirty[outer].pickup>.25f && dirty[outer+2].pickup>.25f);
    rejoin(car,outer,side);

    // Neither recovery nor parking should clean the tires.
    car.recover(start);
    for(unsigned k=0;k<=hz;++k) {
        if(k) car.step({.brake=1});
        for(int i=0;i<4;++i) {
            CHECK(p.wheels[i].pickup==dirty[i].pickup);
            CHECK(car.previous().wheels[i].pickup==dirty[i].pickup);
        }
    }
    if(weather==Weather::dry) lockDirtyWheel(car,outer+2);

    // The dirty side regains grip progressively. No sharp pull.
    float travel=0;
    for(unsigned k=0;k<9*hz && travel<40;++k) {
        car.step({.80f});
        travel+=simd_distance(p.position,car.previous().position);
        CHECK(!p.impact && std::abs(p.yawRate)<.01f);
        for(int i=0;i<4;++i) {
            auto& w=p.wheels[i];
            CHECK(w.surface==Surface::asphalt && w.pickup>=0 && w.pickup<=car.previous().wheels[i].pickup);
        }
        if(travel<1) CHECK(p.wheels[outer].pickup>.5f*dirty[outer].pickup);
        if(travel>=10) CHECK(p.wheels[outer].pickup<.2f*dirty[outer].pickup);
    }
    CHECK(travel>=40);
    for(auto& w:p.wheels) CHECK(w.pickup==0);
    return dirty[outer].pickup;
}

void looseTread(const Track& track) {
    CHECK(treadExposure(20,0,20,1,.1f)==2);
    CHECK(treadExposure(-20,0,-20,1,.1f)==2);
    CHECK(treadExposure(20,0,0,1,.1f)==0 && treadExposure(20,0,20,0,.1f)==0);
    CHECK(treadExposure(20,0,20,.25f,.1f)==1);
    const float spinning=treadExposure(0,0,20,1,.1f);
    CHECK(spinning>0 && spinning<2);
    for(auto model:{Car::filo,Car::arco}) for(int side:{-1,1}) {
        float previous=0;
        for(auto weather:conditions) {
            CHECK(pickupGrip(0,weather)==1 && pickupGrip(1,weather)>.95f && pickupGrip(1,weather)<1);
            CHECK(remainingPickup(1,weather,0)==1 && remainingPickup(1,weather,100)==0);
            float pickup=retainedMaterial(track,model,side,weather);
            CHECK(pickup>previous);
            previous=pickup;
        }
    }
}

void standingWater(const Track& track) {
    // Measure the change in available force while a driven wheel spins
    // or the handbrake locks it. No private state or artificial loads.
    for(auto weather:conditions) for(bool brake:{false,true}) {
        unsigned slow=0,deep=0,clear=0,split[2]{};
        for(float offset:{-2.f,0.f,2.f}) {
            Vehicle car(track,Car::filo);
            car.setWeather(weather);
            car.reset(-54,offset);
            bool braking=false;
            float previous[2]{};
            for(unsigned i=0;i<12*hz;++i) {
                if(car.state().kmh()>122) {
                    if(!brake) break;
                    braking=true;
                }
                if(braking && car.state().kmh()<100) break;
                car.step(braking?Controls{.handbrake=true}:Controls{1});
                const auto& p=car.state();
                const auto& a=car.previous();
                CHECK(!p.impact);
                if(braking!=brake) continue;
                auto f=direction(a.heading);
                float depth[2]{},loss[2]{};
                bool paired=true;
                for(int side=0;side<2;++side) {
                    int j=side+2;
                    auto& w=p.wheels[j];
                    CHECK(w.surface==Surface::asphalt && w.load>0);
                    if(std::abs(w.slipRatio)<.15f) {paired=false;previous[side]=0;continue;}
                    auto shift=Vehicle::wheelOffset(j);
                    V2 here=a.position+shift.y*f+shift.x*rightOf(f);
                    depth[side]=ponding(here,wetness(weather));
                    loss[side]=1-rearForceRatio(car,j);
                    CHECK(loss[side]>=-.00001f && loss[side]<=.14001f);
                    if(previous[side]) CHECK(std::abs(loss[side]-previous[side])<.006f);
                    previous[side]=loss[side];
                    if(a.kmh()<25) ++slow;
                    if(weather==Weather::dry || a.kmh()<25) CHECK(loss[side]<.0001f);
                    if(a.kmh()<90) {paired=false;continue;}
                    if(depth[side]>.85f && loss[side]>.006f) ++deep;
                    if(depth[side]<.08f && loss[side]<.003f) ++clear;
                }
                if(paired) for(int side=0;side<2;++side) {
                    if(depth[side]>.75f && depth[side^1]<.25f && loss[side]>loss[side^1]+.003f) ++split[side];
                }
            }
        }
        if(!brake) CHECK(slow>0);
        if(weather==Weather::storm || (brake && weather==Weather::rain)) CHECK(deep>10 && clear>10);
        if(weather==Weather::storm) CHECK(split[0] && split[1]);
    }
}


void stability(const Track& track) {
    for(auto model:cars) for(auto weather:conditions) for(float sign:{-1.f,1.f}) {
        Vehicle driver(track,model);
        driver.setWeather(weather);
        driver.reset(-54,-sign*4.85f);
        accelerate(driver,80);
        Vehicle aided=driver,guide=driver;
        aided.setAids({.stability=true});
        guide.setAids({.line=true});
        unsigned interventions=0;
        for(int tick=0;tick<300;++tick) {
            auto command=tick<180?Controls{1,0,sign}:Controls{};
            driver.step(command);
            guide.step(command);
            stepAndCheckAids(aided,command);
            checkForces(aided);
            auto& p=aided.state();
            CHECK(!p.tractionActive && !p.absActive && p.impact==0);
            interventions+=p.stabilityActive;
            // The suggested line is purely visual, including at the limit.
            CHECK(simd_distance(driver.state().position,guide.state().position)==0);
            CHECK(driver.state().yawRate==guide.state().yawRate);
            CHECK(!guide.state().stabilityActive);
        }
        auto slip=[](const Pose& p) {return std::abs(std::atan2(p.lateral,p.speed));};
        CHECK(interventions>0 && slip(aided.state())<.80f*slip(driver.state()));
        aided.step({.centering=1});
        CHECK(!aided.state().steer);
        // Intentional handbrake rotation takes priority over the aids.
        aided.setAids({.traction=true,.stability=true,.abs=true});
        for(unsigned i=0;i<hz/4;++i) {
            aided.step({.handbrake=true});
            CHECK(!aided.state().tractionActive && !aided.state().stabilityActive);
        }
        CHECK(!aided.state().wheels[2].speed && !aided.state().wheels[3].speed);
    }
}

void collision(const Track& track,Car model) {
    float previous=0;
    for(float speed:{5.f,12.f,48.f,88.f,120.f}) {
        Vehicle striker(track,model),target(track,model);
        striker.reset(-54);
        accelerate(striker,speed);
        // Place a stationary chassis in contact with the nose, preserving
        // the generated car's speed, wheel motion and suspension state.
        target.reset(striker.contact().road.distance+4.35f,striker.contact().offset);
        CHECK(striker.resolveContact(target));
        auto a=striker.state().damage,b=target.state().damage;
        CHECK(target.state().speed>0 && striker.state().speed<speed/3.6f);
        if(speed==5) {
            CHECK(!a.peak() && !b.peak());
            continue;
        }
        CHECK(a.front>previous && a.front>a.rear && b.rear>b.front);
        previous=a.front;
        if(speed==12) CHECK(a.front<.10f && !a.drive && !b.drive);
        if(speed==48) CHECK(a.drive>0 && !a.punctured(0) && !a.punctured(1));
        if(speed==88) {
            CHECK(a.punctured(0) && a.punctured(1) && !a.punctured(2) && !a.punctured(3));
            CHECK(b.punctured(2) && b.punctured(3) && !b.punctured(0) && !b.punctured(1));
        }
        CHECK(a.wrecked()==(speed==120) && b.wrecked()==(speed==120));
        float charge=striker.state().battery;
        striker.recover(-54);
        CHECK(striker.state().damage==a && striker.previous().damage==a);
        // A centered impact can puncture both tires without bending either steering link.
        CHECK(!striker.state().wheels[0].steer && !striker.state().wheels[1].steer);
        CHECK(striker.state().battery==charge);
        for(unsigned i=0;i<hz;++i) striker.step({1});
        if(a.wrecked()) {
            CHECK(striker.state().torqueCut && !striker.state().speed);
            CHECK(!striker.state().throttle && !striker.state().rpm && !striker.state().powerKW);
        } else CHECK(striker.state().speed>0);
        striker.reset();
        CHECK(!striker.state().damage.peak() && !striker.state().torqueCut);
    }
}

void repeatedImpacts(const Track& track,Car model) {
    Vehicle car(track,model),other(track,model);
    car.reset(-54);
    for(int i=1;i<=4;++i) {
        auto prior=car.state().damage;
        accelerate(car,48);
        other.reset(car.contact().road.distance+4.35f,car.contact().offset);
        CHECK(car.resolveContact(other));
        auto hit=car.state();
        CHECK(hit.damage.drive>prior.drive && !hit.damage.wrecked());
        for(int wheel=0;wheel<2;++wheel) {
            CHECK(hit.damage.tires[wheel]>prior.tires[wheel]);
            CHECK(hit.damage.punctured(wheel)==(i==4));
        }
        car.recover(-54);
        CHECK(car.state().damage==hit.damage && car.state().battery==hit.battery);
        CHECK(car.state().strike.peakDeltaV==hit.strike.peakDeltaV);
        for(int wheel=0;wheel<2;++wheel)
            CHECK(car.state().wheels[wheel].deflation==float(i==4));
    }
}

void bentSteeringLink(const Track& track) {
    for(auto model:{Car::filo,Car::arco}) for(auto weather:conditions) for(int side:{-1,1}) {
        Vehicle car(track,model);
        car.setWeather(weather);
        car.reset(-54);
        accelerate(car,70);
        for(unsigned i=0;i<6*hz && !car.state().impact;++i) car.step({1,0,.58f*side});
        const auto hit=car.state();
        const int i=side>0?1:0;
        CHECK(hit.impact && hit.damage.punctured(i) && !hit.damage.wrecked());
        const float tangent=std::tan(hit.steer),base=Vehicle::front+Vehicle::rear;
        const float nominal=std::atan2(tangent*base,base-side*Vehicle::halfAxle*tangent);
        const float bend=hit.wheels[i].steer-nominal;
        CHECK(side*bend>degrees(.05f) && side*bend<=degrees(.66f));

        car.recover(-54);
        const auto home=car.state();
        const float toe=home.wheels[i].steer;
        CHECK(std::abs(toe-bend)<.000001f && car.previous().wheels[i].steer==toe);
        car.recover(-54);
        CHECK(car.state().wheels[i].steer==toe && !car.state().steer);
        for(int j=0;j<4;++j) if(i!=j) CHECK(!car.state().wheels[j].steer);
        for(unsigned tick=0;tick<hz;++tick) car.step({});
        CHECK(simd_equal(home.position,car.state().position) && car.state().battery==home.battery);
        CHECK(!car.state().groundSpeed() && !car.state().yawRate);

        // A short correction on the straight can counter the pull.
        // The rack centers again while the wheel remains misaligned.
        const auto outside=rightOf(direction(home.heading))*float(side);
        auto drift=[&](Vehicle test,bool correct) {
            SteeringInput steering;
            float distance=0,offset=0;
            int tap=-1;
            for(unsigned tick=0;tick<8*hz && distance<40;++tick) {
                if(correct && tap<0 && offset>.16f && test.state().kmh()>30) tap=8;
                const int key=tap>0?-side:0;
                if(tap>0) --tap;
                test.step(steering.apply({.throttle=.68f},{key},test.state()));
                CHECK(!test.state().impact);
                distance+=simd_distance(test.previous().position,test.state().position);
                offset=simd_dot(test.state().position-home.position,outside);
            }
            CHECK(distance>=40 && !test.state().steer && (!correct || tap==0));
            CHECK(test.state().wheels[i].steer==toe);
            return offset;
        };
        float free=drift(car,false),corrected=drift(car,true);
        CHECK(free>.2f && free<1.3f && std::abs(corrected)<.9f*free);
    }
}

void barrier(const Track& track) {
    for(float side:{-1.f,1.f}) {
        Vehicle car(track),reference(track);
        accelerate(car,70);
        for(unsigned i=0;i<5*hz && !car.state().impact;++i) car.step({1,0,.58f*side});
        const auto hit=car.state();
        auto d=hit.damage;
        int wheel=side>0?1:0;
        CHECK(hit.impact>0 && side*hit.impactPan>.5f);
        CHECK((side>0?d.right:d.left)>.2f && (side>0?d.left:d.right)<.01f);
        CHECK(d.punctured(wheel) && !d.punctured(wheel^1) && !d.wrecked());
        // Friction must not rotate a rebounding contact back into the wall.
        CHECK(hit.strike.active());
        auto f=direction(hit.heading);
        V2 velocity=f*hit.speed+rightOf(f)*hit.lateral;
        V2 patch=velocity+rightOf(hit.strike.origin-hit.position)*hit.yawRate;
        CHECK(simd_dot(patch,hit.strike.normal)<.001f);
        auto rolling=car;
        rolling.step({});
        float loss=rolling.state().wheels[wheel].deflation;
        CHECK(loss>0 && loss<.1f && !rolling.state().wheels[wheel^1].deflation);
        CHECK(rolling.sample(.5f).wheels[wheel].deflation==.5f*loss);
        car.recover(-52);
        CHECK(car.state().wheels[wheel].deflation==1);
        for(auto weather:conditions) {
            auto damaged=car;
            damaged.setWeather(weather);
            reference.setWeather(weather);
            reference.reset(-52);
            for(unsigned i=0;i<2*hz;++i) {
                damaged.step({1});
                reference.step({1});
                checkForces(damaged);
            }
            const auto& p=damaged.state();
            CHECK(p.impact==0 && p.damage==d);
            CHECK(p.kmh()<.90f*reference.state().kmh());
            CHECK(p.wheels[wheel].lift<p.wheels[wheel^1].lift-.035f);
            CHECK(p.yawRate*side>0);
            // A single flat pulls toward the damaged side. Enough opposite
            // steering input should still turn the car away from it.
            for(unsigned i=0;i<96;++i) damaged.step({.4f,0,-side*.20f});
            CHECK(p.yawRate*side<-.08f && !p.impact && p.damage==d);
        }
    }
}

// Independent segment/box separating axes. Test the barrier vertices used
// by the scenery, including the two spans that meet at the timing line.
float wallOverlap(const Track& track,const Vehicle& car) {
    const auto& c=car.contact();
    const auto& p=car.state();
    auto f=direction(p.heading),r=rightOf(f);
    auto stations=track.stations();
    int count=int(stations.size());
    float side=std::copysign(1.f,c.offset);
    auto point=[&](int i) {
        const auto& s=stations[(c.segment+i+count)%count];
        return s.at(side*s.boundary(side))-p.position;
    };
    float result=-track.length();
    V2 a=point(-9);
    for(int i=-8;i<=10;++i) {
        auto b=point(i),n=rightOf(simd_normalize(b-a));
        auto overlap=[&](V2 axis,float half) {
            float x=simd_dot(a,axis),y=simd_dot(b,axis);
            return half-std::max(std::min(x,y),-std::max(x,y));
        };
        float extent=Vehicle::halfLength*std::abs(simd_dot(f,n))+Vehicle::halfWidth*std::abs(simd_dot(r,n));
        result=std::max(result,std::min({overlap(f,Vehicle::halfLength),overlap(r,Vehicle::halfWidth),
                                         extent-std::abs(simd_dot(a,n))}));
        a=b;
    }
    CHECK(result<.001f);
    return result;
}

void narrowingWalls(const Track& track) {
    // Start on the centerline, then steer into a narrowing runoff lane.
    // The wall moves across the road normal even for parallel headings.
    auto approach=[&](Car model,Weather weather,float start,float line,float ramp,float pace) {
        LapRun session(track,start,true,{},model,0,{.weather=weather});
        auto& car=session.car;
        for(unsigned i=0;i<60*hz && !car.state().impact;++i) {
            float t=saturate((car.contact().road.distance-start)/ramp);
            session.step(car.benchmarkInput(pace,line*t*t*(3-2*t)));
            wallOverlap(track,car);
        }
        const auto first=car.state();
        CHECK(first.impact>.1f && first.impactPan*line>0 && first.kmh()>55);
        CHECK(first.damage.peak()>.01f && !first.damage.wrecked());
        for(unsigned i=0;i<hz;++i) {
            session.step({0,1});
            wallOverlap(track,car);
        }
        auto hit=car.state();
        session.recover();
        const auto& p=car.state();
        CHECK(p.damage==hit.damage && p.strike.peakDeltaV==hit.strike.peakDeltaV);
        CHECK(p.battery==hit.battery && p.wheels[0].brakeC==hit.wheels[0].brakeC);
        CHECK(p.wheels[1].tireC==hit.wheels[1].tireC);
    };
    approach(Car::cala,Weather::dry,925,14,176,1);
    approach(Car::cala,Weather::rain,3570,14,220,.90f);
    // Reach the left barrier on the exit, with the car still driving forward.
    approach(Car::arco,Weather::dry,2145,-13,160,1);
}

void parkingContact(const Track& track) {
    for(float s:{0.f,244.f,6657.f}) for(float side:{-1.f,1.f}) for(bool reverse:{false,true}) {
        Vehicle car(track);
        car.setWeather(Weather::rain);
        car.reset(s,side*(track.at(s).boundary(side)-2.25f));
        auto approach=[&](bool backwards) {
            car.step({backwards?0.f:.26f,0,.96f*side,backwards});
            CHECK(std::abs(car.state().yawRate)<2 && !car.state().damage.wrecked());
            return wallOverlap(track,car);
        };
        unsigned ticks=0;
        while(ticks<6*hz && approach(reverse)<-.025f) ++ticks;
        CHECK(ticks<6*hz);
        if(s==0) {
            // A shallow side overlap must not push a parked rival into the wall.
            auto outer=car;
            auto& contact=outer.contact();
            auto n=rightOf(contact.road.forward),f=direction(outer.state().heading);
            float reach=Vehicle::halfLength*std::abs(simd_dot(n,f))+Vehicle::halfWidth*std::abs(simd_dot(n,rightOf(f)));
            Vehicle inner(track);
            inner.reset(contact.road.distance,contact.offset-side*(reach+Vehicle::halfWidth-.14f));
            CHECK(inner.resolveContact(outer));
            wallOverlap(track,outer);
            wallOverlap(track,inner);
            CHECK(!inner.resolveContact(outer));
            for(unsigned i=0;i<hz/4;++i) {
                inner.step({0,1});
                outer.step({0,1});
                inner.resolveContact(outer);
                wallOverlap(track,outer);
                wallOverlap(track,inner);
                CHECK(!inner.resolveContact(outer,ContactPass::separate));
            }
        }
        for(unsigned i=0;i<2*hz;++i) {
            car.step({0,1});
            wallOverlap(track,car);
        }
        // Back away from a nose-first contact. For a parallel scrape
        // drive forwards with the steering turned away from the wall.
        auto normal=rightOf(car.contact().road.forward)*side;
        auto forward=direction(car.state().heading);
        bool back=simd_dot(normal,forward)>.25f;
        float steer=back?0.f:std::clamp(-2*simd_dot(rightOf(forward),normal),-1.f,1.f);
        float gap=wallOverlap(track,car);
        for(unsigned i=0;i<4*hz && gap>=-.30f;++i) {
            car.step({back?0.f:.75f,0,steer,back});
            gap=wallOverlap(track,car);
        }
        CHECK(gap<-.30f);
    }
}

void sustainedRub(const Track& track) {
    for(float sign:{-1.f,1.f}) {
        Vehicle car(track,Car::filo);
        car.reset(1490,sign*(track.at(1490).boundary(sign)-1.25f));
        unsigned close=0;
        for(unsigned i=0;i<8*hz;++i) {
            float line=sign*(car.contact().road.boundary(sign)-.4f);
            car.step({.7f,0,std::clamp(car.benchmarkInput(1,line).steer,-.28f,.28f)});
            close+=wallOverlap(track,car)>-.04f;
            CHECK(!car.state().damage.wrecked());
        }
        CHECK(close>4*hz && car.state().damage.drive<.1f);
    }
}

void tireHeat(const Track& track) {
    Vehicle car(track,Car::filo);
    for(int cycle=0;cycle<14;++cycle) {
        car.recover(-54);
        accelerate(car,100);
        const auto start=car.state().wheels[2];
        for(unsigned i=0;i<hz/2;++i) car.step({.handbrake=true});
        const auto locked=car.state().wheels[2];
        for(unsigned i=0;i<3*hz/2;++i) car.step({.handbrake=true});
        const auto end=car.state().wheels[2];
        CHECK(!locked.speed && !end.speed && !car.state().damage.peak());
        // Once the disc stops turning, only the sliding tread heats up.
        CHECK(locked.brakeC>start.brakeC && end.brakeC<locked.brakeC+.1f);
        CHECK(end.tireC>locked.tireC+4);
    }
    auto hot=car.state().wheels[2];
    CHECK(hot.tireC>128 && WheelHeat::grip(hot.tireC)<1);
    CHECK(car.state().wheels[0].tireC<35);
    car.recover(-54);
    CHECK(car.state().wheels[2].tireC==hot.tireC);
    Vehicle wet=car;
    wet.setWeather(Weather::storm);
    for(unsigned i=0;i<20*hz;++i) {
        car.step({0,1});
        wet.step({0,1});
    }
    const auto dry=car.state().wheels[2],rain=wet.state().wheels[2];
    CHECK(hot.tireC>dry.tireC && dry.tireC>rain.tireC+5);
    CHECK(hot.brakeC>dry.brakeC && dry.brakeC>rain.brakeC);
    CHECK(WheelHeat::grip(dry.tireC)==1);
    std::printf("Locked rear tread %.1f C | after 20 s %.1f C dry / %.1f C storm\n",
                hot.tireC,dry.tireC,rain.tireC);
}

void brakeHeat(const std::filesystem::path& assets) {
    Track track(Circuit::panorama,assets);
    Vehicle car(track,Car::filo);
    // Reuse one surveyed segment so every stop has the same grade. Recovery
    // discards momentum and pose but retains heat in all three masses.
    auto stopFrom220=[&] {
        auto before=car.state().wheels[0];
        car.recover(4030);
        // Equalise fuel mass without cooling rotors or replacing tread.
        CHECK(car.refuel());
        CHECK(car.state().wheels[0].wear==before.wear);
        CHECK(car.state().wheels[0].brakeC==before.brakeC);
        auto steer=[&]{return car.benchmarkInput().steer;};
        for(unsigned i=0;i<18*hz && car.state().kmh()<220;++i) car.step({1,0,steer()});
        CHECK(car.state().kmh()>=220);
        float metres=0;
        for(unsigned i=0;i<8*hz && car.state().speed>.02f;++i) {
            car.step({0,1,steer()});
            metres+=simd_distance(car.state().position,car.previous().position);
            checkForces(car);
        }
        CHECK(car.state().speed<=.02f && !car.state().damage.peak());
        return metres;
    };
    float cold=stopFrom220();
    CHECK(car.state().wheels[0].brakeC>150 && car.state().wheels[0].brakeC<200);
    float hot=0;
    for(int i=2;i<=12;++i) {
        hot=stopFrom220();
        if(i<=5) CHECK(std::abs(hot-cold)<.01f);
    }
    auto rotor=car.state().wheels[0].brakeC;
    CHECK(rotor>680 && hot>cold*1.06f);
    CHECK(car.state().wheels[2].brakeC<rotor-100);
    CHECK(car.state().wheels[0].tireC<100);
    for(unsigned i=0;i<120*hz;++i) car.step({0,1});
    float cooled=stopFrom220();
    CHECK(std::abs(cooled-cold)<.01f);
    std::printf("Filo V8 220-0 km/h | stop 1 %.2f m | stop 12 %.2f m at %.1f C | cooled %.2f m\n",
                cold,hot,rotor,cooled);
    car.reset();
    for(auto& w:car.state().wheels) CHECK(w.brakeC==22 && w.tireC==22 && !w.deflation);
}

void gentleInputs(const Track& track) {
    for(auto model:cars) for(auto weather:conditions) {
        Vehicle manual(track,model);
        manual.setWeather(weather);
        manual.reset(-54);
        auto assisted=manual;
        assisted.setAids({.traction=true,.stability=true,.abs=true});
        for(unsigned i=0;i<7*hz;++i) {
            auto input=i<4*hz?Controls{.12f,0,.025f*std::sin(i*.018f)}:Controls{0,.14f};
            manual.step(input);
            assisted.step(input);
            auto& p=assisted.state();
            CHECK(!p.tractionActive && !p.stabilityActive && !p.absActive);
            CHECK(sameResponse(p,manual.state()));
        }
    }
}

void brakeOverride(const Track& track) {
    // Under hard braking during a direction change, the driver can already
    // be applying more pressure than the stability controller requests.
    Vehicle car(track,Car::cala);
    car.reset(-54,-4.9f);
    accelerate(car,95);
    car.setAids({.stability=true});
    for(int t=0;t<300;++t) {
        stepAndCheckAids(car,{0,.97f,t<100?1.f:t<205?-.95f:0.f});
        CHECK(!car.state().impact);
    }
}

struct Audit {
    struct Activation {
        unsigned tc{},esp{},abs{};
        void add(const Pose& p) {tc+=p.tractionActive;esp+=p.stabilityActive;abs+=p.absActive;}
    };
    Activation launch{},lap{};
    unsigned approach{},slides{},spin{},lock{};
    float startSpeed{},topSpeed{},maxBeta{},tire{},disc{};

    void step(LapRun& session,Vehicle& guided) {
        auto& car=session.car;
        Vehicle before=car;
        auto controls=car.benchmarkInput();
        bool timed=session.trial.lap()==1;
        session.step(controls);
        guided.step(controls);
        auto& p=car.state();
        CHECK(sameResponse(p,guided.state()));
        CHECK(p.tractionActive==guided.state().tractionActive);
        CHECK(p.stabilityActive==guided.state().stabilityActive);
        CHECK(p.absActive==guided.state().absActive);
        checkIndicators(before,controls,p);
        checkForces(car);
        if(!timed) {
            ++approach;
            startSpeed=p.kmh();
            launch.add(p);
            return;
        }
        lap.add(p);
        topSpeed=std::max(topSpeed,p.kmh());
        float beta=p.groundSpeed()>8?std::atan2(std::abs(p.lateral),p.speed)*180.f/pi:0.f;
        maxBeta=std::max(maxBeta,beta);
        slides+=beta>=5.f;
        bool spinning=false,locking=false;
        for(unsigned i=0;i<4;++i) {
            auto& w=p.wheels[i];
            tire=std::max(tire,w.tireC);
            disc=std::max(disc,w.brakeC);
            if(p.speed>8 && w.load>=300) {
                spinning|=i>=2 && w.slipRatio>.15f;
                locking|=w.slipRatio<-.20f;
            }
        }
        spin+=spinning;
        lock+=locking;
    }

    static void header() {
        std::puts("track,car,weather,mask,lap_s,delta_manual_s,s1_s,s2_s,s3_s,launch_ticks,timed_ticks,"
                  "launch_tc_ticks,launch_esp_ticks,launch_abs_ticks,tc_ticks,esp_ticks,abs_ticks,"
                  "start_kmh,top_kmh,max_sideslip_deg,slide_ticks,spin_ticks,lock_ticks,"
                  "max_tire_c,max_brake_c,max_damage,peak_delta_v_m_s");
    }

    void print(Circuit id,const LapRun& run,const TrialView& view,double manual) const {
        auto& car=run.car;
        auto& p=car.state();
        auto weather=car.weather();
        std::printf("%s,%s,%s,%u,%.9f,%.9f,%.9f,%.9f,%.9f,%u,%u,%u,%u,%u,%u,%u,%u,"
                    "%.4f,%.4f,%.5f,%u,%u,%u,%.3f,%.3f,%.6f,%.6f\n",
            id==Circuit::panorama?"panorama":id==Circuit::spa?"spa":"bahia",spec(car.model()).id,
            weather==Weather::rain?"rain":weather==Weather::storm?"storm":"dry",car.aids().mask(),
            view.last,view.last-manual,view.lastTimes[0],view.lastTimes[1],view.lastTimes[2],
            approach,run.ticks-approach,launch.tc,launch.esp,launch.abs,lap.tc,lap.esp,lap.abs,
            startSpeed,topSpeed,maxBeta,slides,spin,lock,tire,disc,p.damage.peak(),p.strike.peakDeltaV);
    }
};

double automatedLap(const Track& track,Car model,Weather weather,DrivingAids aids,Audit* audit,double manual) {
    LapRun session(track,-43,true,{},model,0,{.weather=weather,.aids=aids});
    Vehicle guided=session.car;
    aids.line=true;
    guided.setAids(aids);
    while(session.ticks<350*hz && session.trial.lap()<2) {
        if(audit) audit->step(session,guided);
        else session.step();
        const auto& p=session.car.state();
        CHECK(std::isfinite(p.speed) && p.impact==0 && !p.damage.peak());
        CHECK(std::abs(session.car.contact().offset)<session.car.contact().road.width);
        CHECK(!session.retired() && p.battery>0);
    }
    auto lap=session.trial.read();
    CHECK(lap.lap==2 && lap.hasGhost && lap.last>0 && lap.last==lap.best);
    CHECK(std::abs(lap.last-lap.lastTimes[0]-lap.lastTimes[1]-lap.lastTimes[2])<1e-4);
    if(audit) audit->print(track.id(),session,lap,manual>0?manual:lap.last);
    return lap.last;
}

void automatedLaps(const std::filesystem::path& assets,bool matrix=false) {
    if(matrix) Audit::header();
    for(auto id:circuits) {
        Track track(id,assets);
        for(auto model:cars) {
            std::array<double,8> previous{};
            bool manualFaster=false;
            for(auto weather:conditions) {
                double manual=0;
                for(unsigned i=0;i<(matrix?8u:1u);++i) {
                    Audit audit;
                    double lap=automatedLap(track,model,weather,DrivingAids::unpack(i<<1),matrix?&audit:nullptr,manual);
                    CHECK(lap>previous[i]);
                    previous[i]=lap;
                    if(i==0) manual=lap;
                    if(i==7 && lap>manual) manualFaster=true;
                }
            }
            // The full package cannot be universally faster than manual.
            if(matrix) CHECK(manualFaster);
        }
        if(!matrix) std::printf("%s | automated time trials completed for %zu cars × %zu conditions\n",
                                track.name(),cars.size(),conditions.size());
    }
}
}

int main(int argc,char** argv) {
    if(argc==3 && std::string_view(argv[2])=="--matrix") {automatedLaps(argv[1],true);return 0;}
    CHECK(argc==2);
    Track track;
    electric(track);
    reverseLimiter(track);
    regenerativeFade(track);
    brakeOutputs(track);
    weatherAndBrakes(track);
    lockedSteering(track);
    standingWater(track);
    stability(track);
    gentleInputs(track);
    brakeOverride(track);
    for(auto model:cars) {
        collision(track,model);
        repeatedImpacts(track,model);
    }
    barrier(track);
    bentSteeringLink(track);
    Track spa(Circuit::spa,argv[1]);
    Track panorama(Circuit::panorama,argv[1]);
    surveyedRide(panorama);
    surveyedRide(spa);
    kerbUnload(panorama);
    looseTread(track);
    looseTread(spa);
    narrowingWalls(spa);
    parkingContact(spa);
    sustainedRub(spa);
    tireHeat(track);
    brakeHeat(argv[1]);
    automatedLaps(argv[1]);
}
