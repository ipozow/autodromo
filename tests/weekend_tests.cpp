#include "Check.hpp"
#include "sim/LapRun.hpp"

using namespace autodromo;

namespace {
constexpr int hz=FixedClock::hz;
SessionConfig weekend() {
    SessionConfig s{Discipline::race,3,1};
    s.weekend={true,true,true,true};
    return s;
}
void meeting(const Track& t,Car model) {
    LapRun run(t,-43,false,{},model,0,weekend());
    CHECK(run.field().qualifying() && run.field().formation);
    unsigned seen=0;
    bool box=false,grid=false;
    std::array<unsigned,fieldSize> provisional{};
    bool recorded=false;
    for(int i=0;i<1200*hz && !run.race->complete();++i) {
        run.step();
        if(i%24) continue;
        auto r=run.field();
        CHECK(r.position>=1 && r.position<=fieldSize);
        if(r.qualifying()) {
            for(unsigned j=1;j<fieldSize;++j) CHECK(!r.onTrack(j));
            if(r.qualifyingSplit(3).posted==fieldSize) {
                auto split=r.qualifyingSplit(3);
                CHECK(split.compared() && r.position==split.position);
                CHECK(r.entries[r.order[0]].qualifyingTime<=r.entries[0].qualifyingTime);
                provisional=r.order;
                recorded=true;
            }
        } else if(!grid && r.countdown()) {
            grid=true;
            CHECK(recorded && r.order==provisional);
            for(unsigned k=0;k<fieldSize;++k) {
                auto id=r.order[k];
                auto& e=r.entries[id];
                CHECK(e.qualifyingTime>15 && e.grid==k+1 && !e.invalidTime);
                CHECK(e.atGate(1)>1 && e.atGate(2)>e.atGate(1) && e.qualifyingTime>e.atGate(2));
                CHECK(e.atGate(3)==e.qualifyingTime && e.lastGate()==3);
                if(k) CHECK(e.qualifyingTime>=r.entries[r.order[k-1]].qualifyingTime);
                CHECK(division(model)==division(e.model));
            }
        }
        if(r.entries[0].inPit) {
            CHECK(run.car.state().groundSpeed()<.1f);
            box=true;
        }
        for(auto& e:r.entries) seen=std::max(e.mistakes,seen);
    }
    auto r=run.field();
    CHECK(seen && box && grid && r.complete() && r.entries[0].finish>0);
    for(auto& e:r.entries) CHECK(e.stops==1 && !e.missedStop && !e.retired);
    CHECK(!r.entries[0].sportingPenalty);
}

void qualifyingSetup(const Track& track) {
    auto config=weekend();
    config.level=2;
    config.laps=5;
    for(auto model:cars) for(bool tuned:{false,true}) {
        config.setup=tuned
            ?Setup{.springs=1,.wing=2,.pressure=195,.fuel=7,.upgrades=7,.compound=Compound::soft,
                   .tune={1,-1,1,1,-1,-1,1,2}}:Setup{};
        Vehicle player(track,model);
        Race race(track,player,config);
        auto field=race.read();
        CHECK(field.qualifying() && field.entries[0].compound==config.setup.compound);
        for(unsigned i=1;i<fieldSize;++i) CHECK(field.entries[i].compound==Compound::soft);
        for(int tick=0;tick<430*hz && race.qualifying();++tick) race.step(race.scriptedInput());
        field=race.read();
        CHECK(field.countdown() && !race.contacts() && !race.recoveries());
        CHECK(field.entries[0].compound==config.setup.compound && !player.state().worstWear());
        for(unsigned i=0;i<fieldSize;++i) {
            auto& e=field.entries[i];
            CHECK(!e.invalidTime && e.lastGate()==3 && e.qualifyingTime>20 && e.qualifyingTime<350);
            CHECK(e.atGate(1)<e.atGate(2) && e.atGate(2)<e.qualifyingTime);
            if(i) {
                auto expected=track.length()*e.stopLap>10400?Compound::endurance:Compound::soft;
                CHECK(race.participant(i).setup().compound==expected && e.compound==expected);
                CHECK(!race.participant(i).state().worstWear());
            }
        }
    }
    config.weather=Weather::storm;
    Vehicle player(track);
    Race rain(track,player,config);
    for(unsigned i=1;i<fieldSize;++i) CHECK(rain.read().entries[i].compound==Compound::rain);
}
void stopSequence(const Track& track,Car car,Weather weather) {
    auto s=weekend();
    s.weekend.pit=PitPlan::early;
    s.weekend.qualifying=false;
    s.weather=weather;
    LapRun run(track,-43,false,{},car,0,s);
    RaceView prev;
    unsigned transitions=0,simultaneous=0;
    const PitLane lane(track);
    for(int i=0;i<480*hz;++i) {
        auto old=prev.entries[0].pitPhase;
        if(old!=PitPhase::track) {
            // Repeated pit requests, reverse and recovery must not cancel
            // the supervised sequence or reset position in its middle.
            if(i%53==0) run.race->recover();
            run.step({.brake=1,.steer=1,.reverse=true,.shift=1,.clutch=1,.pit=bool(i&1)});
        } else run.step();
        auto now=run.field();
        auto& mine=now.entries[0];
        if(old!=mine.pitPhase) {
            CHECK((unsigned(old)+1)%6==unsigned(mine.pitPhase));
            ++transitions;
            if(mine.pitPhase==PitPhase::approach && !spec(car).electric())
                run.car.setSetup({.transmission=Transmission::clutch});
            if(mine.pitPhase==PitPhase::exit) {
                CHECK(mine.compound==run.car.setup().compound);
                auto target=weather==Weather::dry?(track.length()>5200?Compound::endurance:Compound::soft):Compound::rain;
                CHECK(mine.compound==target);
                CHECK(run.car.state().worstWear()<.001f);
                CHECK(spec(car).electric()?run.car.state().battery>.999f:run.car.state().fuelL>47.99f);
            }
            if(!mine.assisted()) break;
        }
        unsigned active=0;
        for(unsigned id=0;id<fieldSize;++id) {
            auto& e=now.entries[id];
            if(!e.assisted()) continue;
            const auto& v=run.race->participant(id);
            auto& p=v.state();
            float point=std::remainder(e.station,track.length());
            CHECK(simd_distance(p.position,v.previous().position)<.35f);
            if(point>=PitLane::limit && point<PitLane::blend) CHECK(p.kmh()<=60);
            if(e.inPit) {
                CHECK(e.pitPhase==PitPhase::stopped && now.onTrack(id));
                CHECK(p.groundSpeed()<.01f && e.serviceTotal>=12);
                CHECK(std::abs(v.contact().offset-lane.center(v.contact().road))<.43f);
                float nearest=100;
                for(unsigned j=0;j<PitLane::boxes;++j)
                    nearest=std::min(nearest,std::abs(point-PitLane::box(j)));
                CHECK(nearest<.45f);
            }
            if(e.pitPhase>=PitPhase::lane) ++active;
        }
        simultaneous=std::max(simultaneous,active);
        prev=now;
    }
    auto r=run.field();
    CHECK(simultaneous>1 && transitions==6 && !r.yellow && !r.entries[0].penalty);
    CHECK(r.entries[0].lap==2 && r.entries[0].stops==1 && !r.entries[0].assisted());
    CHECK(!run.race->recoveries() && !run.race->contacts());
    if(!spec(car).electric()) CHECK(run.car.setup().transmission==Transmission::clutch);
}
void movingFront(const Track& track) {
    for(Weather start:{Weather::dry,Weather::rain,Weather::storm}) {
        auto prev=climateAt(start,true,0);
        CHECK(prev.rain==wetness(start) && prev.film==wetness(start));
        for(int t=1;t<47500;++t) {
            float stamp=t*.01f;
            auto next=climateAt(start,true,stamp);
            CHECK(std::abs(next.film-prev.film)<.001f && next.film>=0 && next.film<=1);
            CHECK(std::abs(next.rain-prev.rain)<.001f && next.rain>=0 && next.rain<=1);
            CHECK(climateAt(start,false,stamp).film==wetness(start));
            prev=next;
        }
    }
    SessionConfig s{};
    s.weekend.changing=true;
    CHECK(s.climate(70).film==0);
    s.mode=Discipline::race;
    CHECK(s.climate(42).film<s.climate(42).rain);
    CHECK(s.climate(108).film>.5f && s.climate(108).wipers()==Weather::dry);
    CHECK(s.climate(192).film==0 && s.climate(70).rain==1);
    LapRun run(track,-43,false,{},Car::bruma,0,s);
    for(int i=1;i<600*hz && !run.race->complete();++i) {
        run.step();
        if(i%hz==0) CHECK(std::abs(run.car.film()-s.climate(i/hz).film)<.0001f);
    }
    CHECK(run.race->complete() && run.field().entries[0].finish>0);
    for(auto& entry:run.field().entries) CHECK(!entry.retired && entry.lap>=2);
}
void supplies(const Track& track) {
    auto s=weekend();
    s.setup.fuel=1;
    s.weekend.pit=PitPlan::late;
    LapRun run(track,-43,false,{},Car::filo,0,s);
    auto grid=run.field();
    CHECK(grid.range.shortOfTarget() && grid.range.critical());
    CHECK(grid.range.perLap>3 && grid.range.perLap<5 && grid.range.metres<2000);
    bool rolled=false,started=false;
    for(int tick=0;tick<hz*400 && !run.race->complete();++tick) {
        auto& p=run.car.state();
        if(run.race->qualifying() && p.depleted(Car::filo)) {
            if(p.kmh()>45) rolled=true;
            run.step({.brake=1});
        } else if(!run.race->qualifying() && !started) {
            started=true;
            CHECK(run.field().countdown() && run.field().entries[0].invalidTime);
            CHECK(run.field().position==fieldSize && p.fuelL==1);
            run.step();
        } else if(started && p.depleted(Car::filo)) {
            CHECK(!run.field().entries[0].retired && run.field().range.metres==0);
            if(p.groundSpeed()>.6f) CHECK(!p.stranded(Car::filo));
            run.step({.brake=1});
        } else run.step();
    }
    auto finish=run.field();
    auto& entry=finish.entries[0];
    CHECK(rolled && started && finish.complete() && entry.depleted && entry.retired);
    CHECK(!entry.finish && !finish.reward.credits && !finish.reward.reputation);
    CHECK(finish.range.critical() && !run.retired());
    Vehicle ev(track,Car::arco);
    Stint meter;
    meter.reset(ev,0.f);
    auto forecast=meter.estimate(ev,0,track.length(),track.length(),track.length()*5);
    CHECK(forecast.metres>50000 && forecast.metres<70000 && !forecast.shortOfTarget());
    CHECK(forecast.perLap>8 && forecast.perLap<11);
    s.mode=Discipline::practice;
    LapRun solo(track,-43,false,{},Car::filo,0,s);
    for(int tick=0;tick<hz*200 && !solo.retired();++tick) {
        if(solo.car.state().fuelL>0) solo.step();
        else solo.step({.brake=1});
    }
    CHECK(solo.retired() && solo.car.state().stranded(Car::filo));
    CHECK(!solo.car.state().damage.wrecked());
    ContactSeries scrape;
    CHECK(scrape.begin(0) && !scrape.begin(0) && !scrape.begin(1));
    for(unsigned i=2;i<200;++i) CHECK(!scrape.begin(i));
    CHECK(!scrape.begin(199+hz) && scrape.begin(200+2*hz));
}
void flags(const Track& track) {
    auto s=weekend();
    LapRun run(track,-43,false,{},Car::filo,0,s);
    run.step({.pit=true});
    for(int i=0;i<16*hz && run.race->qualifying();++i) run.step({});
    auto r=run.field();
    CHECK(r.countdown() && r.position==fieldSize && r.entries[0].invalidTime);
    CHECK(!r.entries[0].qualifyingTime && r.entries[0].grid==fieldSize);
    for(int i=0;i<12*hz;++i) run.step({});
    CHECK(run.field().yellow && run.field().culprit==0);
    CHECK(run.field().entries[0].choice==Compound::automatic);
    for(auto choice:{Compound::road,Compound::endurance,Compound::soft,Compound::touring,Compound::rain,Compound::automatic}) {
        run.step({.cycleTires=true});
        run.step({.cycleTires=true});
        run.step({});
        auto entry=run.field().entries[0];
        CHECK(entry.choice==choice && entry.compound==Compound::road);
        if(choice!=Compound::automatic) CHECK(entry.fitting==choice);
    }
    run.step({.pit=true});
    CHECK(run.field().entries[0].callPit);
    run.step({.pit=true});
    CHECK(run.field().entries[0].callPit);
    run.step({});
    run.step({.pit=true});
    CHECK(!run.field().entries[0].callPit);
    for(int i=0;i<30*hz;++i) run.step();
    CHECK(!run.field().yellow);
}
void sectors() {
    RaceView r;
    r.phase=RacePhase::qualifying;
    CHECK(!r.entries[0].lastGate() && !r.qualifyingSplit(0).elapsed);
    r.entries[0].qualifyingGates={28,48};
    r.entries[1].qualifyingGates={27,50};
    r.entries[2].qualifyingGates={26,46};
    r.entries[2].invalidTime=true;
    auto first=r.qualifyingSplit(1),second=r.qualifyingSplit(2);
    CHECK(first.position==2 && first.posted==2 && first.delta==1 && first.leader==1);
    CHECK(second.position==1 && second.posted==2 && second.delta==-2 && second.sector==20);
    r.entries[0].qualifyingTime=79;
    auto last=r.qualifyingSplit(3);
    CHECK(last.posted==1 && !last.compared() && last.sector==31);
    r.entries[0].invalidTime=true;
    CHECK(!r.qualifyingSplit(3).position && r.qualifyingSplit(1).posted==1);
}
void penalty(const Track& track) {
    auto s=weekend();
    s.weekend.pit=PitPlan::call;
    s.weekend.qualifying=false;
    LapRun run(track,-43,false,{},Car::bruma,0,s);
    for(int i=0;i<400*hz && !run.race->complete();++i) run.step();
    auto r=run.field();
    CHECK(r.complete() && r.entries[0].missedStop && !r.entries[0].stops && !r.clean);
    CHECK(r.entries[0].penalty>=25 && r.entries[0].sportingPenalty==25);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    Track track;
    for(auto car:cars) meeting(track,car);
    for(auto id:circuits) qualifyingSetup(Track(id,argv[1]));
    meeting(Track(Circuit::spa,argv[1]),Car::filo);
    stopSequence(track,Car::arco,Weather::dry);
    Track spa(Circuit::spa,argv[1]);
    stopSequence(spa,Car::cala,Weather::storm);
    stopSequence(spa,Car::bruma,Weather::rain);
    stopSequence(spa,Car::filo,Weather::dry);
    stopSequence(Track(Circuit::panorama,argv[1]),Car::filo,Weather::storm);
    supplies(spa);
    flags(track);
    sectors();
    penalty(track);
    movingFront(track);
}
