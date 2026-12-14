#pragma once
#include "TimeTrial.hpp"
#include "Race.hpp"
#include <stdexcept>

namespace autodromo {
// The capture utility and the offline benchmark drive the same dynamics and
// timing code as a player. No pose is set directly after the initial grid reset.
class LapRun {
public:
    Vehicle car;
    TimeTrial trial;
    std::optional<Race> race;
    unsigned ticks{};
    static constexpr int stride=FixedClock::hz/TireTrail::hz;
    static_assert(FixedClock::hz%TireTrail::hz==0);
    TireTrail trail;
    TrailSnapshot wake() const {return trail.snapshot(float(ticks%stride)/stride);}
    LapRun(const LapRun&)=delete;
    LapRun(const Track& track,float gridStation=-43,bool timed=true,std::filesystem::path records={},Car model=Car::bruma,DriverID driver=0,
           SessionConfig config={})
        :car(track,model),trial(track,timed && !config.racing(),std::move(records),driver,model),track_(track) {
        if(config.racing()) race.emplace(track,car,config);
        else car.reset(gridStation);
        trial.start(car.contact().road.distance);
    }
    void step() {
        if(race) return step(race->scriptedInput());
        bool follow=followLap_ && trial.lap()==followLap_;
        float s=car.contact().road.distance;
        // A different line and brake timing let automated captures exercise
        // nonzero corner deltas. They only affect throttle, steering and brake.
        auto input=follow?car.benchmarkInput(1.f+.022f*std::cos(s*.0154f),
                                            .68f*std::sin(.024f*s)) : car.benchmarkInput();
        if(follow && trial.read(GhostMode::hidden).elapsed<lift_) {
            input.throttle=0;
            input.brake=.62f;
        }
        step(input);
    }
    void step(Controls input) {
        if(race) race->step(input);
        else {car.step(input);trial.advance(car);}
        ++ticks;
        if(ticks%stride==0) trail.push(car.state(),track_,car.contact().segment);
    }
    RaceView field() const {return race?race->read():RaceView{};}
    void recover() {
        if(race) race->recover();
        else {
            car.reset(car.contact().road.distance);
            trial.recover(car.contact().road.distance);
        }
        trail.clear();
    }
    void seek(unsigned lap,double at,bool follow=false) {
        if(race && (lap || follow)) throw std::invalid_argument("Una carrera comienza en la parrilla");
        followLap_=follow?std::max(2u,lap):0;
        while(trial.lap()<lap) {
            if(ticks>FixedClock::hz*600*(lap+1))
                throw std::runtime_error("El piloto de prueba no pudo completar la vuelta");
            step();
        }
        auto extra=std::lround(at*FixedClock::hz);
        for(long i=0;i<extra;++i) step();
    }
private:
    const Track& track_;
    unsigned followLap_{};
    static constexpr double lift_=1.92;
};
}
