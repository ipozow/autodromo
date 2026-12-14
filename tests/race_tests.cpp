#include "sim/Simulation.hpp"
#include "Check.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <string_view>
#include <thread>
using namespace autodromo;
namespace {
constexpr SessionConfig sprint{Discipline::race,1,1};

void contacts(const Track& track) {
    Vehicle a(track),b(track,Car::filo);
    a.reset(-6);b.reset(-1);
    CHECK(!a.resolveContact(b));
    float initial=0;
    bool touched=false;
    for(int i=0;i<FixedClock::hz*2 && !touched;++i) {
        a.step({1});b.step({.brake=1});
        initial=a.state().speed;
        touched=a.resolveContact(b);
    }
    CHECK(touched && b.state().speed>.1f && a.state().speed<initial && a.state().impact>0);
    CHECK(simd_distance(a.state().position,b.state().position)>4.4f);
    CHECK(!a.resolveContact(b));
    a.reset(-42,.5f);b.reset(-42,2.f);
    CHECK(a.resolveContact(b));
    CHECK(simd_distance(a.state().position,b.state().position)>1.98f);
}

void lightsAndGates(const Track& track) {
    LapRun session(track,-43,true,{},Car::bruma,0,sprint);
    const auto start=session.field();
    CHECK(start.countdown() && start.position==4 && start.seconds==-3 && start.startSignal()==1);
    CHECK(session.trial.read().phase==TrialPhase::practice);
    for(int i=0;i<Race::startTicks;++i) session.step({1});
    auto r=session.field();
    CHECK(r.phase==RacePhase::racing && r.seconds==0 && session.car.state().speed==0 && r.startSignal()==4);
    CHECK(start.entries[0].progress==r.entries[0].progress);
    for(int i=0;i<FixedClock::hz*5;++i) session.step({1});
    CHECK(session.field().entries[0].progress>1 && !session.field().complete());
    // Simulate a U-turn across the seam. Crossing the same gate in the
    // forward direction again cannot satisfy a complete lap.
    session.car.reset(-30);
    session.step({.brake=1});
    CHECK(session.field().wrongWay && session.field().entries[0].lap==1);
    session.car.reset(8);
    session.step({});
    CHECK(session.field().entries[0].lap==1 && !session.field().complete());
    float old=session.field().entries[0].progress;
    session.recover();
    CHECK(session.field().entries[0].progress<=old+.001);
}

void winFromFourth(const Track& track) {
    // Use the independent time-trial controller to give the player a
    // different line and pace. Only the player's control inputs change.
    LapRun run(track,-43,false,{},Car::cala,0,{Discipline::race,1,0});
    CHECK(run.field().position==4);
    for(int i=0;i<FixedClock::hz*140;++i) {
        run.step(run.car.benchmarkInput());
        if(i%24==0 && run.field().complete()) break;
    }
    auto finish=run.field();
    CHECK(finish.complete() && finish.position==1 && finish.order[0]==0);
    CHECK(finish.entries[0].finish==finish.seconds && finish.entries[0].best==finish.seconds);
    for(unsigned id=1;id<fieldSize;++id) {
        auto& other=finish.entries[id];
        CHECK(!other.finish && other.progress<track.length());
    }
}

unsigned race(const Track& track,Car model,SessionConfig rules) {
    LapRun session(track,-43,false,{},model,0,rules);
    int position=4,changes=0;
    unsigned intervals=0,tyrePeak=0;
    RivalTrails traffic;
    std::array<TireTrail::Segment,TireTrail::maxSegments> segments;
    auto grid=startingGrid(track.id());
    auto field=session.field();
    std::array<unsigned,cars.size()> roster{};
    for(unsigned k=0;k<fieldSize;++k) {
        auto id=field.order[k];
        ++roster[unsigned(field.entries[id].model)];
        auto pose=id?field.opponents[id-1]:session.car.state();
        auto expected=track.at(grid.station(k)).at(grid.offset(k));
        CHECK(simd_distance(pose.position,expected)<.002f);
    }
    CHECK(field.entries[0].model==model && field.mixed==rules.mixed);
    for(auto car:cars) CHECK(roster[unsigned(car)]==(rules.mixed?2:car==model?fieldSize:0));
    std::array<unsigned,fieldSize> previousLap{};
    for(int i=0;i<FixedClock::hz*370*int(rules.laps);++i) {
        session.step();
        if(i%13) continue;
        field=session.field();
        if(i%65==0) {
            session.race->readTrails(traffic);
            unsigned marks=0;
            for(auto& trail:traffic) if(trail) {
                unsigned n=trail->encode(segments);
                for(unsigned j=0;j<n;++j) {
                    auto& point=segments[j];
                    CHECK(point.a.w*point.b.w>0 && point.stamp.x>=0 && point.stamp.x<2);
                }
                marks+=n;
            }
            tyrePeak=std::max(tyrePeak,marks);
        }
        CHECK(field.position>=1 && field.position<=fieldSize && field.order[field.position-1]==0);
        CHECK(!field.wrongWay && std::isfinite(field.seconds));
        if(int(field.position)!=position) ++changes;
        position=int(field.position);
        unsigned mask=0;
        for(auto id:field.order) {
            CHECK(id<fieldSize && !(mask&(1u<<id)));
            mask|=1u<<id;
            const auto& e=field.entries[id];
            CHECK(std::isfinite(e.station) && std::isfinite(e.progress) && std::isfinite(e.last));
            CHECK(e.lap>=1 && e.lap<=rules.laps && e.lap>=previousLap[id] && e.lap<=previousLap[id]+1);
            previousLap[id]=e.lap;
            CHECK(e.finish>=0 && e.finish<=std::max(0.,field.seconds+.00001));
            if(e.interval) {
                ++intervals;
                CHECK(!e.lapsApart && std::abs(e.interval)<field.seconds+.001);
                CHECK((e.progress-field.entries[0].progress)*e.interval<0);
            }
        }
        if(field.complete()) break;
    }
    auto e=field.entries[0];
    std::printf("%s | %s | %s | %s | %u %s | P%u in %.3f | %d changes | %u contacts, %u recoveries, %u peak tyre segments\n",
        track.name(),spec(model).name,rules.difficulty(),rules.lineup(),rules.laps,
        rules.laps==1?"lap":"laps",field.position,e.finish,changes,
        session.race->contacts(),session.race->recoveries(),tyrePeak);
    CHECK(field.complete() && e.finish>50 && e.lap==rules.laps && e.best>0 && e.best<=e.last);
    CHECK(changes>0 && intervals>200 && session.race->recoveries()==0);
    CHECK(session.trial.read().best==0 && session.trial.lap()==0);
    for(unsigned k=1;k<fieldSize;++k) {
        const auto& a=field.entries[field.order[k-1]];
        const auto& b=field.entries[field.order[k]];
        if(b.finish) CHECK(a.finish>0 && a.finish<=b.finish);
        else CHECK(a.progress>=b.progress);
    }
    auto positionAtFinish=session.car.state().position;
    session.recover();
    for(int k=0;k<240;k++) session.step({1});
    CHECK(session.field().seconds==field.seconds && simd_distance(session.car.state().position,positionAtFinish)==0);
    return tyrePeak;
}

double stalledGrid(const Track& track,Car model,unsigned difficulty,bool mixed=false) {
    Vehicle car(track,model);
    Race demo(track,car,{Discipline::race,1,difficulty,mixed});
    for(int i=0;i<FixedClock::hz*350;++i) {
        demo.step({.brake=1});
        if(i%60) continue;
        auto field=demo.read();
        if(field.entries[field.order[rivals-1]].finish>0) {
            CHECK(field.position==fieldSize && !field.complete());
            for(unsigned k=1;k<=rivals;++k) CHECK(field.entries[k].finish>0);
            CHECK(demo.recoveries()==0);
            return field.entries[field.order[0]].finish;
        }
    }
    CHECK(false);
    return 0;
}
void worker(const Track& track) {
    Simulation sim(track,true,-43,true,false,{},0,4,false,Car::bruma,0,sprint);
    auto before=sim.read();
    CHECK(before.race.active() && before.race.seconds==1);
    sim.controls({},false);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    sim.controls({},true);
    auto paused=sim.read();
    CHECK(paused.race.seconds>before.race.seconds && paused.ticks);
    std::this_thread::sleep_for(std::chrono::milliseconds(12));
    CHECK(paused.race.seconds==sim.read().race.seconds);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    if(argc==3 && std::string_view(argv[2])=="matrix") {
        unsigned count=0;
        for(auto id:circuits) {
            Track track(id,argv[1]);
            for(auto car:cars) for(bool mixed:{false,true})
                for(unsigned level:{0u,1u,2u}) for(unsigned laps:{1u,3u,5u}) {
                    race(track,car,{Discipline::race,laps,level,mixed});
                    ++count;
                }
        }
        std::printf("Passed %u complete scripted races.\n",count);
        return 0;
    }
    CHECK(argc==2 || std::string_view(argv[2])=="all");
    Track coast;
    contacts(coast);
    winFromFourth(coast);
    lightsAndGates(coast);
    worker(coast);
    for(auto id:circuits) {
        Track track(id,argv[1]);
        // These fixtures include sustained slip. Clean laps, such as the first
        // lap at Bahía Clara, need not leave visible rubber on the road.
        auto tyrePeak=race(track,Car::bruma,{Discipline::race,id==Circuit::bahia?3u:1u,1});
        CHECK(tyrePeak>1);
        if(argc==3) {
            for(bool mixed:{false,true}) for(auto model:cars) {
                auto slow=stalledGrid(track,model,0,mixed),middle=stalledGrid(track,model,1,mixed),fast=stalledGrid(track,model,2,mixed);
                std::printf("%s | %s | %s | leaders %.2f / %.2f / %.2f\n",track.name(),spec(model).name,
                            mixed?"mixed":"one-make",slow,middle,fast);
                CHECK(slow>middle && middle>fast);
            }
            race(track,Car::filo,{Discipline::race,5,2,true});
        } else if(id==Circuit::spa) {
            stalledGrid(track,Car::filo,1);
            race(track,Car::bruma,{Discipline::race,1,1,true});
        }
    }
    std::puts("Race lights, overtakes, car contact, reverse gate, recovery, difficulty, frozen results and worker passed.");
}
