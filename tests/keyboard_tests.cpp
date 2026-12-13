#include "Check.hpp"
#include "sim/LapRun.hpp"
#include "sim/SteeringInput.hpp"
#include <cstdio>
#include <string_view>

using namespace autodromo;
namespace {
void response() {
    SteeringInput steering;
    CHECK(steering.step(0,1,10)==1);
    for(float axis:{-1.f,-.56f,0.f,.8f,1.f})
        CHECK(steering.step(axis,0,65)==axis);
    float first=steering.step(0,-1,68);
    CHECK(std::abs(first+.31f)<.0001f);
    for(int n=1;n<30;++n) CHECK(steering.step(0,-1,68)==first);
    float previous=first;
    for(int n=30;n<150;++n) {
        auto current=steering.step(0,-1,68);
        CHECK(current<=previous && current>=-1);
        previous=current;
    }
    CHECK(previous==-1);
    CHECK(steering.step(0,1,68)==-first);
    CHECK(steering.step(1,1,68)==1);
    steering.reset();
    CHECK(steering.step(0,1,68)==-first);
    CHECK(steering.step(.2f,0,68)==.2f);
    CHECK(steering.step(0,-1,68)==first);
}

struct Schedule {
    int interval; // ticks. 0 selects varying, deterministic press durations
    float threshold,pace; // zero pace selects the straight centreline run
    unsigned seed{};
};
struct Result {
    double time,rms,variation;
    float peak,hitAt,speed;
    unsigned changes,outside;
};
Result run(const Track& track,Schedule test,bool shaped,unsigned laps=1) {
    LapRun session(track);
    SteeringInput steering;
    Controls command;
    float peak=0,hit=-1,top=0,previous=0;
    unsigned changes=0,outside=0;
    double sum=0,variation=0;
    int key=0,remaining=0;
    unsigned replayed=0,seen=0;
    unsigned rng=test.seed;
    while(session.ticks<FixedClock::hz*272*laps && session.trial.lap()<=laps) {
        if(remaining==0) {
            float s=session.car.contact().road.distance;
            auto target=test.pace?session.car.benchmarkInput(test.pace*(1.f+.024f*std::sin(s*.0156f)),
                                                             .69f*std::sin(.0245f*s)):
                                  session.car.benchmarkInput();
            command.throttle=float(target.throttle>.35f);
            command.brake=float(target.brake>.26f);
            int next=(target.steer>test.threshold)-(target.steer<-test.threshold);
            changes+=next!=key;
            key=next;
            rng=rng*1664525u+1013904223u;
            remaining=test.interval?test.interval:18+int((rng>>16)%40);
        }
        --remaining;
        command.steer=shaped?steering.step(0,key,session.car.state().speed):float(key);
        session.step(command);
        if(laps>1 && session.trial.lap()==2 && !(session.ticks%4)) {
            auto view=session.trial.read();
            seen+=view.hasGhost;
            if(view.inset) {
                CHECK(view.corner>0 && view.corner<=23 && view.lastCorners[view.corner-1]>0);
                CHECK(std::abs(view.cornerDelta-view.cornerTime+view.lastCorners[view.corner-1])<1e-6);
                replayed|=1u<<(view.corner-1);
            }
        }
        const auto& p=session.car.state();
        auto& c=session.car.contact();
        float offset=std::abs(c.offset);
        if(p.impact>0 && hit<0) hit=c.road.distance;
        peak=std::max(peak,offset);
        top=std::max(top,p.kmh());
        outside+=offset>c.road.width;
        sum+=offset*offset;
        variation+=std::abs(p.lateralG-previous);
        previous=p.lateralG;
    }
    if(laps>1) {
        CHECK(session.trial.lap()==laps+1 && seen>60*160 && replayed==(1u<<23)-1);
        std::printf("Second lap | %u ghost frames | all 23 comparisons\n",seen);
    }
    return {session.trial.read().last,std::sqrt(sum/session.ticks),variation*FixedClock::hz/session.ticks,
            peak,hit,top,changes,outside};
}
void sweep(const Track& track) {
    std::puts("profile,interval_ticks,threshold,pace,seed,lap_s,rms_m,variation_g_s,max_m,hit_m,top_kmh,changes,outside_steps");
    auto pair=[&](Schedule s) {
        for(bool shaped:{false,true}) {
            auto result=run(track,s,shaped);
            std::printf("%s,%d,%.3f,%.3f,%u,%.6f,%.6f,%.6f,%.6f,%.3f,%.3f,%u,%u\n",
                      shaped?"progressive":"direct",s.interval,s.threshold,s.pace,s.seed,
                      result.time,result.rms,result.variation,result.peak,result.hitAt,result.speed,
                      result.changes,result.outside);
        }
    };
    for(int ticks:{16,24,30,34,40,44,48,52,56})
        for(float threshold:{.14f,.22f,.30f,.38f}) pair({ticks,threshold,0});
    for(int ticks:{19,27,33,39,43,46,51,54,57})
        for(float threshold:{.17f,.26f,.33f}) for(float pace:{.92f,1.04f})
            pair({ticks,threshold,pace});
    for(unsigned seed=1;seed<=32;++seed)
        pair({0,.12f+.065f*(seed%4),seed%2?.98f:1.03f,seed});
    // Reserve a separate set of irregular schedules for validation.
    for(unsigned seed=1001;seed<=1128;++seed)
        pair({0,.12f+.01f*(seed%23),.94f+.01f*((seed*7)%11),seed});
}
}
int main(int argc,char** argv) {
    CHECK(argc==2 || (argc==3 && std::string_view(argv[2])=="--sweep"));
    Track track(Circuit::panorama,argv[1]);
    response();
    if(argc==3) {sweep(track);return 0;}
    for(auto profile:{Schedule{48,.22f,0},Schedule{51,.17f,1.04f},Schedule{0,.185f,.98f,1}}) {
        auto r=run(track,profile,true,profile.seed?2:1);
        std::printf("Digital | %.3f s | max %.3f m | %.1f km/h | %u changes | impact at %.1f m\n",
                    r.time,r.peak,r.speed,r.changes,r.hitAt);
        CHECK(r.time>170 && r.time<235 && r.peak<4 && r.hitAt<0 && !r.outside);
    }
}
