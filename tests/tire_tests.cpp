#include "Check.hpp"
#include "sim/Tire.hpp"
#include "sim/Vehicle.hpp"
#include <random>
using namespace autodromo;

namespace {
constexpr float dt=float(FixedClock::period),radius=Vehicle::radius,inertia=Vehicle::wheelInertia;
constexpr float peakSlip=.145f;
RollingContact solve(float speed,float vx,float drive,float brake,float limit) {
    return rollWheel(speed,vx,drive,brake,limit,peakSlip,radius,inertia,dt);
}

void momentum() {
    CHECK(solve(0,0,0,0,0).force==0);
    auto rolling=solve(70,70*radius,0,0,3000);
    CHECK(std::abs(rolling.force)<.05f && std::abs(rolling.angularSpeed-70)<.001f);
    auto locked=solve(0,25,0,2500,4600);
    CHECK(locked.angularSpeed==0 && locked.slipRatio==-1 && locked.force==-4600);
    CHECK(solve(0,-25,0,2500,4600).force==4600);
    auto free=solve(32,0,1200,0,0);
    CHECK(free.force==0 && std::abs(free.angularSpeed-32-1200*dt/inertia)<.001f);

    std::mt19937 rng(981);
    auto number=[&](float a,float b){return std::uniform_real_distribution<float>(a,b)(rng);};
    for(int i=0;i<50000;++i) {
        float initial=number(-180,240),speed=number(-67,76);
        float drive=number(-2000,2500),brake=number(0,4000),limit=number(0,8500);
        auto wheel=solve(initial,speed,drive,brake,limit);
        CHECK(std::isfinite(wheel.angularSpeed));
        float slip=wheel.angularSpeed*radius-speed;
        CHECK(std::abs(slip/std::max(3.f,std::abs(speed))-wheel.slipRatio)<.00002f);
        CHECK(wheel.force*slip>=-.005f && std::abs(wheel.force)<=limit+.001f);
        float brakeUsed=drive-radius*wheel.force-inertia*(wheel.angularSpeed-initial)/dt;
        CHECK(std::abs(brakeUsed)<=brake+.07f);
        if(std::abs(wheel.angularSpeed)>.00001f)
            CHECK(std::abs(brakeUsed-std::copysign(brake,wheel.angularSpeed))<.07f);
    }
}
void lateralResponse() {
    for(bool front:{false,true}) {
        auto force=[&](float degreesOfSlip,float spin=0.f) {
            auto response=cornering(degrees(degreesOfSlip),spin,front,true);
            CHECK(response.grip>0 && response.grip<=1);
            CHECK(response.scrub>=0 && response.scrub<=1);
            return -response.lateral*response.grip;
        };
        CHECK(force(0)==0 && force(2)>.4f && force(2)<force(5));
        CHECK(force(7)>.91f && force(7)>force(12) && force(12)>force(25));
        CHECK(force(5,.12f)<.9f*force(5));
        CHECK(force(5,-.12f)==force(5,.12f));
        float previous=0;
        for(int i=1;i<=900;++i) {
            float angle=i*.1f;
            auto f=force(angle);
            CHECK(f>0 && f<=1 && f==-force(-angle));
            CHECK(std::abs(previous-f)<.03f);
            previous=f;
        }
    }
    // Load transfer costs some total axle grip even on identical surfaces.
    float normal=3600;
    auto available=[&](float load){return load*loadFactor(load,normal);};
    CHECK(available(normal)==normal && available(0)==0);
    CHECK(available(1.7f*normal)>normal);
    CHECK(available(.3f*normal)+available(1.7f*normal)<2*normal);
}

void maneuvers() {
    Track track;
    Vehicle car(track),loose(track);
    loose.reset(-43,-9.8f);
    for(int i=0;i<480;++i) {
        car.step({1});
        loose.step({1});
        if(i>80) {
            auto& wheel=car.state().wheels[2];
            CHECK(wheel.slipRatio>0 && wheel.slipRatio<.19f);
            CHECK(std::abs(wheel.slipRatio-car.previous().wheels[2].slipRatio)<.015f);
        }
    }
    auto onRoad=car.state(),onGravel=loose.state();
    CHECK(onGravel.wheels[3].surface==Surface::gravel && onGravel.speed>0);
    CHECK(onRoad.speed>onGravel.speed*2 && onGravel.wheels[3].slipRatio>onRoad.wheels[3].slipRatio);
    std::printf("Launch at 2 s: asphalt %.2f km/h | gravel %.2f km/h\n",onRoad.kmh(),onGravel.kmh());
    for(int i=0;i<60;++i) car.step({0,0,0,false,true});
    auto locked=car.state();
    CHECK(locked.wheels[2].speed==0 && locked.wheels[3].slipRatio<-.98f);
    CHECK(locked.wheels[0].speed>1 && locked.speed>5);
    for(int i=0;i<85;++i) car.step({});
    CHECK(car.state().wheels[2].speed>1);
    for(int i=0;i<64;++i) car.step({0,1});
    auto& stopping=car.state();
    CHECK(stopping.wheels[0].load>stopping.wheels[2].load);
    CHECK(stopping.wheels[0].slipRatio<-.02f && stopping.wheels[0].slipRatio>-.25f);

    car.reset();
    for(int i=0;i<640;++i) car.step({1});
    for(int i=0;i<180;++i) {
        car.step({.6f,.07f,1});
        for(auto& wheel:car.state().wheels) {
            float limit=std::max(1.f,wheel.load*Track::grip(wheel.surface));
            CHECK(std::hypot(wheel.longitudinalForce,wheel.lateralForce)<=limit+.01f);
        }
    }
    auto& turning=car.state();
    CHECK(turning.wheels[1].steer>turning.wheels[0].steer);
    CHECK(turning.wheels[0].speed>turning.wheels[1].speed);
    CHECK(turning.wheels[0].load>turning.wheels[1].load);
}
}
int main() { momentum(); lateralResponse(); maneuvers(); }
