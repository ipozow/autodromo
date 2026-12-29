#include "ProvingGround.hpp"
#include <stdexcept>

namespace autodromo {
namespace {
constexpr int hz=FixedClock::hz;
constexpr double dt=FixedClock::period;
const Track& strip() {
    static const Track straight(Track::TestCourse::dragStrip);
    return straight;
}
using Test=ProvingGround;
void validateStraight(const Vehicle& vehicle) {
    if(vehicle.state().impact || std::abs(vehicle.contact().offset)>.4f ||
       vehicle.contact().road.distance>Track::stripLength-100 || vehicle.state().depleted(vehicle.model()))
        throw std::runtime_error("Incomplete handling test on the straight, distance "
            +std::to_string(vehicle.contact().road.distance)+" m, offset "
            +std::to_string(vehicle.contact().offset)+" m");
}
Test::Stop brake(Vehicle& vehicle,double target,bool cool=false) {
    if(!(target>=5 && target<=46)) throw std::invalid_argument("Invalid brake entry speed");
    const auto& car=vehicle.state();
    double start=0;
    float entry=0;
    for(int tick=0;tick<hz*60;++tick) {
        if(car.speed>=target) break;
        vehicle.step({1});
    }
    validateStraight(vehicle);
    // Maintain a rolling mile after reaching entry speed. Use only the
    // accelerator, leaving the brakes unpressurised until the sixth stop.
    if(cool) {
        start=-car.position.y;
        for(int tick=0;tick<hz*140;++tick) {
            bool ready=-car.position.y-start>=1609.344;
            if(ready && car.speed>=target) break;
            float gas=ready?1.f:std::clamp(float(2*(target-car.speed)),0.f,1.f);
            vehicle.step({gas});
        }
        if(-car.position.y-start<1609.344) throw std::runtime_error("Incomplete cooling run");
    }
    entry=car.speed;
    if(entry<target || entry>target+.23) throw std::runtime_error("Invalid brake start");
    start=-car.position.y;
    for(int i=0;i<24*hz;++i) {
        vehicle.step({0,1});
        if(car.speed<=0) {
            validateStraight(vehicle);
            return {(-car.position.y-start)*std::pow(target/entry,2),
                    entry,car.wheels[0].brakeC};
        }
    }
    throw std::runtime_error("Incomplete brake test");
}
}
ProvingGround::ProvingGround(Car car,Setup tune,Weather road):model(car),setup(tune),weather(road) {
    if(!tune.valid()) throw std::invalid_argument("Invalid test setup");
    setup.transmission=Transmission::automatic;
}
Vehicle ProvingGround::prepare(const Track& track) const {
    Vehicle vehicle(track,model);
    vehicle.setSetup(setup);
    vehicle.setWeather(weather);
    vehicle.setAids({false,true,true,true});
    vehicle.reset(20);
    return vehicle;
}
ProvingGround::Launch ProvingGround::sprint() const {
    auto test=prepare(strip());
    Launch results;
    auto& now=test.state();
    auto& prev=test.previous();
    double release=-now.position.y;
    for(int i=0;i<40*hz;++i) {
        test.step({1});
        double x=-now.position.y-release,x0=-prev.position.y-release;
        auto capture=[i](double x1,double x2,double mark,double& time) {
            if(x1<mark && x2>=mark) time=(i+(mark-x1)/(x2-x1))*dt;
        };
        capture(x0,x,foot,results.rollout);
        capture(x0,x,1320*foot,results.quarter);
        capture(prev.speed,now.speed,60*mph,results.to60);
        capture(prev.speed,now.speed,100*mph,results.to100);
        capture(prev.speed,now.speed,100/3.6,results.to100kmh);
        if(i<10*hz && (i+1)%(hz/2)==0) results.kmh[(i+1)/(hz/2)]=now.kmh();
        if(results.quarter && !results.trap)
            results.trap=std::lerp(double(prev.speed),double(now.speed),results.quarter/dt-i);
        if(results.quarter && results.to100 && i+1>=hz*10) {
            validateStraight(test);
            return results;
        }
    }
    throw std::runtime_error("Incomplete sprint test");
}
ProvingGround::Stop ProvingGround::stop(double initial) const {
    auto test=prepare(strip());
    return brake(test,initial);
}
std::array<ProvingGround::Stop,6> ProvingGround::stops(double initial) const {
    auto test=prepare(strip());
    std::array<Stop,6> all;
    for(int i=0;i<6;++i) all[i]=brake(test,initial,i==5);
    return all;
}
ProvingGround::Reading ProvingGround::measure() const {
    auto test=prepare(strip());
    auto cold=brake(test,100/3.6);
    brake(test,100/3.6);
    auto third=brake(test,100/3.6);
    auto lateral=corner(true);
    return {sprint(),cold,lateral,third.temperature,lateral.g>0};
}
ProvingGround::Corner ProvingGround::corner(bool right) const {
    static const Track cw(Track::TestCourse::clockwise),ccw(Track::TestCourse::counterClockwise);
    const Track& track=right?cw:ccw;
    float sign=right?1.f:-1.f;
    // A rack servo following the painted line. The driver must stay
    // astride the circle with BOTH axles for a full timed revolution.
    auto attempt=[&](float target)->Corner {
        Vehicle test=prepare(track);
        const auto& car=test.state();
        double begin=0;
        float error=0,trim=0,hold=0;
        for(int tick=0;tick<hz*60;++tick) {
            auto& road=test.contact().road;
            V2 delta=track.at(road.distance+9.f).point-car.position;
            float k=2*simd_dot(delta,rightOf(direction(car.heading)))/std::max(1.f,simd_length_squared(delta));
            float speed=car.groundSpeed();
            if(speed>12)
                trim=std::clamp(trim-.036f*float(dt)*test.contact().offset,-.060f,.060f);
            if(speed>target-.8f)
                hold=std::clamp(hold+.70f*float(dt)*(target-speed),0.f,1.f);
            float steering=std::atan((Vehicle::front+Vehicle::rear)*k)+.14f*(sign*speed/Track::skidRadius-car.yawRate)+trim;
            float throttle=std::clamp((target-speed)*.8f+hold,.0f,1.f);
            test.step({.throttle=throttle,.steer=steering/.552f,.rack=true});
            float dev=std::abs(test.contact().offset);
            if(dev>3 || car.impact) return {};
            if(begin>0) {
                V2 f=direction(car.heading);
                for(V2 centre:{car.position+f*Vehicle::front,car.position-f*Vehicle::rear}) {
                    float offset=std::abs(simd_length(centre)-Track::skidRadius);
                    error=std::max(error,offset);
                    V2 axle=rightOf(f)*Vehicle::halfAxle;
                    float left=simd_length(centre-axle)-Track::skidRadius;
                    float rightSide=simd_length(centre+axle)-Track::skidRadius;
                    if(left*rightSide>0) return {};
                }
            }
            float last=test.previous().position.y,y=car.position.y;
            if(last>=0 && y<0 && car.position.x*sign<0) {
                double crossing=(tick+last/(last-y))*dt;
                if(!begin) begin=crossing;
                else {
                    double duration=crossing-begin;
                    return {std::pow(track.length()/duration,2)/(Track::skidRadius*gravity),duration,error};
                }
            }
        }
        return {};
    };
    float lo=13,hi=30;
    Corner best;
    for(unsigned i=0;i<9;++i) {
        float target=.5f*(lo+hi);
        auto result=attempt(target);
        if(result.g>0) {
            lo=target;
            if(result.g>best.g) best=result;
        } else hi=target;
    }
    return best;
}
}
