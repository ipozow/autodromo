#include "Check.hpp"
#include "sim/Simulation.hpp"
#include "sim/RacingLine.hpp"
#include <cstdio>

using namespace autodromo;

namespace {
void splitAnalysis() {
    TurnTrace t;
    // A gain on entry can hide a loss on the exit from the finish clock.
    for(unsigned i=0;i<t.count;++i)
        t.gap[i]=-.02f*std::min(16u,i)+.01f*std::clamp(int(i)-39,0,16);
    auto loss=t.highlight();
    CHECK(loss.first==39 && loss.last==55 && std::abs(loss.change-.16f)<.0001f);
    for(auto& gap:t.gap) gap=-gap;
    auto other=t.highlight();
    CHECK(!other.first && other.last==16 && std::abs(other.change-.32f)<.0001f);
    for(unsigned i=0;i<t.count;++i) t.gap[i]=-.01f*std::clamp(int(i)-12,0,16);
    CHECK(t.highlight().first==12 && t.highlight().change<-.15f);
    t={};
    CHECK(!t.highlight().change);
}
void verifySchool(const Track& track) {
    RacingLine path(track);
    for(unsigned i=0;i<exercises.size();++i) {
        Event task{EventKind::exercise,i};
        auto goal=objective(task);
        if(goal.circuit!=track.id()) continue;
        auto exercise=exercises[i];
        CHECK(std::string_view(track.turns()[exercise.turn-1].name)==exercise.corner);
        TimeTrial trial(track,true,{},0,goal.car,goal.weather,{true,true,false,true},task);
        auto plan=trial.rehearse(defaultGhost,false,exercise.turn);
        CHECK(plan && plan->exercise==task && plan->source==Tutor::instructor);
        CHECK(!trial.rehearse(defaultGhost,false,exercise.turn+1));
        CHECK(!trial.rehearse(defaultGhost,true,exercise.turn));
        CHECK(plan->start->weather()==goal.weather);
        if(exercise.skill==Technique::braking)
            CHECK(plan->target.brakeBefore>0 && plan->apex-plan->start->contact().road.distance>plan->target.brakeBefore+25);
        CornerPractice coach(track,std::move(*plan));
        while(!coach.view().done()) {
            auto& car=coach.car();
            float lead=7.f+.63f*car.state().speed;
            float offset=.82f*path.at(car.contact().road.distance+lead).offset;
            coach.step(car.benchmarkInput(1.f,offset));
        }
        auto& d=coach.view();
        CHECK(d.phase==DrillPhase::result && d.medal==Medal::gold && d.studying());
        CHECK(d.trace && d.trace->length>0 && d.trace->apex>d.trace->start);
        auto& report=*d.trace;
        CHECK(report.gap.front()==0 && report.gap.back()==float(d.gap));
        CHECK(std::abs(report.lap.back().kmh-d.analysis.own.exitKmh)<.001f);
        for(unsigned k=0;k<report.count;++k) {
            CHECK(std::isfinite(report.gap[k]) && report.lap[k].kmh>1 && report.reference[k].kmh>1);
            CHECK(std::abs(report.lap[k].lateral)<25 && std::abs(report.reference[k].lateral)<25);
        }
        auto a=d.analysis;
        a.own.duration=a.reference.duration*1.36;
        CHECK(exercise.grade(a)==Medal::none);
        a.own.duration=a.reference.duration*1.21;
        CHECK(exercise.grade(a)==Medal::bronze);
        a.own.duration=a.reference.duration*1.10;
        CHECK(exercise.grade(a)==Medal::silver);
        a.own.duration=a.reference.duration;
        a.own.offset=a.reference.offset+3;
        a.own.brakeBefore=-1;
        a.own.exitKmh=.75f*a.reference.exitKmh;
        CHECK(exercise.grade(a)==Medal::none);
        std::printf("%s C%02u / %.3fs / %.2fm brake / %.2fm line / %.2fkm/h exit\n",
                    exercise.corner,exercise.turn,d.seconds,d.analysis.reference.brakeBefore,
                    d.analysis.reference.offset,d.analysis.reference.exitKmh);
        coach.retry();
        CHECK(!d.trace && d.studying() && d.medal==Medal::none && d.phase==DrillPhase::ready);
    }
}
void verify(const Track& track,Car model,Weather weather) {
    SessionConfig session;
    session.weather=weather;
    LapRun run(track,-43,true,{},model,0,session);
    CHECK(!run.trial.rehearse(defaultGhost,false,1));
    run.seek(2,0);
    auto saved=run.trial.read(defaultGhost,true);
    auto parent=run.car.state();
    CHECK(saved.completed && saved.corner==track.turns().size());
    CHECK(!run.trial.rehearse(defaultGhost,true,0));
    CHECK(!run.trial.rehearse(defaultGhost,true,saved.corner+1));
    double worst=0;
    for(unsigned turn=1;turn<=saved.corner;++turn) {
        auto seed=run.trial.rehearse(defaultGhost,true,turn);
        CHECK(seed && seed->turn==turn && seed->source==Tutor::local);
        auto lap=seed->start->state();
        CHECK(seed->start->contact().road.distance<seed->entry);
        CHECK(std::abs(seed->target.duration-saved.corners[turn-1])<1e-8);
        CornerPractice coach(track,std::move(*seed));
        CHECK(coach.view().attempt==1 && !coach.guide() && !coach.wake());
        for(unsigned i=0;i<CornerPractice::readyTicks;++i) coach.step({.brake=1});
        CHECK(coach.view().phase==DrillPhase::approach && coach.elapsed()==0);
        CHECK(coach.car().state().speed==lap.speed && coach.car().state().fuelL==lap.fuelL);
        bool ghost=false;
        while(!coach.view().done()) {
            coach.step(coach.car().benchmarkInput());
            if(auto guide=coach.guide()) {
                CHECK(std::isfinite(guide->pose.speed));
                ghost=true;
            }
        }
        auto finish=coach.view();
        CHECK(finish.phase==DrillPhase::result && finish.analysis.compared && ghost);
        CHECK(finish.seconds>0 && finish.best==finish.seconds && finish.progress==1);
        worst=std::max(worst,std::abs(finish.gap));
        CHECK(std::abs(finish.gap)<1.e-5);
        for(unsigned i=0;i<100;++i) coach.step({});
        CHECK(coach.view().seconds==finish.seconds);
        coach.retry();
        CHECK(coach.view().best==finish.seconds && coach.view().attempt==2);
        CHECK(!coach.view().trace && finish.trace && finish.trace->gap.back()==float(finish.gap));
        CHECK(coach.view().phase==DrillPhase::ready);
        CHECK(coach.car().state().fuelL==lap.fuelL && coach.car().state().gear==lap.gear);
        for(unsigned i=0;i<4;++i) {
            auto wheel=coach.car().state().wheels[i];
            CHECK(wheel.speed==lap.wheels[i].speed && wheel.tireC==lap.wheels[i].tireC);
            CHECK(wheel.load==lap.wheels[i].load && wheel.wear==lap.wheels[i].wear);
        }
    }
    CHECK(run.car.state().speed==parent.speed && run.car.state().fuelL==parent.fuelL);
    CHECK(run.trial.read(defaultGhost,true).elapsed==saved.elapsed);
    run.seek(3,0,true);
    auto rival=run.trial.rehearse(GhostMode::previous,true,1);
    CHECK(rival && rival->source==Tutor::previous);
    auto latest=run.trial.rehearse(GhostMode::hidden,true,1);
    CHECK(latest && latest->source==Tutor::local);
    CornerPractice held(track,std::move(*latest));
    while(!held.view().done()) held.step({.brake=1});
    CHECK(held.view().phase!=DrillPhase::result && held.view().best==0);
    std::printf("%s %s | %u restarts | worst crossing error %.3f us\n",
                track.name(),spec(model).id,saved.corner,worst*1.e6);
}
}
int main(int argc,char** argv) {
    splitAnalysis();
    CHECK(argc==2);
    for(auto circuit:circuits) {
        Track track(circuit,argv[1]);
        verifySchool(track);
        verify(track,Car::bruma,Weather::dry);
        verify(track,Car::arco,Weather::rain);
    }
    Track track(Circuit::bahia,argv[1]);
    Simulation worker(track,true,-43,true,true,{},2);
    auto snapshot=worker.read(true);
    CHECK(worker.rehearse(true,1).has_value());
    CHECK(worker.read(true).ticks==snapshot.ticks);
    worker.controls({},false);
    CHECK(!worker.rehearse(true,1));
}
