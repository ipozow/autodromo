#include "sim/Simulation.hpp"
#include "sim/TrackLimits.hpp"
#include "Check.hpp"
#include "RaceLine.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <filesystem>
#include <string_view>
#include <thread>
#include <unistd.h>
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

void chainContacts(const Track& track) {
    Vehicle rear(track),middle(track),front(track);
    rear.reset(-54);
    for(int i=0;i<8*FixedClock::hz && rear.state().kmh()<60;++i) rear.step({1});
    CHECK(rear.state().kmh()>=60);
    float station=rear.contact().road.distance;
    middle.reset(station+4.43f);
    front.reset(station+8.86f);
    CHECK(rear.resolveContact(middle));
    CHECK(middle.resolveContact(front));
    auto a=rear.state(),b=middle.state(),c=front.state();
    CHECK(a.speed>b.speed+3);
    unsigned corrections=0;
    for(unsigned pass=1;pass<4;++pass) {
        corrections+=rear.resolveContact(middle,ContactPass::separate);
        corrections+=middle.resolveContact(front,ContactPass::separate);
    }
    CHECK(corrections>=2);
    auto unchanged=[](const Pose& p,const Pose& before) {
        CHECK(p.speed==before.speed && p.lateral==before.lateral && p.yawRate==before.yawRate);
        CHECK(p.damage==before.damage && p.strike.peakDeltaV==before.strike.peakDeltaV);
    };
    unchanged(rear.state(),a);
    unchanged(middle.state(),b);
    unchanged(front.state(),c);

    // The middle car slowed against the front one. Its closing speed
    // with the rear car must still cause a new impact on the next tick.
    rear.step({});
    middle.step({});
    front.step({});
    CHECK(rear.resolveContact(middle));
    CHECK(rear.state().damage.front>a.damage.front);
    CHECK(!rear.resolveContact(middle));
}

