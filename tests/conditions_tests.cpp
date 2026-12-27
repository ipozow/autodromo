#include "Check.hpp"
#include "sim/LapRun.hpp"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <unistd.h>

using namespace autodromo;
namespace fs=std::filesystem;
namespace {
void profiles(const Track& track) {
    RacingLine line(track);
    for(Car car:cars) {
        float last=0;
        for(auto weather:{Weather::dry,Weather::rain,Weather::storm}) {
            auto limits=line.speeds(car,driverSkills[1],weather);
            CHECK(limits.size()==line.points().size());
            float time=0;
            for(size_t i=0;i<limits.size();++i) {
                auto limit=limits[i];
                CHECK(std::isfinite(limit.free) && std::isfinite(limit.traffic));
                CHECK(limit.free>=5 && limit.traffic>=5);
                time+=line.points()[i].distance/limit.free;
            }
            CHECK(time>last);
            last=time;
        }
    }
}
void rewards(const fs::path& store) {
    Track track;
    RecordBook db(store);
    auto driver=db.active().id;
    auto other=db.create("Test").id;
    SessionConfig config{Discipline::race,1,0};
    auto live=[&] {
        LapRun session(track,-43,false,store,Car::cala,driver,config);
        CHECK(!session.field().reward.credits);
        for(int i=0;i<FixedClock::hz*140 && !session.race->complete();++i)
            session.step(session.car.benchmarkInput());
        auto end=session.field();
        CHECK(end.complete() && end.position==1 && !end.entries[0].retired);
        CHECK(!end.saveFailed && end.reward==raceReward({1,1,1,0,end.seconds,end.clean}));
        CHECK(end.reward.credits>lapReward().credits);
        auto career=db.career(driver);
        session.recover();
        for(int i=0;i<480;++i) session.step({1});
        CHECK(db.career(driver)==career);
        return end.reward;
    };
    auto first=live(),second=live();
    const auto c=db.career(driver);
    CHECK(c.wins==2 && c.podiums==2 && c.races==2 && !c.laps);
    CHECK(c.credits==first.credits+second.credits && c.reputation==first.reputation+second.reputation);
    CHECK(db.career(other)==Career{});
    {
        LapRun test(track,-43,true,store,Car::cala,driver,config);
        for(int i=0;i<FixedClock::hz*140 && !test.race->complete();++i) test.step();
        CHECK(test.field().complete() && !test.field().reward.credits);
    }
    {
        LapRun practice(track,-43,true,store,Car::bruma,driver,{Discipline::practice});
        for(int i=0;i<FixedClock::hz*105;++i) practice.step();
        CHECK(practice.trial.read().phase==TrialPhase::practice);
    }
    CHECK(db.career(driver)==c);
}
void crashes(const fs::path& store,const fs::path& assets) {
    RecordBook db(store);
    auto driver=db.active().id;
    const auto before=db.career(driver);
    Track spa(Circuit::spa,assets);
    for(auto mode:{Discipline::timeTrial,Discipline::practice,Discipline::race}) {
        // Full throttle with no steering into La Source, using the
        // physical barrier and ordinary vehicle inputs, no pose writes.
        LapRun session(spa,-43,true,store,Car::cala,driver,{mode,1,1});
        for(int i=0;i<FixedClock::hz*24 && !session.car.state().damage.wrecked();++i) session.step({1});
        CHECK(session.car.state().damage.wrecked());
        auto strike=session.car.state().strike;
        CHECK(strike.active() && strike.peakDeltaV>=strike.deltaV);
        CHECK(std::abs(simd_length(strike.normal)-1.f)<.002f);
        CHECK(simd_distance(strike.origin,session.car.state().position)<2.6f);
        CHECK(std::abs(simd_dot(strike.normal,strike.carry))<.002f);
        auto at=session.car.state().position;
        session.recover();
        CHECK(session.car.state().damage.wrecked() && simd_distance(session.car.state().position,at)==0);
        for(int i=0;i<FixedClock::hz*3;++i) session.step({1});
        if(mode==Discipline::race) {
            auto f=session.field();
            CHECK(f.complete() && f.entries[0].retired && !f.entries[0].finish && !f.clean);
            CHECK(!f.reward.credits && !f.saveFailed);
        } else CHECK(session.retired());
        auto frozen=session.car.state().position;
        // The Cala rebounds into the barrier a second time within two
        // seconds. This lighter strike must leave the peak reading intact.
        auto& rebound=session.car.state().strike;
        CHECK(rebound.peakDeltaV==strike.peakDeltaV && rebound.deltaV<strike.deltaV);
        CHECK(simd_distance(rebound.origin,strike.origin)>2.f);
        auto continuation=session.car;
        for(int i=0;i<FixedClock::hz*4;++i) continuation.step({.brake=1});
        CHECK(!continuation.state().strike.active());
        for(int i=0;i<100;++i) session.step({1});
        CHECK(simd_distance(frozen,session.car.state().position)==0);
        session.trial.flush();
    }
    CHECK(db.career(driver)==before);
    CHECK(db.history({driver,Car::cala,Circuit::spa}).total==0);
    Track mount(Circuit::panorama,assets);
    LapRun graze(mount,-43,true,store,Car::arco,driver);
    for(int step=0;step<FixedClock::hz*20 && !graze.car.state().damage.peak();++step) graze.step({1});
    auto p=graze.car.state();
    CHECK(!p.damage.wrecked() && p.damage.peak()>0 && p.battery<1);
    graze.recover();
    CHECK(!graze.car.state().strike.active() && graze.car.state().strike.peakDeltaV==p.strike.peakDeltaV);
    CHECK(graze.car.state().damage==p.damage && graze.car.state().battery==p.battery);
    CHECK(graze.trial.read().phase==TrialPhase::invalid);
}
void sprayAndWiping(const fs::path& assets) {
    // The clock advances between strokes, including the time the motor
    // is parked. Both solutions at each point must agree with the blade.
    for(bool storm:{false,true}) {
        float hold=1.f/wiperClock::drive(storm);
        for(int i=1;i<100;++i) {
            float visit=i*.005f;
            float angle=.5f-.5f*std::cos(tau*visit);
            for(float t:{visit/wiperClock::drive(storm),(1.f-visit)/wiperClock::drive(storm)}) {
                CHECK(wiperClock::sincePass(t,visit,storm)<.00001f);
                CHECK(std::abs(.5f-.5f*std::cos(tau*wiperClock::phase(t,storm))-angle)<.00001f);
            }
            float atRest=wiperClock::sincePass(hold,visit,storm);
            float beforeStart=wiperClock::sincePass(1.f,visit,storm);
            CHECK(std::abs((beforeStart-atRest)*wiperClock::hz(storm)-(1.f-hold))<.00001f);
            CHECK(std::abs(beforeStart-wiperClock::sincePass(0,visit,storm))<.00001f);
        }
    }
    // A short burst must remain on unwiped glass after the sound ends.
    SprayMeter meter;
    constexpr int last=FixedClock::hz/TireTrail::hz-1;
    for(int i=0;i<=spray::full;++i) meter.push(V2{.75f,.25f});
    auto s=meter.sample(last);
    CHECK(simd_distance(s.rate,V2{.75f,.25f})<.00001f);
    for(int i=0;i<=1400;++i) {
        float t=i*.001f;
        CHECK(std::abs(spray::collected(s.left,t)-.75f*t)<.00001f);
        CHECK(std::abs(spray::collected(s.right,t)-.25f*t)<.00001f);
    }
    for(int i=0;i<spray::recent;++i) meter.push({});
    s=meter.sample(last);
    CHECK(!simd_length_squared(s.rate) && s.left.x==0.f && s.left.w>.90f);
    for(int i=spray::recent;i<spray::full;++i) meter.push({});
    s=meter.sample(last);
    CHECK(!simd_length_squared(s.left) && !simd_length_squared(s.right));

    // Select a single wet pass on the Spa straight. The left side
    // enters a rival's wake first. Repeat from the same grid in the dry.
    Track track(Circuit::spa,assets);
    for(auto weather:{Weather::dry,Weather::storm}) {
        LapRun run(track,-43,false,{},Car::arco,0,{Discipline::race,1,1,true,weather});
        run.seek(0,12.44);
        auto view=run.field();
        const auto& p=view.spray;
        if(weather==Weather::dry) {
            CHECK(!simd_length_squared(p.rate) && !simd_length_squared(p.left));
            continue;
        }
        CHECK(p.rate.x>.20f && p.rate.y<p.rate.x*.35f);
        CHECK(p.left.w>p.right.w && p.left.y>0);
        CHECK(simd_distance(run.field().spray.rate,p.rate)==0.f);
        auto midpoint=interpolateRace(RaceView{.phase=RacePhase::racing},view,.5f);
        CHECK(simd_distance(midpoint.spray.rate,.5f*p.rate)<.00001f);
        RivalTrails marks{};
        run.race->readTrails(marks);
        std::array<TireTrail,rivals> trails{};
        for(unsigned i=0;i<rivals;++i) if(marks[i]) trails[i]=*marks[i];
        Pose car=run.car.state();
        CHECK(SprayMeter::measure(car,Car::arco,trails).x>.1f);
        car.height+=5.f;
        CHECK(!simd_length_squared(SprayMeter::measure(car,Car::arco,trails)));
        car.height-=5.f;
        car.speed=0;
        CHECK(!simd_length_squared(SprayMeter::measure(car,Car::arco,trails)));
        std::printf("Arco E passing spray | left %.3f right %.3f\n",p.rate.x,p.rate.y);
    }
}
bool run(const Track& track,Car model,SessionConfig config) {
    LapRun session(track,-43,false,{},model,0,config);
    float peak=0;
    int ticks=0;
    for(;ticks<FixedClock::hz*410*int(config.laps) && !session.race->complete();++ticks) {
        session.step();
        if(ticks%60==0) {
            auto field=session.field();
            for(auto& p:field.opponents) peak=std::max(peak,p.damage.peak());
        }
    }
    auto f=session.field();
    unsigned retired=0;
    for(auto& entry:f.entries) retired+=entry.retired;
    bool passed=f.complete() && f.entries[0].finish>0 && !retired && !session.race->recoveries();
    std::printf("%s %s %s | %s %s %uL | %.3fs | %u contact steps, %u recoveries, %u DNF, %.3f peak AI damage | %s\n",
        track.name(),spec(model).id,weatherTitle(config.weather),config.lineup(),config.difficulty(),config.laps,
        f.entries[0].finish,session.race->contacts(),session.race->recoveries(),retired,peak,passed?"PASS":"FAIL");
    std::fflush(stdout);
    return passed;
}
}
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    if(argc==3) {
        auto suite=std::string_view(argv[2]);
        CHECK(suite=="matrix" || suite=="3" || suite=="5");
        unsigned laps=suite=="5"?5:suite=="3"?3:1,failed=0;
        for(auto id:circuits) {
            Track track(id,argv[1]);
            for(auto car:cars) for(bool mixed:{false,true}) for(auto weather:{Weather::dry,Weather::rain,Weather::storm})
                for(unsigned level=0;level<driverSkills.size();++level)
                    failed+=!run(track,car,{Discipline::race,laps,level,mixed,weather});
        }
        CHECK(!failed);
        return 0;
    }
    auto temp=fs::temp_directory_path()/("ad-conditions-"+std::to_string(getpid()));
    CHECK(fs::create_directory(temp));
    rewards(temp);
    crashes(temp,argv[1]);
    sprayAndWiping(argv[1]);
    for(auto id:circuits) {
        Track track(id,argv[1]);
        profiles(track);
        CHECK(run(track,Car::arco,{Discipline::race,1,2,true,Weather::rain}));
        CHECK(run(track,Car::filo,{Discipline::race,1,2,false,Weather::storm}));
    }
    fs::remove_all(temp);
}
