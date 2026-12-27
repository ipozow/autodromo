#include "Check.hpp"
#include "sim/LapRun.hpp"
#include "app/DriveSound.hpp"
#include <cstdio>
using namespace autodromo;

struct Result { double sprint{},stop{},mount{},bay{}; };
double lap(const Track& track,Car model) {
    LapRun drive(track,-43,true,{},model);
    for(unsigned i=0;i<400*FixedClock::hz && drive.trial.lap()<2;i++) {
        drive.step();
        const auto& p=drive.car.state();
        CHECK(std::isfinite(p.speed) && p.gear>=1 && p.gear<=6);
        CHECK(p.impact<.1);
    }
    auto trial=drive.trial.read();
    CHECK(trial.lap==2 && trial.last>0 && trial.last==trial.best && trial.hasGhost);
    return trial.last;
}

Result measure(Car model,const Track& flat,const Track& mount) {
    Vehicle car(flat,model);
    CHECK(car.model()==model);
    const auto& data=spec(model);
    float sum=0;
    for(auto w:car.state().wheels) sum+=w.load;
    CHECK(std::abs(sum-data.weight())<.003f);
    unsigned ticks=0;
    while(car.state().kmh()<100 && ticks<15*FixedClock::hz) {
        car.step({1});
        CHECK(car.state().impact==0);
        ++ticks;
    }
    CHECK(car.state().kmh()>=100);
    Result result;
    float before=car.previous().kmh();
    result.sprint=(ticks-1+(100.-before)/(car.state().kmh()-before))*FixedClock::period;
    ticks=0;
    while(car.state().speed>0 && ticks++<10*FixedClock::hz) {
        car.step({0,1});
        CHECK(car.state().impact==0);
        result.stop+=simd_distance(car.state().position,car.previous().position);
    }
    CHECK(car.state().speed==0 && result.stop>15 && result.stop<80);
    result.bay=lap(flat,model);
    result.mount=lap(mount,model);
    std::printf("%s | %.1f kW, %.0f Nm, %.0f kg | 0-100 %.3fs, stop %.2fm | Bahia %.3fs | Panorama %.3fs\n",
        data.name,data.peakKW(),data.peakTorque(),data.mass,result.sprint,result.stop,result.bay,result.mount);
    return result;
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    Track flat, mount(Circuit::panorama,argv[1]);
    std::array<Result,cars.size()> results{};
    std::array<std::array<float,8192>,cars.size()> waves{};
    for(auto model:cars) {
        results[unsigned(model)]=measure(model,flat,mount);
        Request r;
        r.car=model;
        r.pose.rpm=4500;
        r.pose.throttle=.8f;
        AudioControls controls;
        controls.publish(driveSound(r));
        auto sound=controls.sample();
        CHECK(sound.car==model);
        Synth engine;
        std::array<float,8192> right{};
        auto& left=waves[unsigned(model)];
        engine.render(left.data(),right.data(),unsigned(left.size()),sound);
        for(auto sample:left) CHECK(std::isfinite(sample) && std::abs(sample)<=1.f);
    }
    for(unsigned i=1;i<cars.size();i++) {
        CHECK(waves[i]!=waves[i-1]);
        if(spec(cars[i]).electric()) {
            const auto& ev=results[i];
            CHECK(ev.sprint<results[unsigned(Car::cala)].sprint);
            CHECK(ev.stop<results[unsigned(Car::cala)].stop);
            continue;
        }
        const auto& a=results[i-1];
        const auto& b=results[i];
        CHECK(a.sprint>b.sprint+.2);
        CHECK(a.stop>b.stop+1);
        CHECK(a.mount>b.mount);
        CHECK(a.bay>b.bay);
    }
}
