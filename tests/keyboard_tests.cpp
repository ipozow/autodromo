#include "Check.hpp"
#include "app/Input.hpp"
#include "sim/LapRun.hpp"
#include "sim/SteeringInput.hpp"
#include <cstdio>
#include <string_view>

using namespace autodromo;
namespace {
void overlaps() {
    Input input;
    DrivingKeyboard driving;
    constexpr auto arrow=KeySource::arrows;
    for(auto first:{Key::left,Key::right}) {
        auto second=first==Key::left?Key::right:Key::left;
        int sign=first==Key::left?-1:1;
        auto change=[&](Key key,bool down,KeySource source=KeySource::standard) {
            driving.change(drivingKey(key,source),down);
            return driving.consume().keys.direction;
        };
        CHECK(change(first,true,arrow)==sign);
        CHECK(change(second,true,arrow)==-sign);
        // An auto-repeat never steals priority. A fresh A/D press does.
        CHECK(change(first,true,arrow)==-sign);
        CHECK(change(first,true)==sign);
        CHECK(change(first,false)==-sign);
        CHECK(change(second,false,arrow)==sign);
        CHECK(change(second,true,arrow)==-sign);
        CHECK(change(first,false,arrow)==-sign);
        CHECK(change(second,false,arrow)==0);
        // Releasing both between ticks cannot re-latch the first direction.
        CHECK(change(first,true)==sign);
        CHECK(change(second,true,arrow)==-sign);
        driving.change(drivingKey(second,arrow),false);
        driving.change(drivingKey(first,KeySource::standard),false);
        auto idle=driving.consume();
        CHECK(!idle.keys.direction && !idle.tap);
    }
    driving.change(DriveKey::up,true);
    driving.change(DriveKey::w,true);
    driving.change(DriveKey::s,true);
    driving.change(DriveKey::up,false);
    auto held=driving.consume().keys;
    CHECK(held.throttle && held.brake && !held.direction);
    driving.change(DriveKey::left,true);
    driving.clear();
    auto idle=driving.consume();
    CHECK(!idle.tap && !idle.keys.direction && !idle.keys.throttle && !idle.keys.brake);
    // Menu keys remain independent of the driver's keyboard.
    input.change(Key::up,true);
    input.change(Key::up,true,arrow);
    input.change(Key::up,false,arrow);
    CHECK(input.pressed(Key::up));
    input.change(Key::right,true,arrow);
    input.clear();
    CHECK(!input.pressed(Key::right) && !input.pressed(Key::up));
    input.change(Button::right,true,Panel::pause);
    CHECK(input.pressed(Key::right) && !driving.consume().keys.direction);
}
void response() {
    SteeringInput steering;
    Pose slow{.speed=10},fast{.speed=68};
    CHECK(steering.step(0,1,slow)==1);
    steering.reset();
    for(float axis:{-1.f,-.56f,0.f,.8f,1.f})
        CHECK(steering.step(axis,0,fast)==axis);
    float first=steering.step(0,-1,fast);
    CHECK(std::abs(first+.31f)<.0001f);
    for(int n=1;n<30;++n) CHECK(steering.step(0,-1,fast)==first);
    float previous=first;
    for(int n=30;n<150;++n) {
        auto current=steering.step(0,-1,fast);
        CHECK(current<=previous && current>=-1);
        previous=current;
    }
    CHECK(previous==-1);
    CHECK(steering.step(0,1,fast)==-first);
    CHECK(steering.step(-1,1,fast)==-first);
    steering.reset();
    steering.press(1);
    for(int i=0;i<4;++i) CHECK(steering.step(0,0,fast)==-first);
    CHECK(steering.step(0,0,fast)==0);
    CHECK(steering.step(.2f,0,fast)==.2f);
    steering.press(1);
    CHECK(steering.step(0,-1,fast)==first);
    steering.reset();
    CHECK(steering.step(0,0,fast)==0);

    // A spinning wheel alone, or a turning car alone, keeps full throttle.
    Pose slide{.speed=30,.lateral=-4,.yawRate=.6f,.steer=degrees(3)};
    CHECK(steering.apply({},{1,true},slide).throttle==1);
    fast.wheels[2].slipRatio=.35f;
    CHECK(steering.apply({},{1,true},fast).throttle==1);
    slide.wheels[3].slipRatio=.35f;
    auto caught=steering.apply({},{-1,true},slide);
    CHECK(caught.steer<-.85f && caught.throttle>.39f && caught.throttle<.41f);
    slide.steer=0;
    for(int i=0;i<8;++i) {
        auto command=steering.step(0,-1,slide);
        CHECK(command<-.7f && command>-.75f);
    }
    // The keyboard must never turn into a slide once the driver lets go.
    slide.steer=degrees(-3);
    auto released=steering.apply({}, {},slide);
    CHECK(!released.steer && released.centering>0 && released.centering<1);
    CHECK(steering.step(0,1,slide)>0);
    for(int i=0;i<FixedClock::hz;++i) steering.step(0,0,slide);
    CHECK(steering.step(0,0,slide)==0);
    auto pad=steering.apply({.84f,.24f,.36f},{},slide);
    CHECK(pad.steer==.36f && pad.brake==.24f && pad.throttle==.84f && !pad.centering);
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
Result run(const Track& track,Schedule test,bool shaped,unsigned laps=1,Car model=Car::bruma) {
    LapRun session(track,-43,true,{},model);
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
        command.steer=float(key);
        DrivingKeys held{key,command.throttle>0,command.brake>0};
        session.step(shaped?steering.apply({},held,session.car.state()):command);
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
void allCars(const std::filesystem::path& assets) {
    for(auto circuit:circuits) {
        Track track(circuit,assets);
        for(auto model:cars) {
            for(auto profile:{Schedule{48,.22f,0},Schedule{0,.185f,1.05f,7},Schedule{0,.16f,1.10f,11}}) {
                auto r=run(track,profile,true,1,model);
                std::printf("%s | %s | seed %u | %.3f s | %.1f km/h | peak offset %.2f m\n",
                            track.name(),spec(model).name,profile.seed,r.time,r.speed,r.peak);
                CHECK(r.time>0 && r.time<272 && r.hitAt<0 && !r.outside);
                if(model==Car::filo && track.elevated()) CHECK(r.speed>240);
            }
        }
    }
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
    if(argc==3 && std::string_view(argv[2])=="--fleet") {allCars(argv[1]);return 0;}
    CHECK(argc==2 || (argc==3 && std::string_view(argv[2])=="--sweep"));
    Track track(Circuit::panorama,argv[1]);
    overlaps();
    response();
    if(argc==3) {sweep(track);return 0;}
    for(auto profile:{Schedule{48,.22f,0},Schedule{51,.17f,1.04f},Schedule{0,.185f,.98f,1}}) {
        auto r=run(track,profile,true,profile.seed?2:1);
        std::printf("Digital | %.3f s | max %.3f m | %.1f km/h | %u changes | impact at %.1f m\n",
                    r.time,r.peak,r.speed,r.changes,r.hitAt);
        CHECK(r.time>170 && r.time<235 && r.peak<4 && r.hitAt<0 && !r.outside);
    }
}
