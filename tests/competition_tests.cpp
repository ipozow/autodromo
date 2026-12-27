#include "Check.hpp"
#include "sim/Race.hpp"
#include <cstdio>

using namespace autodromo;
namespace {
using Action=Racecraft::Action;
void tactics() {
    Approach right{.speed=42,.line=-1,.room=3.7f,.turn=1,.aggression=1,.canChangeLine=true};
    Rival slower{.id=1,.gap=16,.offset=0,.speed=38,.drift=0,.closing=4};
    auto traffic=std::span{&slower,1};
    Racecraft driver;
    auto decision=driver.decide(right,traffic);
    CHECK(decision.action==Action::attack && decision.offset>2.9f);
    auto left=right;
    left.turn=-1;
    left.line=1;
    CHECK(Racecraft{}.decide(left,traffic).offset< -2.9f);
    // The next bend changes direction before the pass is complete.
    left.offset=2.85f;
    slower.gap=1;
    CHECK(driver.decide(left,traffic).offset>2.6f);
    slower.gap=-3;
    CHECK(driver.decide(left,traffic).offset>2.6f);
    slower.gap=-12;
    auto clear=driver.decide(left,traffic);
    CHECK(clear.action==Action::line && clear.offset==left.line);

    slower.gap=16;
    auto novice=right;
    novice.aggression=0;
    CHECK(Racecraft{}.decide(novice,traffic).action==Action::line);
    auto late=right;
    late.canChangeLine=false;
    CHECK(Racecraft{}.decide(late,traffic).action==Action::line);
    slower.closing=0;
    CHECK(Racecraft{}.decide(right,traffic).action==Action::line);

    // Defend the inside once. A car already alongside takes precedence.
    Rival challenger{.id=0,.gap=-11,.offset=0,.speed=47,.drift=0,.closing=-5};
    Racecraft defender;
    auto pressure=std::span{&challenger,1};
    auto protect=defender.decide(right,pressure);
    CHECK(protect.action==Action::defend && protect.offset>1);
    challenger.offset=2.6f;
    challenger.gap=-1;
    CHECK(defender.decide(right,pressure).offset<0);
    challenger.offset=0;
    challenger.gap=-11;
    for(int i=0;i<55;++i) decision=defender.decide(right,pressure);
    CHECK(decision.action==Action::line);

    // A stationary car in the same lane wins over the nearer car in the
    // other lane. The same rule applies to either side of the grid.
    for(int s:{-1,1}) {
        auto grid=right;
        grid.speed=3;
        grid.offset=grid.line=s*3.35f;
        grid.start=true;
        std::array pack{Rival{2,5.5f,-grid.offset,4,0,-1},Rival{0,11,grid.offset,0,0,3}};
        auto avoid=Racecraft{}.decide(grid,pack);
        CHECK(avoid.action==Action::avoid && avoid.offset*s<0 && avoid.limit>0 && avoid.limit<5);
    }
    // A sliding car can carry speed and still occupy both lanes.
    Rival spin{.id=4,.gap=18,.offset=1.5f,.speed=25,.drift=-1.3f,.closing=17,.extraWidth=1.1f};
    auto danger=Racecraft{}.decide(right,std::span{&spin,1});
    CHECK(danger.action==Action::avoid && danger.offset<0 && danger.limit<29);

    // The inside car's nose swings across the road as heading changes.
    auto outside=right;
    outside.offset=-1.9f;
    outside.speed=11;
    Rival inside{.id=3,.gap=-3,.offset=1.35f,.speed=11,.drift=0,.closing=0};
    auto alongside=std::span{&inside,1};
    auto flat=Racecraft{}.decide(outside,alongside);
    outside.curvature=.07f;
    CHECK(Racecraft{}.decide(outside,alongside).offset<flat.offset-.35f);

    // Do not try to go three abreast through a hairpin.
    std::array pair{Rival{1,8,-2,13,0,5},Rival{3,10,2,14,0,4}};
    auto hairpin=right;
    hairpin.speed=18;
    CHECK(Racecraft{}.decide(hairpin,pair).limit<16);
}

void draft() {
    Pose follower{};
    follower.speed=55;
    auto leader=follower;
    auto wake=[&](float gap,float offset=0.f) {
        leader.position=V2{offset,-gap};
        AeroWake air;
        air.include(follower,leader);
        return air;
    };
    auto close=wake(9),medium=wake(35);
    CHECK(close.dragLoss>medium.dragLoss && medium.dragLoss>0 && close.dragLoss<.26f);
    CHECK(close.downforceLoss>medium.downforceLoss && close.downforceLoss<.15f);
    CHECK(!wake(86).dragLoss && !wake(-6).dragLoss && !wake(9,4).dragLoss);
    CHECK(wake(9,1.7f).dragLoss>0 && !wake(9,1.7f).downforceLoss);
    leader.heading=pi;
    CHECK(!wake(9).dragLoss);
    leader.heading=0;
    leader.height=5;
    CHECK(!wake(9).dragLoss);
    leader.height=0;
    leader.speed=1;
    CHECK(!wake(9).dragLoss);
    leader.speed=55;
    leader.position=V2{0,-9};
    close.include(follower,leader);
    CHECK(close.dragLoss==wake(9).dragLoss); // no stacking

    Track straight;
    Vehicle alone(straight);
    alone.reset(-54);
    for(int i=0;i<2400 && alone.state().kmh()<120;++i) alone.step({1});
    Vehicle tucked=alone;
    for(int i=0;i<FixedClock::hz;++i) {
        alone.step({1});
        tucked.step({1},close);
    }
    CHECK(tucked.state().speed>alone.state().speed+.03f);
    auto load=[](const Vehicle& v) {
        float sum=0;
        for(auto& w:v.state().wheels) sum+=w.load;
        return sum;
    };
    CHECK(load(tucked)<load(alone));
}

void lineAndPace(const Track& track) {
    RacingLine line(track);
    auto road=track.stations();
    CHECK(line.points().size()==road.size());
    double cost=0,original=0;
    float excursion=0;
    for(size_t i=0;i<road.size();++i) {
        auto& p=line.points()[i];
        CHECK(std::abs(p.offset)<road[i].width-1.5f && p.distance>.5f);
        CHECK(std::abs(p.bend)<.12f && std::isfinite(p.crest));
        excursion=std::max(excursion,std::abs(p.offset));
        cost+=square(p.bend)*p.distance;
        original+=square(road[i].curvature)*track.spacing();
    }
    CHECK(excursion>2.5f && cost<original);
    CHECK(std::abs(line.at(-4).offset-line.at(track.length()-4).offset)<.001f);
    for(auto model:cars) {
        auto easy=line.speeds(model,driverSkills.front()),expert=line.speeds(model,driverSkills.back());
        unsigned faster=0;
        for(size_t j=0;j<road.size();++j) {
            auto a=expert[j],b=easy[j];
            CHECK(a.free>5 && a.free<95 && a.traffic>5 && a.traffic<95);
            CHECK(a.free+.002f>=b.free && a.traffic+.002f>=b.traffic);
            auto next=expert[(j+1)%expert.size()];
            CHECK(square(a.free)-square(next.free)<2*35*line.points()[j].distance);
            if(a.free>b.free+2) ++faster;
        }
        CHECK(faster>road.size()/3);
    }
    std::printf("%s | path curvature integral %.4f (centre %.4f)\n",track.name(),cost,original);
}

void challenge(const Track& track) {
    // A separate controller keeps its own line and raises its target speeds
    // 10% above the offline benchmark. It never reads race or opponent state.
    Vehicle car(track,Car::bruma);
    Race race(track,car,{Discipline::race,1,2});
    auto start=race.read();
    CHECK(start.position==4);
    unsigned fromBehind=0;
    for(unsigned j=1;j<fieldSize;++j) if(start.entries[j].progress<start.entries[0].progress)
        fromBehind|=1u<<j;
    CHECK(fromBehind!=0);
    float impact=0;
    for(int tick=0;tick<300*FixedClock::hz;++tick) {
        race.step(car.benchmarkInput(1.10f));
        impact=std::max(impact,car.state().impact);
        if(tick%24==0 && race.read().complete()) break;
    }
    auto end=race.read();
    CHECK(end.complete() && !race.recoveries());
    CHECK(race.contacts()==0 && impact==0);
    for(unsigned j=1;j<fieldSize;++j) {
        auto& rival=end.entries[j];
        if(fromBehind&(1u<<j)) CHECK(rival.finish>0 && rival.finish<end.seconds);
    }
    double leader=end.entries[end.order.front()].finish;
    CHECK(leader>0 && leader<end.seconds*.94);
    std::printf("%s | expert %.3f s, independent driver P%u %.3f s | peak impact %.3f\n",
                track.name(),leader,end.position,end.seconds,impact);
}

void mixedHairpin(const Track& track) {
    // In a mixed grid the Bruma following the Filo needs extra room when
    // the pack brakes into La Source. Check all six cars through the exit.
    for(auto weather:{Weather::dry,Weather::rain,Weather::storm}) {
        Vehicle car(track,Car::arco);
        Race race(track,car,{Discipline::race,1,2,true,weather});
        bool clear=false;
        for(int tick=0;tick<30*FixedClock::hz && !clear;++tick) {
            race.step(race.scriptedInput());
            if(tick%24) continue;
            auto field=race.read();
            clear=std::ranges::all_of(field.entries,[](auto& e){return e.progress>320 && !e.retired;});
        }
        CHECK(clear && !race.contacts() && !race.recoveries());
    }
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    tactics();
    draft();
    for(auto id:circuits) {
        Track track(id,argv[1]);
        lineAndPace(track);
        challenge(track);
        if(track.spa()) mixedHairpin(track);
    }
}
