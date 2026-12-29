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
    CHECK(timing.overBudget==84 && timing.worstMs==100);
    static_assert(displayTarget(100)==100 && displayTarget(120)==60 && displayTarget(144)==72);
    for(unsigned i=0;i<2*Cadence::window;++i) timing.add(1000./60);
    CHECK(std::abs(timing.fps-60)<.001 && std::abs(timing.p95-1000./60)<.001);
    CHECK(timing.n==Cadence::window && timing.p95==timing.p99);
    CHECK(!timing.overBudget && timing.worstMs==Cadence::budget);
    Cadence burst=timing;
    burst.add(20.1);
    burst.add(17.5);
    CHECK(burst.overBudget==2 && burst.worstMs==20.1f);
    for(unsigned j=0;j<Cadence::window-1;++j) burst.add(10.);
    CHECK(burst.overBudget==1 && burst.worstMs==17.5f);
    burst.add(10.);
    CHECK(!burst.overBudget && burst.worstMs==10.f);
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
    CHECK(parse({}).view.adaptive);
    CHECK(parse({"--wheel"}).wheel && !parse({"--wheel"}).feedback);
    CHECK(parse({"--ffb","0.10"}).wheel && parse({"--ffb","0.10"}).feedback==.10f);
    rejects({"--ffb","0.40"});
    rejects({"--ffb","nan"});
    rejects({"--wheel","--window-benchmark","90"});
    auto stint=parse({"--race","--tires","hard","--pit-tires","soft"});
    CHECK(stint.session.setup.compound==Compound::endurance && stint.session.weekend.strategy &&
          stint.session.weekend.tires==Compound::soft);
    rejects({"--tires","auto"});
    rejects({"--race","--pit-tires","bland"});
    auto highRate=drive;highRate.adaptive=true;highRate.targetHz=100;
    CHECK(defaultLatency(highRate)==2 && policy.after(highRate)==2);
    highRate.targetHz=60;
    CHECK(defaultLatency(highRate)==1);
    {
        Pacing safety;
        Sample sample;
        sample.timeline=true;
        sample.outputWidth=highRate.width;
        sample.outputHeight=highRate.height;
        sample.latency=1;
        sample.callbackTime=8.;
        sample.targetTime=8.+1./60;
        sample.gpuEnd=8.015;
        sample.id=1;
        for(int j=0;j<9;++j) CHECK(safety.after(highRate,&sample)==1);
        for(unsigned j=2;j<=24;++j) {
            sample.id=j;
            sample.gpuEnd=j==3?8.018:8.009;
            CHECK(safety.after(highRate,&sample)==1);
        }
        sample.gpuEnd=8.0149;
        for(unsigned j=25;j<=27;++j) {
            sample.id=j;
            CHECK(safety.after(highRate,&sample)==(j==27?2:1));
        }
        highRate.scale=.75f;
        CHECK(safety.after(highRate,&sample)==2);
        highRate.width=1440;
        CHECK(safety.after(highRate,&sample)==1);
    }
    {
        // With a grid, repeated 13 ms finishes can exhaust the remaining
        // 3.67 ms with one dispatch delay. Solo sessions stay responsive.
        Request race=highRate;
        race.session.mode=Discipline::race;
        Pacing grid,solo;
        Sample f;
        f.timeline=true; f.latency=1;
        f.outputWidth=race.width; f.outputHeight=race.height;
        f.callbackTime=6.; f.targetTime=6.+1./60; f.gpuEnd=6.013;
        for(unsigned i=1;i<=3;++i) {
            f.id=i;
            CHECK(grid.after(race,&f)==(i==3?2:1));
            CHECK(solo.after(highRate,&f)==1);
        }
        race.duel.active=true;
        CHECK(!protectGrid(race));
        race.duel.active=false;
        race.touch.screen={844,390};
        CHECK(!protectGrid(race));
        race.touch.screen={};
        race.adaptive=false;
        CHECK(!protectGrid(race));
    }
    CHECK(parse({"--light","night"}).light==Light::night);
    CHECK(parse({"--light","cycle"}).light==Light::cycle);
    CHECK(parse({"--practice","--dynamic"}).session.changing());
    CHECK(parse({"--dynamic","--race"}).session.changing());
    rejects({"--dynamic"});
    auto custom=parse({"--practice","--brake-bias","1","--rear-trim","-3","--bump","4",
                       "--rebound","3","--bars","-4","--coast-lock","-2","--aero-balance","-1","--gearing","2"});
    CHECK(custom.session.setup.tune==ChassisSettings({1,-3,4,3,-4,-2,-1,2}));
    rejects({"--race","--rear-trim","-1","--pressure","165"});
    rejects({"--practice","--gearing","5"});
    CHECK(!parse({"--scale","0.9"}).view.adaptive);
    CHECK(parse({"--window-benchmark","80","--adaptive"}).view.adaptive);
    rejects({"--benchmark","60","--adaptive"});
    CHECK(parse({"--benchmark","60","--paced","--adaptive"}).view.adaptive);
    rejects({"--scale","0.88","--adaptive"});
    AdaptiveScale governor;
    Request autoView;
    autoView.adaptive=true;
    autoView.width=1920; autoView.height=1080;
    Sample frame;
    frame.outputWidth=1920; frame.outputHeight=1080;
    auto run=[&](unsigned n,double cost) {
        while(n--) {
            ++frame.id; frame.gpuMs=cost;
            frame.width=std::lround(1920*autoView.scale);
            frame.height=std::lround(1080*autoView.scale);
            governor.update(autoView,frame);
        }
    };
    run(1,53); run(23,10);
    CHECK(autoView.scale==1);
    run(24,19);
    CHECK(autoView.scale==.9f);
    run(120,10);
    CHECK(autoView.scale==.9f);
    run(24,10);
    CHECK(autoView.scale==1);
    frame.timeline=true;
    frame.queuedMs=2.8;
    frame.cpuMs=.8;
    frame.physicsMs=.25;
    run(24,12.5);
    CHECK(autoView.scale==.9f);
    autoView.latency=2;
    run(144,10);
    CHECK(autoView.scale==1);
    autoView.latency=1;
    frame.queuedMs=-.02;
    frame.cpuMs=frame.physicsMs=0;
    run(24,14.8);
    CHECK(autoView.scale==.9f);
    run(1,18.1); run(23,10);
    CHECK(autoView.scale==.9f);
    for(int i=0;i<3;++i) {run(7,10);run(1,14.24);}
    CHECK(autoView.scale==.82f);
    // Delayed submission alone cannot lower 1080p to 540p with the GPU
    // finishing in under 10 ms. True sustained pressure still can.
    for(int i=0;i<6;++i) {
        frame.queuedMs=0; frame.cpuMs=0;
        run(20,9.4);
        frame.queuedMs=3.5; frame.cpuMs=1.1;
        run(4,9.4);
        CHECK(autoView.scale==.82f);
    }
    frame.queuedMs=frame.cpuMs=0;
    run(144,9);
    CHECK(autoView.scale==.9f);
    autoView.targetHz=100;
    run(1,9);
    CHECK(autoView.scale==1.f);
    autoView.targetHz=60;
    frame.timeline=false;
    run(144,26);
    CHECK(autoView.scale==.5f);
    autoView.paused=true;
    run(144,4);
    CHECK(autoView.scale==.5f);
    autoView.paused=false;
    autoView.session.mode=Discipline::race;
    frame.timeline=true;
    autoView.latency=2;
    // Replay a 60 Hz race with intermittent long dispatch waits.
    // Fixed-cost work is still present at half scale. Recover after
    // six healthy batches per step even with a few queue spikes.
    auto traffic=[&] {
        frame.queuedMs=.8; frame.cpuMs=.6;
        run(22,9.6);
        frame.queuedMs=3.5; frame.cpuMs=1.4;
        run(2,11.);
    };
    for(int i=0;i<24;++i) traffic();
    CHECK(autoView.scale==.82f);
    for(int i=0;i<12;++i) traffic();
    CHECK(autoView.scale==.82f);
    frame.queuedMs=0; frame.cpuMs=0;
    run(24,16.);
    CHECK(autoView.scale==.75f);
    frame.thermal=2;
    run(144,6.);
    CHECK(autoView.scale==.75f);
    frame.thermal=0;
    autoView.adaptive=false;
    autoView.scale=.8f;
    run(144,32);
    CHECK(autoView.scale==.8f);
    autoView.adaptive=true;
    autoView.touch.screen={844,390,47,0,47,21};
    run(1,8);
    CHECK(autoView.scale==.67f);
    run(48,25);
    CHECK(autoView.scale==.5f && !autoView.motion && !autoView.bloom && !autoView.contacts);
    frame.thermal=1;
    run(280,4);
    CHECK(autoView.scale==.5f);
    frame.thermal=0;
    run(1000,4);
    CHECK(autoView.scale==.82f && autoView.motion && autoView.bloom && autoView.contacts);
    autoView.touch.limited=true;
    autoView.scale=.55f;
    run(84,7);
    CHECK(autoView.scale==.55f);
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
        w.kPa=193.f+i;
        w.friction=.5f+.25f*i;
        w.swept=.0625f*(i+1);
        w.wear=.125f*i;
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
    sample.compound=2;
    sample.pitCompound=3;
    sample.range=17500;
    sample.energyPerLap=2.25f;
    sample.goalMetres=3300;
    sample.forecastFilm=.75f;
    for(int i=0;i<4;++i) {
        CHECK(sample.wheelLoad[i]==pose.wheels[i].load);
        CHECK(sample.wheelTravel[i]==pose.wheels[i].compression);
        CHECK(sample.pickup[i]==pose.wheels[i].pickup);
        CHECK(sample.wear[i]==pose.wheels[i].wear && sample.kPa[i]==pose.wheels[i].kPa);
        CHECK(sample.friction[i]==pose.wheels[i].friction && sample.swept[i]==pose.wheels[i].swept);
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
        CHECK(std::count(line.begin(),line.end(),',')==189);
        if(!lines) CHECK(line.ends_with("review_turn,sheet,completed,still,review_s,review_delta_s,inset_turn,inset_s,inset_ghost,light,preferred_latency,world_draws,mirror_batches,inset_batches,wire_batches,race_phase,race_position,race_laps,difficulty,rivals_main,rivals_rear,rivals_shadow,rival_triangles,car,mixed_grid,full_grid,rivals_reflected,spectators_main,spectator_triangles,"
                                      "weather,aids,interventions,damage_front,damage_rear,damage_left,damage_right,damage_drive,damage_fl,damage_fr,damage_rl,damage_rr,battery_fraction,power_kw,yaw_rate_rad_s,sideslip_rad,impact,retired,"
                                      "tire_fl_c,tire_fr_c,tire_rl_c,tire_rr_c,brake_fl_c,brake_fr_c,brake_rl_c,brake_rr_c,"
                                      "deflation_fl,deflation_fr,deflation_rl,deflation_rr,peak_delta_v_m_s,mirror_views,"
                                      "race_crossing_s,penalty_s,track_cuts,classification_pending,pickup_fl,pickup_fr,pickup_rl,pickup_rr,"
                                      "wear_fl,wear_fr,wear_rl,wear_rr,kpa_fl,kpa_fr,kpa_rl,kpa_rr,fuel_l,litres_hour,clutch,grime,tumbling,dynamic_weather,rain,water_film,cloud_cover,race_grid,qualifying_s,yellow,local_yellow,pit_request,pit_service,pit_remaining_s,pit_stops,sporting_penalty_s,mu_fl,mu_fr,mu_rl,mu_rr,compound,pit_compound,range_m,energy_per_lap,goal_m,forecast_film,incidents,depleted,swept_fl,swept_fr,swept_rl,swept_rr"));
        else CHECK(line.ends_with(",38,40,42,44,240,315,390,465,0,0.25,0.5,1,12.5,0,0,0,0,0,1,0.75,0.5,0.25,0,0.125,0.25,0.375,193,194,195,196,48,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0.5,0.75,1,1.25,2,3,17500,2.25,3300,0.75,0,0,0.0625,0.125,0.1875,0.25"));
        ++lines;
    }
    CHECK(lines==4 && thermalName(15)==std::string("N/D"));
    const std::array<double,3> serial{16.5,8.,7.25};
    m.writeCSV("metrics-serial.csv",serial);
    std::ifstream budget("metrics-serial.csv");
    CHECK(std::getline(budget,line) && line.ends_with(",serial_ms"));
    CHECK(std::getline(budget,line) && line.ends_with(",16.5"));
    CHECK(std::getline(budget,line) && line.ends_with(",8"));
    CHECK(std::getline(budget,line) && line.ends_with(",7.25"));
    bool missing=false;
    try {m.writeCSV("metrics-serial.csv",std::span(serial).first(2));}
    catch(const std::invalid_argument&) {missing=true;}
    CHECK(missing);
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
    CHECK(std::getline(profile,line) && std::count(line.begin(),line.end(),',')==199);
    CHECK(line.ends_with(",peak_delta_v_m_s,mirror_views,race_crossing_s,penalty_s,track_cuts,classification_pending,"
                         "pickup_fl,pickup_fr,pickup_rl,pickup_rr,"
                         "wear_fl,wear_fr,wear_rl,wear_rr,kpa_fl,kpa_fr,kpa_rl,kpa_rr,fuel_l,litres_hour,clutch,grime,tumbling,dynamic_weather,rain,water_film,cloud_cover,race_grid,qualifying_s,yellow,local_yellow,pit_request,pit_service,pit_remaining_s,pit_stops,sporting_penalty_s,mu_fl,mu_fr,mu_rl,mu_rr,compound,pit_compound,range_m,energy_per_lap,goal_m,forecast_film,incidents,depleted,swept_fl,swept_fr,swept_rl,swept_rr,"
                         "gpu_hz,visibility_ms,probe_ms,shadow_ms,wet_ms,mirror_ms,"
                         "inset_ms,world_ms,bloom_ms,composite_ms"));
    CHECK(std::getline(profile,line) && std::count(line.begin(),line.end(),',')==199);
    CHECK(line.ends_with(",12.5,0,201.25,2.1,2,1,1,0.75,0.5,0.25,0,0.125,0.25,0.375,193,194,195,196,48,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0.5,0.75,1,1.25,2,3,17500,2.25,3300,0.75,0,0,0.0625,0.125,0.1875,0.25,1000000,1,2,3,4,5,6,7,8,9"));
    for(unsigned bits=0;bits<16;++bits) CHECK(DrivingAids::unpack(bits).mask()==bits);
    CHECK(memoryMiB()>0);
    auto options=parse({"--benchmark","96","--size","3456x2234","--camera","cabin","--scale","0.8","--no-fx"});
    CHECK(options.view.width==3456 && options.view.height==2234 && options.view.camera==Camera::cabin);
    CHECK(options.frames==96 && options.scripted && options.offscreen && !options.view.useFX);
    CHECK(parse({"--benchmark","96","--serial"}).serial);
    CHECK(parse({"--benchmark","96","--paced"}).paced);
    rejects({"--benchmark","96","--serial","--paced"});
    rejects({"--window-benchmark","96","--paced"});
    rejects({"--capture","test.png","--paced"});
    rejects({"--capture","photo.png","--serial"});
    rejects({"--window-benchmark","96","--serial"});
    CHECK(parse({"--capture","photo.png"}).frames==1);
    CHECK(parse({"--camera","front"}).view.camera==Camera::front);
    auto defaults=parse({});
    CHECK(!defaults.view.profileGPU && parse({"--benchmark","12","--csv","timings.csv","--profile-gpu"}).view.profileGPU);
    rejects({"--profile-gpu","--benchmark","12"});
    CHECK(defaults.view.bloom && !parse({"--no-bloom"}).view.bloom);
    CHECK(defaults.view.contacts && !parse({"--no-ao"}).view.contacts);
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
