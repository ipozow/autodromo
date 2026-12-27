#include "Check.hpp"
#include "render/ClockDisplay.hpp"
#include "render/Metrics.hpp"
#include "app/Options.hpp"
#include "app/Review.hpp"
#include "app/Pacing.hpp"
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
using namespace autodromo;
namespace {
Options parse(std::initializer_list<std::string> flags) {
    std::vector<std::string> storage{"Autodromo"};
    storage.insert(storage.end(),flags);
    std::vector<char*> argv;
    for(auto& flag:storage) argv.push_back(flag.data());
    return arguments(int(argv.size()),argv.data());
}
void rejects(std::initializer_list<std::string> flags) {
    try { (void)parse(flags); }
    catch (const std::runtime_error&) {return;}
    CHECK(false);
}
}
int main() {
    Cadence timing;
    for(double t:{-1.,0.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()})
        timing.add(t);
    CHECK(timing.n==0);
    for(int i=1;i<=100;++i) timing.add(i);
    CHECK(timing.p95==95 && timing.p99==99 && timing.n==100);
    for(unsigned i=0;i<2*Cadence::window;++i) timing.add(1000./60);
    CHECK(std::abs(timing.fps-60)<.001 && std::abs(timing.p95-1000./60)<.001);
    CHECK(timing.n==Cadence::window && timing.p95==timing.p99);
    Pacing policy;
    Request drive;
    drive.width=3456; drive.height=2234;
    drive.displayed=timing;
    for(unsigned i=0;i<Cadence::window;++i) CHECK(policy.after(drive)==1);
    drive.displayed->add(220); // an isolated interrupt is not a slow sequence
    CHECK(policy.after(drive)==1);
    drive.paused=true;
    for(unsigned i=0;i<Cadence::window;++i) {
        drive.displayed->add(20.833);
        CHECK(policy.after(drive)==1);
    }
    drive.paused=false;
    for(unsigned i=0;i<Cadence::window-1;++i) CHECK(policy.after(drive)==1);
    CHECK(policy.after(drive)==2);
    drive.displayed=timing;
    for(unsigned i=0;i<Cadence::window;++i) CHECK(policy.after(drive)==2);
    drive.scale=.8f;
    CHECK(policy.after(drive)==1);
    for(unsigned i=0;i<Cadence::window;++i) {
        drive.displayed->add(22);
        policy.after(drive);
    }
    CHECK(policy.after(drive)==2);
    drive.preferMSL=true;
    CHECK(policy.after(drive)==1);
    drive.displayed->add(50);
    drive.width=1920;
    drive.height=1080;
    CHECK(policy.after(drive)==1);
    Metrics m;
    m.record(3);
    Pose pose;
    pose.strike.peakDeltaV=12.5f;
    for(int i=0;i<4;++i) {
        auto& w=pose.wheels[i];
        w.load=3060.f+100*i;
        w.compression=.005f*i;
        w.tireC=38.f+2*i;
        w.brakeC=240.f+75*i;
        w.deflation=i==3?1.f:.25f*i;
        w.pickup=1.f-.25f*i;
    }
    Sample sample;
    // Keep the fixture readable by the same audit tool as a live capture.
    sample.length=1802.08435f;
    sample.halfWidth=6.2f;
    sample.width=sample.outputWidth=1920;
    sample.height=sample.outputHeight=1080;
    sample.draws=sample.worldDraws=3;
    sample.mainTriangles=sample.triangles=6;
    sample.visibleBatches=1;
    sample.gpuMs=4.;
    sample.tireDamage={0,.75f,.875f,1};
    sample.setWheelState(pose);
    for(int i=0;i<4;++i) {
        CHECK(sample.wheelLoad[i]==pose.wheels[i].load);
        CHECK(sample.wheelTravel[i]==pose.wheels[i].compression);
        CHECK(sample.pickup[i]==pose.wheels[i].pickup);
    }
    for(int i=0;i<30;++i) {
        sample.id=i+1;
        sample.frameMs=i>0?10.:0.;
        m.push(sample);
    }
    CHECK(m.log.size()==3 && m.latest.id==30 && m.submitted.n==29);
    m.writeCSV("metrics-test.csv");
    std::ifstream data("metrics-test.csv");
    std::string line;
    unsigned lines=0;
    while(std::getline(data,line)) {
        CHECK(std::count(line.begin(),line.end(),',')==147);
        if(!lines) CHECK(line.ends_with("review_turn,sheet,completed,still,review_s,review_delta_s,inset_turn,inset_s,inset_ghost,light,preferred_latency,world_draws,mirror_batches,inset_batches,wire_batches,race_phase,race_position,race_laps,difficulty,rivals_main,rivals_rear,rivals_shadow,rival_triangles,car,mixed_grid,full_grid,rivals_reflected,spectators_main,spectator_triangles,"
                                      "weather,aids,interventions,damage_front,damage_rear,damage_left,damage_right,damage_drive,damage_fl,damage_fr,damage_rl,damage_rr,battery_fraction,power_kw,yaw_rate_rad_s,sideslip_rad,impact,retired,"
                                      "tire_fl_c,tire_fr_c,tire_rl_c,tire_rr_c,brake_fl_c,brake_fr_c,brake_rl_c,brake_rr_c,"
                                      "deflation_fl,deflation_fr,deflation_rl,deflation_rr,peak_delta_v_m_s,mirror_views,"
                                      "race_crossing_s,penalty_s,track_cuts,classification_pending,pickup_fl,pickup_fr,pickup_rl,pickup_rr"));
        else CHECK(line.ends_with(",38,40,42,44,240,315,390,465,0,0.25,0.5,1,12.5,0,0,0,0,0,1,0.75,0.5,0.25"));
        ++lines;
    }
    CHECK(lines==4 && thermalName(15)==std::string("N/D"));
    Metrics profiled;
    profiled.record(1);
    sample.id=1;
    sample.frequency=1000000;
    sample.stages={1,2,3,4,5,6,7,8,9};
    sample.racePhase=2;
    sample.raceLaps=sample.lap=1;
    sample.racePosition=2;
    sample.elapsed=202;
    sample.raceCrossing=201.25;
    sample.penalty=2.1;
    sample.trackCuts=2;
    sample.classificationPending=true;
    profiled.push(sample);
    profiled.writeCSV("metrics-test-profile.csv");
    std::ifstream profile("metrics-test-profile.csv");
    CHECK(std::getline(profile,line) && std::count(line.begin(),line.end(),',')==157);
    CHECK(line.ends_with(",peak_delta_v_m_s,mirror_views,race_crossing_s,penalty_s,track_cuts,classification_pending,"
                         "pickup_fl,pickup_fr,pickup_rl,pickup_rr,"
                         "gpu_hz,visibility_ms,probe_ms,shadow_ms,wet_ms,mirror_ms,"
                         "inset_ms,world_ms,bloom_ms,composite_ms"));
    CHECK(std::getline(profile,line) && std::count(line.begin(),line.end(),',')==157);
    CHECK(line.ends_with(",12.5,0,201.25,2.1,2,1,1,0.75,0.5,0.25,1000000,1,2,3,4,5,6,7,8,9"));
    for(unsigned bits=0;bits<16;++bits) CHECK(DrivingAids::unpack(bits).mask()==bits);
    CHECK(memoryMiB()>0);
    auto options=parse({"--benchmark","96","--size","3456x2234","--camera","cabin","--scale","0.8","--no-fx"});
    CHECK(options.view.width==3456 && options.view.height==2234 && options.view.camera==Camera::cabin);
    CHECK(options.frames==96 && options.scripted && options.offscreen && !options.view.useFX);
    CHECK(parse({"--capture","photo.png"}).frames==1);
    CHECK(parse({"--camera","front"}).view.camera==Camera::front);
    auto defaults=parse({});
    CHECK(!defaults.view.profileGPU && parse({"--benchmark","12","--csv","timings.csv","--profile-gpu"}).view.profileGPU);
    rejects({"--profile-gpu","--benchmark","12"});
    CHECK(defaults.view.bloom && !parse({"--no-bloom"}).view.bloom);
    CHECK(defaults.session.timed() && defaults.circuit==Circuit::panorama && defaults.ghost==GhostMode::best);
    CHECK(!parse({"--track","bahia","--practice"}).session.timed());
    auto race=parse({"--race","--track","spa","--car","filo","--laps","5","--difficulty","2"});
    CHECK(race.circuit==Circuit::spa && race.view.car==Car::filo && race.session.racing());
    CHECK(race.session.level==2 && race.session.laps==5 && !race.session.mixed);
    CHECK(parse({"--mixed-grid","--race"}).session.mixed);
    auto wet=parse({"--car","arco","--weather","storm","--guide","--abs","--traction","--stability"});
    CHECK(wet.view.car==Car::arco && wet.weatherExplicit && wet.aidsExplicit && wet.session.weather==Weather::storm);
    CHECK(wet.session.aids.line && wet.session.aids.traction && wet.session.aids.abs && wet.session.aids.stability);
    CHECK(!parse({"--abs","--no-aids"}).session.aids.active());
    CHECK(parse({"--weather","rain"}).session.weather==Weather::rain);
    rejects({"--weather","snow"});
    rejects({"--mixed-grid"});
    rejects({"--race","--practice"});
    rejects({"--race","--laps","4"});
    rejects({"--race","--difficulty","3"});
    rejects({"--laps","3"});
    rejects({"--race","--lap","2","--capture","race.png"});
    auto chase=parse({"--lap","2","--at","31","--follow","--no-ghost","--capture","time.png"});
    CHECK(chase.lap==2 && chase.follow && chase.leadSeconds==31 && chase.ghost==GhostMode::hidden);
    auto replay=parse({"--capture","review.png","--lap","3","--completed","--review","14","--cursor","2.3"});
    CHECK(replay.completed && replay.view.camera==Camera::trackside && replay.review==14 && replay.cursor==2.3);
    rejects({"--review","14"});
    rejects({"--camera","trackside"});
    rejects({"--times","--capture","invalid.png","--review","1"});
    rejects({"--completed","--capture","invalid.png"});
    {
        TrialView view{};
        CHECK(view.mode==GhostMode::best);
        view.mode=GhostMode::previous;
        view.corner=5;
        view.corners={3,4,3.9996,6,5.5,7};
        view.lastCorners={3.211,3.9,4,5.9,0,1};
        view.bestCorners={2.7,4.8,3.1,3.2,6.1,8};
        TurnHighlights peaks(view);
        CHECK(peaks.gained.turn==1 && peaks.lost.turn==2);
        CHECK(std::lround(peaks.gained.seconds*1000)==-211);
        ReviewPanel quick;
        quick.jump=-1;
        quick.sync(view);
        CHECK(quick.selected==1 && quick.jump==0);
        quick.jump=1;
        quick.sync(view);
        CHECK(quick.selected==2);
        view.mode=GhostMode::best;
        quick.jump=1;
        quick.sync(view);
        CHECK(quick.selected==4 && !quick.playing);
        quick.jump=-1;
        quick.sync(view);
        CHECK(quick.selected==2);
        view.lastCorners={};
        view.mode=GhostMode::hidden;
        quick.jump=1;
        quick.sync(view);
        CHECK(quick.selected==2 && !TurnHighlights(view).lost.turn);
        view.corner=1;
        view.lastCorners[0]=3.0004;
        CHECK(!TurnHighlights(view).gained.turn);
    }
    ReviewPanel menu;
    menu.sync({});
    menu.playOrPause();
    CHECK(!menu.playing);
    menu.sync({.corner=3,.last=166.});
    CHECK(menu.selected==3);
    menu.move(1);
    CHECK(menu.selected==1);
    menu.move(-1);
    CHECK(menu.selected==3);
    menu.playOrPause();
    menu.duration=4;
    menu.advance(.02,0);
    CHECK(menu.playing && menu.position>.019);
    menu.playOrPause();
    double p=menu.position;
    menu.advance(.05,0);
    CHECK(menu.still && std::abs(menu.position-p)<1.e-12);
    menu.advance(.05,-1);
    CHECK(menu.still && menu.position>3.8);
    menu.lens();
    CHECK(menu.camera==Camera::chase);
    menu.switchLap();
    CHECK(!menu.completed);
    menu.playing=false;
    menu.switchLap();
    CHECK(menu.completed && !menu.selected);
    CHECK(parse({"--start","6035"}).startDistance==6035);
    rejects({"--track","unknown"});
    rejects({"--lap","2"});
    rejects({"--lap","2","--practice","--capture","time.png"});
    rejects({"--lap","1","--follow","--benchmark","1"});
    rejects({"--practice","--follow","--benchmark","1"});
    rejects({"--follow"});
    CHECK(parse({"--light","sunset"}).light==Light::sunset);
    rejects({"--light","impossible"});
    rejects({"--session-smoke","--trial-smoke"});
    rejects({"--session-smoke","--practice"});
    rejects({"--no-present"});
    rejects({"--no-present","--smoke"});
    rejects({"--panel","--no-present","--garage-smoke"});
    rejects({"--session-smoke","--no-present","--fullscreen"});
    rejects({"--no-present","--garage-smoke","--latency","1"});
    CHECK(parse({"--garage-smoke","--no-present"}).noPresent);
    CHECK(parse({"--session-smoke","--no-present"}).noPresent);
    auto session=parse({"--session-smoke"});
    CHECK(session.sessionSmoke && session.view.muted && !session.frames && !session.offscreen);
    auto pair=parse({"--follow","--benchmark","24480","--no-inset"});
    CHECK(pair.follow && !pair.lap && !pair.view.autoReplay && defaults.view.autoReplay);
    CHECK(parse({"--smoke"}).view.muted);
    auto diagnostic=parse({"--trial-smoke"});
    CHECK(diagnostic.view.muted && diagnostic.follow && diagnostic.frames==170 && diagnostic.warmup==0);
    CHECK(parse({"--window-benchmark","90","--lap","2","--at","21"}).lap==2);
    rejects({"--trial-smoke","--smoke"});
    rejects({"--trial-smoke","--benchmark","50"});
    CHECK(parse({"--panel","--smoke","--latency","2"}).latency==2);
    CHECK(parse({}).latency==0);
    CHECK(parse({}).ghost==GhostMode::best);
    CHECK(parse({"--ghost","previous"}).ghost==GhostMode::previous);
    CHECK(parse({"--ghost","best"}).ghost==GhostMode::best);
    CHECK(parse({"--ghost","hidden"}).ghost==GhostMode::hidden);
    CHECK(parse({"--no-ghost"}).ghost==GhostMode::hidden);
    rejects({"--ghost","unknown"});
    // Including independently rounded splits can give a one ms discrepancy.
    SectorClock lap({75.4046,60.7317,61.7671});
    CHECK(std::lround(1000*(lap[0]+lap[1]+lap[2]))==197903);
    CHECK(std::lround(1000*(lap[0]+lap.running(1,75.8032)))==75803);
    CHECK(std::lround(1000*shownGap(3.63028,3.69167))==-62);
    rejects({"--latency","1.5"});
    rejects({"--latency","nan"});
    rejects({"--latency","0.99"});
    rejects({"--latency","2.01"});
    rejects({"--latency","1","--benchmark","20"});
    rejects({"--latency","3"});
    rejects({"--latency","2","--benchmark","100"});
    rejects({"--msaa","3"});
    rejects({"--size","4000"});
    rejects({"--size","1280x0"});
    rejects({"--camera","other"});
    rejects({"--scale","nan"});
    rejects({"--scale","0.20"});
    rejects({"--benchmark","-2"});
    rejects({"--benchmark","9999999999999999"});
    rejects({"--window-benchmark","90","--capture","photo.png"});
    rejects({"--csv","infinite.csv"});
    rejects({"--camera"});
    rejects({"--at","35"});
    rejects({"--smoke","--benchmark","300"});
}