void pileup(const Track& track) {
    Vehicle player(track,Car::cala);
    Race race(track,player,{.mode=Discipline::race,.laps=1,.level=0});
    for(int tick=0;tick<30*FixedClock::hz;++tick) {
        race.step(race.scriptedInput());
        if(tick%4 || tick<Race::startTicks) continue;
        auto grid=race.read();
        for(unsigned i=0;i<rivals;++i) for(unsigned j=i+1;j<rivals;++j) {
            auto& a=grid.opponents[i];
            auto& b=grid.opponents[j];
            float gap=std::abs(grid.entries[i+1].station-grid.entries[j+1].station);
            if(gap<8.70f || gap>8.88f || std::abs(angleDiff(a.heading,b.heading))>.08f) continue;
            auto first=track.project(a.position),second=track.project(b.position);
            if(std::abs(first.offset-second.offset)>.35f) continue;

            // Place a stationary car in a closing gap slightly too short
            // for its body. Resolving the second contact can undo the first.
            auto middle=track.project(.5f*(a.position+b.position));
            player.reset(middle.road.distance,middle.offset);
            auto before=race.contacts();
            CHECK(grid.clean);
            race.step({.brake=1});
            auto result=race.read();
            CHECK(!result.clean && race.contacts()==before+2);
            for(auto& other:result.opponents) {
                V2 f=direction(player.state().heading),g=direction(other.heading);
                auto extent=[](V2 axis,V2 body) {
                    return Vehicle::halfLength*std::abs(simd_dot(axis,body))+
                           Vehicle::halfWidth*std::abs(simd_dot(axis,rightOf(body)));
                };
                float depth=5;
                for(auto axis:{f,rightOf(f),g,rightOf(g)}) {
                    float d=std::abs(simd_dot(other.position-player.state().position,axis));
                    depth=std::min(depth,extent(axis,f)+extent(axis,g)-d);
                }
                CHECK(depth<.01f);
            }
            return;
        }
    }
    CHECK(false); // No suitable pack formed on the opening lap.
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

void photoFinish(const Track& track) {
    // Record the leader's last physics step with the player on the grid.
    // Reuse the same AI trajectory in a second lane. Only the player is
    // positioned by this fixture, and there is no profile or reward store.
    constexpr SessionConfig rules{Discipline::race,1,2};
    Vehicle parked(track,Car::cala);
    Race reference(track,parked,rules);
    auto previous=reference.read(),last=previous;
    unsigned tick=0,leader=0;
    for(;tick<140*FixedClock::hz;++tick) {
        previous=last;
        reference.step({.brake=1});
        last=reference.read();
        leader=last.order.front();
        if(last.entries[leader].finish) break;
    }
    CHECK(tick>=3 && leader && last.entries[leader].finish);
    const auto time=last.entries[leader].finish;
    float length=track.length(),from=previous.entries[leader].progress;
    float to=length+last.entries[leader].station;
    float side=track.project(last.opponents[leader-1].position).offset;
    for(int shift:{-1,0,1}) {
        Vehicle player(track,Car::cala);
        Race race(track,player,rules);
        auto grid=race.read().order;
        bool startedAhead=std::find(grid.begin(),grid.end(),leader)<std::find(grid.begin(),grid.end(),0u);
        for(unsigned i=0;i<tick-3;++i) race.step({.brake=1});
        // Unwrap the player's station onto the same lap as the leader.
        for(float s:{.30f*length,.66f*length}) {
            player.reset(s);
            race.step({.brake=1});
        }
        auto place=[&](float target) {
            float s=target-length;
            for(int i=0;i<8;++i) {
                player.reset(s,std::copysign(3.2f,-side));
                auto station=player.contact().road.distance;
                if(station<.5f*length) station+=length;
                if(station==target) return;
                s+=target-station;
            }
            CHECK(false);
        };
        place(from);
        race.step({.brake=1});
        CHECK(race.read().entries[0].progress==from);
        // One float step on either side of an exact tie.
        place(shift?std::nextafter(to,to+shift):to);
        race.step({.brake=1});
        auto result=race.read();
        CHECK(result.complete() && !result.entries[0].retired);
        if(shift==0) CHECK(result.seconds==time);
        else if(shift<0) CHECK(result.seconds>time);
        else CHECK(result.seconds<time);
        CHECK(result.entries[leader].finish==(shift>0?0.:time));
        CHECK(result.position==(shift<0 || (!shift && startedAhead)?2u:1u));
    }
}

void controlledRetreat(const Track& track) {
    Vehicle player(track,Car::arco);
    Race race(track,player,sprint);
    for(int i=0;i<Race::startTicks+10*FixedClock::hz;++i) race.step({.brake=1});
    float start=race.read().entries[0].progress,furthest=start;
    // Several short reversals can trigger the direction warning. A
    // driver who works back to the same spot keeps the clean bonus.
    bool backing=true,warning=false;
    unsigned attempts=0;
    for(int i=0;i<30*FixedClock::hz;++i) {
        auto before=race.read();
        auto distance=start-before.entries[0].progress;
        furthest=std::max(furthest,before.entries[0].progress);
        if(backing && distance>16 && attempts<2) {backing=false;++attempts;}
        if(!backing && distance<0) backing=true;
        warning|=before.wrongWay;
        CHECK(before.clean && !before.wrongWayAt);
        race.step(backing?Controls{.reverse=true}:Controls{.throttle=.46f});
        auto after=race.read();
        if(!after.wrongWayAt) continue;
        float retreat=furthest-after.entries[0].progress;
        CHECK(warning && attempts==2 && retreat>30 && retreat<35);
        CHECK(!after.clean && after.wrongWayAt==after.seconds && !after.cutAt);
        auto mid=interpolateRace(before,after,.5f);
        CHECK(!mid.wrongWayAt && mid.clean);
        CHECK(!after.entries[0].penalty && !race.contacts());
        return;
    }
    CHECK(false);
}

void recoverDuringCut(const Track& track,const std::filesystem::path& folder,double withoutRecovery) {
    RecordBook db(folder);
    for(bool late:{false,true}) {
        auto before=db.career(1);
        LapRun run(track,-43,false,folder,Car::cala,1,{Discipline::race,1,2});
        auto& race=*run.race;
        auto start=run.field();
        for(int i=0;i<8;++i) run.recover();
        CHECK(run.field().countdown() && run.field().clean);
        CHECK(run.field().entries[0].progress==start.entries[0].progress);
        unsigned outside=0;
        bool recovered=false;
        for(int i=0;i<300*FixedClock::hz && !race.complete();++i) {
            // Rejoin on a legal line. Repeating the full Bus Stop offset
            // can create a separate cut at the second apex (6662 m).
            float offset=recovered?6.f:late?busStopOffset:14.f;
            run.step(!late && recovered?race.scriptedInput():approachShortcut(race,run.car,late?6600:2268,offset,late));
            if(recovered) continue;
            auto s=run.car.contact().road.distance;
            if(!beyondTrackLimits(track,s,run.car.state())) {outside=0;continue;}
            if(++outside<FixedClock::hz/2 || (!late && s<2262)) continue;
            auto current=run.field();
            auto entry=current.entries[0];
            CHECK(!entry.cuts && !entry.penalty);
            run.recover();
            auto reset=run.field();
            const auto& e=reset.entries[0];
            auto location=run.car.state().position;
            CHECK(!reset.clean && !reset.reward.credits && !reset.reputationAfter);
            CHECK(reset.position>=current.position && e.progress<=entry.progress);
            CHECK(e.station<=e.progress && run.car.state().groundSpeed()==0);
            for(const auto& w:run.car.state().wheels) CHECK(w.surface==Surface::asphalt);
            CHECK(db.career(1)==before);
            if(late) {
                // Bus Stop has space beside us. The shortcut is already
                // long enough to count and no distance is returned.
                CHECK(std::abs(run.car.contact().offset)<.01f);
                CHECK(e.progress==entry.progress && e.cuts==1 && e.penalty==1);
                CHECK(e.lastCutAt==reset.seconds && reset.cutAt==e.lastCutAt);
            } else {
                // At Les Combes there is room behind the pack, but
                // a fast follower is still braking on the left.
                CHECK(run.car.contact().offset>2*Vehicle::halfWidth);
                CHECK(e.progress<=entry.progress-8 && !e.cuts && !reset.cutAt);
            }
            for(int n=0;n<8;++n) {
                run.recover();
                auto again=run.field();
                CHECK(again.seconds==reset.seconds && again.entries[0].progress==e.progress);
                CHECK(again.position==reset.position && simd_distance(location,run.car.state().position)==0);
                CHECK(again.entries[0].penalty==e.penalty && again.entries[0].cuts==e.cuts);
            }
            recovered=true;
        }
        CHECK(recovered);
        auto final=run.field();
        auto e=final.entries[0];
        CHECK(final.complete() && e.finish>0 && !e.best && e.last==e.finish);
        CHECK(!race.contacts() && !run.car.state().strike.peakDeltaV);
        if(late) CHECK(e.finish>=withoutRecovery && e.cuts==1 && final.position==2);
        else CHECK(!e.cuts && !e.penalty);
        CHECK(final.reward==raceReward({1,final.position,1,2,e.finish,false}));
        CHECK(db.career(1).races==before.races+1 && db.recentAwards(1,1).front().seconds==e.finish);
    }
}

void raceLimits(const Track& track) {
    // Drive Les Combes and the final Bus Stop chicane with normal
    // controls. The offset changes sign at the second apex.
    namespace fs=std::filesystem;
    auto folder=fs::temp_directory_path()/("ad-race-limits-"+std::to_string(getpid()));
    CHECK(fs::create_directory(folder));
    enum class Exit {normal,close,abandon};
    double busStopTime{};
    auto run=[&](float offset,bool outside,bool cut,bool late=false,Exit exit=Exit::normal) {
        RecordBook db(folder);
        auto balance=db.career(1);
        bool wide=offset<0;
        LapRun drive(track,-43,false,folder,wide?Car::bruma:Car::cala,1,{Discipline::race,1,wide?0u:2u});
        auto& player=drive.car;
        auto& race=*drive.race;
        float centre=late?6600:2268;
        unsigned consecutive=0,longest=0;
        double stamp=0;
        RaceView flag;
        auto before=race.read();
        CHECK(before.clean && !before.cutAt);
        for(int tick=0;tick<300*FixedClock::hz && !race.complete();++tick) {
            if(race.pending()) {
                auto field=drive.field();
                if(!flag.pending()) {
                    flag=field;
                    CHECK(cut && !field.complete() && db.career(1)==balance);
                    CHECK(field.entries[0].cuts==2 && field.entries[0].penalty==2);
                    CHECK(field.entries[0].crossing<=field.seconds && field.seconds<field.entries[0].finish);
                }
                CHECK(!field.reward.credits && !field.saveFailed && !field.saving);
                CHECK(!field.reputationAfter);
                auto pose=player.state();
                drive.recover();
                drive.retryAward(exit==Exit::close);
                if(exit==Exit::close) {CHECK(race.complete());break;}
                drive.step({.throttle=1,.steer=1});
                CHECK(simd_distance(pose.position,player.state().position)==0 && pose.speed==player.state().speed);
                continue;
            }
            if(exit==Exit::abandon && race.read().entries[0].progress>track.length()-1.f) {
                drive.retryAward(true);
                CHECK(!race.complete() && db.career(1)==balance);
                return;
            }
            float s=player.contact().road.distance;
            drive.step(approachShortcut(race,player,centre,offset,late,wide));
            if(s<centre-368 || s>centre+232) continue;
            if(beyondTrackLimits(track,player.contact().road.distance,player.state()))
                longest=std::max(longest,++consecutive);
            else consecutive=0;
            auto after=race.read();
            if(after.entries[0].cuts!=before.entries[0].cuts) {
                auto mid=interpolateRace(before,after,.5f);
                CHECK(after.entries[0].cuts==before.entries[0].cuts+1);
                CHECK(after.entries[0].lastCutAt==after.seconds);
                CHECK(mid.entries[0].penalty==before.entries[0].penalty);
            }
            if(after.cutAt && !stamp) {
                CHECK(cut && !consecutive && before.clean && !after.clean);
                CHECK(after.cutAt==after.seconds);
                auto mid=interpolateRace(before,after,.5f);
                CHECK(!mid.cutAt && mid.clean);
                stamp=after.cutAt;
            }
            CHECK(after.cutAt==stamp);
            before=after;
        }
        auto end=drive.field();
        CHECK(exit!=Exit::abandon && end.complete() && !end.pending());
        CHECK(end.entries[0].finish && !race.contacts());
        auto& e=end.entries[0];
        CHECK(e.finish==e.crossing+e.penalty && e.finish==end.seconds && e.last==e.finish);
        CHECK(e.best==(cut?0.:e.last));
        CHECK(flag.pending()==cut);
        if(cut) {
            CHECK(flag.position<end.position);
            auto& passer=end.entries[end.order[end.position-2]];
            CHECK(passer.crossing>e.crossing && passer.finish<e.finish);
        } else CHECK(!e.penalty && !e.cuts);
        CHECK((longest>=FixedClock::hz/2)==outside);
        CHECK(end.clean==!cut && bool(stamp)==cut && end.cutAt==stamp);
        auto pay=raceReward({1,end.position,1,wide?0u:2u,end.seconds,end.clean});
        auto standard=raceReward({1,end.position,1,wide?0u:2u,end.seconds,false});
        CHECK(pay.credits==standard.credits && pay.reputation==standard.reputation+(cut?0:3));
        CHECK(pay==end.reward);
        CHECK(end.reputationAfter==balance.reputation+pay.reputation);
        for(int i=0;i<3;++i) {drive.retryAward(true);drive.step({1});drive.recover();}
        CHECK(db.career(1).races==balance.races+1);
        auto award=db.recentAwards(1,1).front();
        CHECK(award.seconds==e.finish && award.position==end.position && award.reward==pay);
        CHECK(drive.field().seconds==end.seconds);
        if(late) {
            CHECK(flag.position==2 && end.position==3);
            busStopTime=e.finish;
        }
    };
    run(6,false,false); // legal line
    run(9.5f,true,false);  // past the edge, less than 75 cm gained
    run(-8.4f,true,false); // outside of both corners, losing distance
    run(14,true,true);  // two inside cuts, one persistent timestamp
    run(busStopOffset,true,true,true); // last chicane
    run(14,true,true,false,Exit::close);
    run(14,true,true,false,Exit::abandon);
    CHECK(RecordBook(folder).career(1).races==6);
    CHECK(busStopTime>0);
    recoverDuringCut(track,folder,busStopTime);
    CHECK(RecordBook(folder).career(1).races==8);
    fs::remove_all(folder);
}

void bestLapAfterCut(const Track& track,unsigned valid) {
    namespace fs=std::filesystem;
    auto folder=fs::temp_directory_path()/("ad-race-laps-"+std::to_string(getpid()));
    CHECK(fs::create_directory(folder));
    LapRun run(track,-43,false,folder,Car::cala,1,{Discipline::race,3,2});
    auto& race=*run.race;
    std::array<double,3> laps{};
    unsigned measured=0;
    for(int i=0;i<900*FixedClock::hz && !race.complete();++i) {
        auto entry=race.read().entries[0];
        run.step(entry.lap==valid?race.scriptedInput():approachShortcut(race,run.car,2268,14));
        auto next=race.read().entries[0];
        if(next.lap==entry.lap && (entry.finish || !next.finish)) continue;
        CHECK(measured<3 && next.last>0);
        laps[measured++]=next.last;
        CHECK(next.cuts==2*(measured-unsigned(measured>=valid)));
        CHECK(next.best==laps[valid-1]);
    }
    auto final=run.field().entries[0];
    CHECK(race.complete() && measured==3 && final.penalty==4);
    CHECK(std::abs(final.finish-laps[0]-laps[1]-laps[2])<1e-8);
    auto field=run.field();
    auto expected=raceReward({1,field.position,3,2,final.finish,false});
    CHECK(field.reward==expected && field.reputationAfter==expected.reputation);
    run.retryAward(true);
    auto awards=RecordBook(folder).recentAwards(1);
    CHECK(awards.size()==1 && awards.front().seconds==final.finish && awards.front().reward==expected);
    fs::remove_all(folder);
}

void openCutAtFinish(const Track& track) {
    // A timing fixture like photoFinish. Place a stationary car at
    // known gates to isolate the fractional last step. No normal race
    // can use these direct placements or record a payout from this test.
    for(int ticks:{FixedClock::hz/2-1,FixedClock::hz/2}) {
        Vehicle car(track);
        Race race(track,car,sprint);
        for(int i=0;i<Race::startTicks;++i) race.step({});
        auto gate=[&](float station,float offset=0) {
            car.reset(station,offset);
            race.step({.brake=1});
        };
        gate(.3f*track.length());
        gate(.6f*track.length());
        gate(-1);
        for(int i=0;i<ticks;++i) gate(-1,9);
        CHECK(!race.read().entries[0].penalty);
        gate(1,9);
        auto e=race.read().entries[0];
        CHECK(e.finish>0 && e.last==e.finish);
        CHECK(beyondTrackLimits(track,car.contact().road.distance,car.state()));
        if(ticks==FixedClock::hz/2) {
            CHECK(e.lastCutAt==e.crossing && !e.best && e.penalty==1);
        } else CHECK(!e.penalty && e.best==e.last);
    }
}

void openCutBetweenLaps(const Track& track) {
    // Like openCutAtFinish, these are exact placements with no store.
    enum class Edge {exact,late,returned,extended};
    for(auto mode:{Edge::exact,Edge::late,Edge::returned,Edge::extended}) {
        Vehicle car(track);
        Race race(track,car,{Discipline::race,3,1});
        for(int i=0;i<Race::startTicks;++i) race.step({});
        auto gate=[&](float s,float x=0) {
            car.reset(s,x);
            race.step({.brake=1});
        };
        auto approach=[&] {
            gate(.3f*track.length());gate(.6f*track.length());gate(-1);
        };
        approach();
        for(int i=1;i<FixedClock::hz/2;++i) gate(-1,9);
        bool exact=mode==Edge::exact || mode==Edge::extended;
        gate(exact?0:1,9);
        auto line=race.read().entries[0];
        CHECK(line.lap==2 && !line.best && line.cuts==unsigned(exact));
        if(exact) CHECK(line.penalty==1 && line.lastCutAt==race.read().seconds);
        // Half a tick short at the line. A late re-entry can verify
        // the gain, or giving it back can restore the original lap.
        if(mode==Edge::returned) gate(-1,9);
        if(mode==Edge::extended) {
            for(int i=0;i<FixedClock::hz/2;++i) gate(1,9);
            gate(9,9);
        }
        gate(mode==Edge::extended?9:1);
        auto first=race.read().entries[0];
        CHECK(first.cuts==unsigned(mode!=Edge::returned));
        CHECK(first.penalty==(mode==Edge::returned?0:mode==Edge::extended?2.5:1));
        CHECK(first.best==(mode==Edge::returned?first.last:0));
        CHECK(std::abs(first.last-line.last-(first.penalty-line.penalty))<1.e-9);
        if(exact) CHECK(first.lastCutAt==line.lastCutAt);
        approach();gate(1);
        auto second=race.read().entries[0];
        CHECK(second.lap==3 && second.cuts==first.cuts);
        CHECK(second.best==(mode==Edge::extended?0:second.last));
        approach();gate(1);
        while(race.pending()) race.step({});
        auto final=race.read().entries[0];
        CHECK(final.finish && final.cuts==first.cuts && final.penalty==first.penalty);
        CHECK(final.best>0 && final.best<=final.last);
        CHECK(std::abs(first.last+second.last+final.last-final.finish)<1.e-9);
    }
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
    unsigned intervals=0,broadcastGaps=0,tyrePeak=0;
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
    for(auto car:cars) {
        unsigned expected=car==model?fieldSize:0;
        if(rules.mixed) expected=car==model || car==cycleCar(model,1)?2:1;
        CHECK(roster[unsigned(car)]==expected);
    }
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
            // A penalized rival can cross before the player yet finish
            // behind on corrected time. Only crossings are clock-bound.
            CHECK(e.crossing>=0 && e.crossing<=std::max(0.,field.seconds+.00001));
            CHECK(e.penalty>=e.cuts && e.finish==(e.crossing?e.crossing+e.penalty:0));
            CHECK(e.leaderGap>=0);
            if(e.leaderGap) {
                ++broadcastGaps;
                CHECK(id!=field.order[0] && e.leaderGap<field.seconds+.001);
                CHECK(field.entries[field.order[0]].progress>e.progress && !e.finish && !e.retired);
                if(!field.order[0]) CHECK(e.interval==e.leaderGap);
            }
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
    CHECK(changes>0 && intervals>200 && broadcastGaps>200 && session.race->recoveries()==0);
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
    chainContacts(coast);
    pileup(coast);
    photoFinish(coast);
    openCutAtFinish(coast);
    openCutBetweenLaps(coast);
    winFromFourth(coast);
    lightsAndGates(coast);
    controlledRetreat(coast);
    worker(coast);
    for(auto id:circuits) {
        Track track(id,argv[1]);
        if(track.spa()) {raceLimits(track);bestLapAfterCut(track,2);bestLapAfterCut(track,3);}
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
            // Two entrants can finish within one simulation tick. Times
            // at the physical line may never be ahead of the frozen clock.
            race(track,Car::bruma,{Discipline::race,1,0,true});
        }
    }
    std::puts("Race lights, overtakes, car contact, reverse gate, recovery, difficulty, frozen results and worker passed.");
}
