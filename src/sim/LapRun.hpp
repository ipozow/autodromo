#pragma once
#include "TimeTrial.hpp"
#include "Race.hpp"
#include "Rubber.hpp"
#include "Broadcast.hpp"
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
    RubberHistory rubber;
    RaceTape tape;
    TrailSnapshot wake() const {return trail.snapshot(float(ticks%stride)/stride);}
    LapRun(const LapRun&)=delete;
    LapRun(const Track& track,float gridStation=-43,bool timed=true,std::filesystem::path records={},Car model=Car::bruma,DriverID driver=0,
           SessionConfig config={},const SharedLap* opponent=nullptr)
        :car(track,model),trial(track,timed && config.timed(),records,driver,model,config.weather,config.aids,config.event),track_(track),changing_(config.changing()) {
        if(config.racing()) {
            race.emplace(track,car,config);
            if(driver && !records.empty()) {
                store_=std::move(records);
                key_={driver,model,track.id(),config.weather,config.aids};
                result_={newFinishId(),0,config.laps,config.level};
                result_.campaign=config.event;
                result_.sporting=config.weekend.stewards;
            }
        } else {
            // Personal bests and shared ghosts use the standard chassis.
            car.setSetup(config.timed()?config.setup.stock():config.setup);
            car.setWeather(config.weather);
            car.setAids(config.aids);
            car.reset(gridStation);
        }
        if(timed && config.timed() && opponent && !trial.challenge(*opponent))
            throw std::invalid_argument("Fantasma incompatible con esta sesión");
        trial.start(car,gridStation);
        tape.record(car,trail,race?&*race:nullptr,0);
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
            bool interrupted=race->qualifying() || race->servicing();
            race->step(input);
            if((interrupted && !race->qualifying() && !race->servicing()) ||
               (!interrupted && race->servicing())) {
                trail.clear();
                rubber.interrupt(0);
            }
            if(result_.id && race->complete()) {
                settle(race->read());
                retryAward();
            }
        } else {
            if(retired()) return;
            if(changing_) car.setFilm(climateAt(car.weather(),true,(ticks+1)*float(FixedClock::period)).film);
            car.step(input);
            if(car.state().damage.wrecked()) {
                if(!wreckTicks_++) trial.recover(car.contact().road.distance);
            } else if(car.state().stranded(car.model())) {
                if(!strandedTicks_++) trial.recover(car.contact().road.distance);
            } else {
                strandedTicks_=0;
                trial.advance(car,input);
            }
        }
        ++ticks;
        if(ticks%stride==0 && (!race || !race->pending())) {
            trail.push(car.state(),track_,car.contact().segment,car.film());
            static_assert(fieldSize==6);
            unsigned count=race && !race->qualifying()?fieldSize:1;
            for(unsigned i=0;i<count;++i) {
                const Vehicle& v=i?race->participant(i):car;
                rubber.trace(i,track_,v.contact().segment,v.state(),v.film(),ticks*float(FixedClock::period));
            }
        }
        if(ticks%stride==0 || (race?race->complete():retired())) tape.record(car,trail,race?&*race:nullptr,ticks);
    }
    bool retired() const {
        return wreckTicks_>=(car.state().tumble.active?5:2)*FixedClock::hz || strandedTicks_>=2*FixedClock::hz;
    }
    RaceView field() const {
        if(!race) return {};
        auto view=race->read();
        view.reward=receipt_.reward;
        view.sport=receipt_.sport;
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
        rubber.interrupt(0);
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
    const bool changing_;
    unsigned wreckTicks_{},strandedTicks_{};
    std::filesystem::path store_;
    RecordKey key_{};
    RaceFinish result_{};
    AwardReceipt receipt_;
    bool saveFailed_{};
    void settle(const RaceView& final) {
        if(final.entries[0].retired || !final.entries[0].finish) return;
        result_.position=final.position;
        result_.order=final.order;
        result_.seconds=final.entries[0].finish;
        result_.clean=final.clean;
    }
    unsigned followLap_{};
    static constexpr double lift_=1.92;
};
}
