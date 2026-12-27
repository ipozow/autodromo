#pragma once
#include "TimeTrial.hpp"
#include "Race.hpp"
#include <cstdio>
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
        :car(track,model),trial(track,timed && config.timed(),records,driver,model,config.weather,config.aids),track_(track) {
        if(config.racing()) {
            race.emplace(track,car,config);
            if(driver && !records.empty()) {
                store_=std::move(records);
                key_={driver,model,track.id(),config.weather,config.aids};
                result_={newFinishId(),0,config.laps,config.level};
            }
        } else {
            car.setWeather(config.weather);
            car.setAids(config.aids);
            car.reset(gridStation);
        }
        trial.start(car.contact().road.distance);
    }
    ~LapRun(){retryAward(true);}
    void step() {
        if(race) {
            if(race->complete()) return;
            result_.id=0; // The test driver is never eligible for a payout.
            return step(race->scriptedInput());
        }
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
        if(race) {
            if(race->complete()) return;
            race->step(input);
            if(result_.id && race->complete()) {
                settle(race->read());
                retryAward();
            }
        } else {
            if(retired()) return;
            car.step(input);
            if(car.state().damage.wrecked()) {
                if(!wreckTicks_++) trial.recover(car.contact().road.distance);
            } else trial.advance(car);
        }
        ++ticks;
        if(ticks%stride==0 && (!race || !race->pending()))
            trail.push(car.state(),track_,car.contact().segment,car.weather());
    }
    bool retired() const {return wreckTicks_>=2*FixedClock::hz;}
    RaceView field() const {
        if(!race) return {};
        auto view=race->read();
        view.reward=receipt_.reward;
        view.reputationAfter=receipt_.reputationAfter;
        view.saveFailed=saveFailed_;
        return view;
    }
    // Only a classified, unpaid finish has both fields. Keep the event,
    // driver and final standing unchanged through every failed attempt.
    void retryAward(bool closing=false) noexcept {
        // Closing on the line must use the same order as waiting for
        // every remaining challenger in the classification interval.
        if(closing && result_.id && race && race->pending()) {
            // Bound shutdown when repeated cuts or a blocked rival leave
            // a long wait. Never pay a projected or provisional position.
            for(unsigned i=0;i<120*FixedClock::hz && race->pending();++i)
                race->step({});
            if(race->pending()) {result_.id=0;return;}
            settle(race->read());
        }
        if(!result_.id || !result_.position) return;
        try {
            auto wait=closing?RecordBook::LockWait::shutdown:RecordBook::LockWait::none;
            receipt_=RecordBook(store_,wait).awardRaceWithReceipt(key_,result_);
            saveFailed_=false;
        } catch(const std::exception& e) {
            saveFailed_=true;
            if(closing) std::fprintf(stderr,"Resultado de carrera: %s\n",e.what());
        }
        // Simulation performs its last attempt on the worker before join.
        // Standalone runs get the same guarantee in their destructor.
        if(!saveFailed_ || closing) result_.id=0;
    }
    void recover() {
        if(car.state().damage.wrecked() || (race && race->pending())) return;
        if(race) race->recover();
        else {
            car.recover(car.contact().road.distance);
            trial.recover(car.contact().road.distance);
        }
        trail.clear();
    }
    void seek(unsigned lap,double at,bool follow=false) {
        if(race && (lap || follow)) throw std::invalid_argument("Una carrera comienza en la parrilla");
        followLap_=follow?std::max(2u,lap):0;
        while(trial.lap()<lap) {
            if(retired() || ticks>FixedClock::hz*600*(lap+1))
                throw std::runtime_error("El piloto de prueba no pudo completar la vuelta");
            step();
        }
        auto extra=std::lround(at*FixedClock::hz);
        for(long i=0;i<extra;++i) step();
    }
private:
    const Track& track_;
    unsigned wreckTicks_{};
    std::filesystem::path store_;
    RecordKey key_{};
    RaceFinish result_{};
    AwardReceipt receipt_;
    bool saveFailed_{};
    void settle(const RaceView& final) {
        if(final.entries[0].retired || !final.entries[0].finish) return;
        result_.position=final.position;
        result_.seconds=final.entries[0].finish;
        result_.clean=final.clean;
    }
    unsigned followLap_{};
    static constexpr double lift_=1.92;
};
}
