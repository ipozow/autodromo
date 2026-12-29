// Feed a measured rack trajectory to an unmodified production vehicle.
// Positive input and output are left turns. Steering is open loop. Only
// the longitudinal speed controller sees the measured vehicle speed.
#include "app/WheelFeedback.hpp"
#include <sstream>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

using namespace autodromo;
namespace {
constexpr int rate=FixedClock::hz;
struct Target {float speed,rack;};
std::vector<Target> readTrace() {
    std::vector<Target> trace;
    std::string line;
    if(!std::getline(std::cin,line) || line!="tick,speed_mps,rack_rad")
        throw std::runtime_error("Expected tick,speed_mps,rack_rad at 240 Hz");
    while(std::getline(std::cin,line)) {
        unsigned tick;
        char first,second;
        float speed,rack;
        std::istringstream csv(line);
        if(!(csv>>tick>>first>>speed>>second>>rack) || first!=',' || second!=',' || !(csv>>std::ws).eof())
            throw std::runtime_error("Invalid input at tick "+std::to_string(trace.size()));
        if(tick!=trace.size() || tick>=rate*900 || !(speed>=-12 && speed<=60 && std::abs(rack)<=.5521f))
            throw std::runtime_error("Invalid index or out of range speed or steer");
        trace.push_back({speed,rack});
    }
    if(trace.size()<size_t(rate)) throw std::runtime_error("At least one second required");
    return trace;
}

// A point on the rear axle also moves when the vehicle yaws. Use its
// linear velocity, not finite differences of large world coordinates.
V2 rearVelocity(const Pose& state) {
    V2 front=direction(state.heading);
    return front*state.speed+rightOf(front)*(state.lateral-Vehicle::rear*state.yawRate);
}
void replay(Car model,Compound compound,bool sensors) {
    Track surface(Track::TestCourse::handlingPad);
    Vehicle car(surface,model);
    car.setSetup({.compound=compound});
    car.setAids({.abs=true});
    car.reset(0);
    auto targets=readTrace();
    const auto& p=car.state();
    float integral=0;
    SteeringFeel feedback;
    std::fputs("tick,speed_mps,rack_rad,yaw_radps,ay_mps2,ax_mps2,ffb,slip_fl,slip_fr,slip_rl,slip_rr,temp_c",stdout);
    std::puts(sensors?",rear_ay_mps2":"");
    // The speed loop balances longitudinal drag and changes of target.
    // No yaw, position, slip or acceleration from a measured lap enters
    // Vehicle::step or updates its state.
    // A recording can start on a moving straight. Give the ordinary
    // pedal controller a run-up at the first target speed, without
    // writing velocity, temperature or wheel state into the simulation.
    float first=std::abs(targets.front().speed);
    int approach=sensors && first>=.5f ? int(rate*(3.f+.33f*first)) : 0;
    for(int step=-approach;step<int(targets.size());++step) {
        size_t i=size_t(std::max(step,0));
        auto [target,steer]=targets[i];
        // A9 includes a low-speed reversing manoeuvre. Use the same
        // stopped-vehicle interlock and pedal mapping as the wheel driver.
        float sign=target<0.f?-1.f:1.f;
        float error=std::abs(target)-p.groundSpeed();
        integral=std::clamp(integral+error/rate,-.35f,.35f);
        if(std::abs(target)<.05f) integral=0;
        auto next=std::min(i+12,targets.size()-1);
        auto prev=i>12?i-12:0;
        float ramp=step<0?0.f:sign*(targets[next].speed-targets[prev].speed)*rate/float(next-prev);
        float accel=std::clamp(ramp,-5.f,4.f)+6.1f*error+9.f*integral;
        Controls input;
        input.rack=true;
        input.reverse=target<0;
        input.steer=step<0?0.f:-steer/.552f;
        input.throttle=saturate(accel/7.f);
        input.brake=saturate(-accel/11.f);
        if(p.impact || p.tumble.active || std::max(std::abs(p.position.x),std::abs(p.position.y))>3000)
            throw std::runtime_error("Handling pad exceeded");
        if(step<0) {car.step(input);continue;}
        float effort=feedback.sample(p,.25f,float(FixedClock::period));
        std::printf("%zu,%.7f,%.7f,%.7f,%.7f,%.7f,%.7f,%.7f,%.7f,%.7f,%.7f,%.4f",i,p.speed<0?-p.groundSpeed():p.groundSpeed(),
                    -p.steer,-p.yawRate,-p.lateralG*9.80665f,p.longitudinalG*9.80665f,effort,
                    p.wheels[0].slip,p.wheels[1].slip,p.wheels[2].slip,p.wheels[3].slip,p.wheels[0].tireC);
        if(sensors) {
            auto from=rearVelocity(p);
            auto forward=direction(p.heading);
            car.step(input);
            V2 left=-rightOf(simd_normalize(forward+direction(p.heading)));
            std::printf(",%.7f",simd_dot(rearVelocity(p)-from,left)*rate);
        } else car.step(input);
        std::putchar('\n');
    }
}
}
int main(int argc,char** argv) try {
    bool touring=false,sensors=false;
    for(int i=2;i<argc;++i) {
        std::string_view flag(argv[i]);
        if(flag=="--touring" && !touring) touring=true;
        else if(flag=="--sensors" && !sensors) sensors=true;
        else throw std::runtime_error("Unexpected or repeated option");
    }
    if(argc>=2) for(auto model:cars) if(std::string_view(argv[1])==spec(model).id) {
        replay(model,touring?Compound::touring:Compound::road,sensors);
        return 0;
    }
    std::fprintf(stderr,"Usage: rack_trace arco|bruma|cala|filo [--touring] [--sensors] < rack.csv > response.csv\n");
    return 1;
} catch(const std::exception& e) {
    std::fprintf(stderr,"rack_trace: %s\n",e.what());
    return 1;
}
