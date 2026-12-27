#include "Check.hpp"
#include "render/Renderer.hpp"
#include "render/Device.hpp"
#include "sim/LapRun.hpp"
#include <cstdio>

using namespace autodromo;
namespace {
using Image=std::vector<std::byte>;
unsigned changes(const Image& a,const Image& b) {
    CHECK(a.size()==b.size());
    unsigned count=0;
    for(size_t i=0;i<a.size();i+=4) {
        int difference=0;
        for(unsigned j=0;j<3;++j) difference+=std::abs(int(a[i+j])-int(b[i+j]));
        count+=difference>42;
    }
    return count;
}
float lightDelta(const Irradiance& a,const Irradiance& b) {
    float delta=0;
    for(unsigned i=0;i<ProbeTerms;++i) delta+=simd_distance(xyz(a.coefficient[i]),xyz(b.coefficient[i]));
    return delta;
}
}
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    CHECK(gpu);
    Track track(Circuit::spa,argv[1]);
    Renderer renderer(gpu.get(),track,argv[1],16,4,Light::afternoon);
    Request r{};
    r.session={Discipline::race,1,1};
    r.selected=track.id();
    r.car=Car::filo;
    r.width=1920;r.height=1080;
    r.hints=r.performance=false;
    LapRun run(track,-43,false,{},r.car,0,r.session);
    auto advance=[&](double seconds) {
        run.seek(0,seconds);
        r.pose=run.car.state();
        r.trial=run.trial.read();
        r.race=run.field();
        r.time=float(run.ticks*FixedClock::period);
    };
    const auto& sample=renderer.metrics().latest;
    auto capture=[&](const char* name) {
        renderer.draw(r);
        Image pixels(r.width*r.height*4);
        renderer.copyFrame(pixels,r.width*4);
        if(argc==3 && name) renderer.saveFrame(std::filesystem::path(argv[2])/(std::string(name)+".png"));
        CHECK(sample.id && !sample.hasGhost && !sample.ghostDraw && !sample.ghostMirror);
        return pixels;
    };
    advance(1.3);
    capture("spa-lights");
    CHECK(sample.racePosition==4 && sample.racePhase==unsigned(RacePhase::countdown));
    CHECK(sample.rivalsMain>=2 && !sample.rivalsRear && sample.rivalsShadow==rivals);
    CHECK(sample.rivalsReflected==rivals && !sample.mixedGrid && !sample.fullGrid);
    advance(5.3);
    auto moving=capture("spa-race");
    CHECK(sample.racePhase==unsigned(RacePhase::racing) && sample.raceLaps==1 && sample.difficulty==1);
    CHECK(sample.rivalsMain>=2 && sample.rivalsRear>0 && sample.rivalsShadow==rivals);
    auto lean=sample.rivalTriangles;
    const auto light=renderer.readIrradiance();
    r.fullGrid=true;
    auto reference=capture("spa-full");
    const auto reduced=changes(moving,reference);
    CHECK(sample.fullGrid && lean>0 && lean*2<sample.rivalTriangles);
    CHECK(lightDelta(renderer.readIrradiance(),light)<.0001f);
    CHECK(reduced<r.width*r.height/60);
    std::printf("Grid LOD | %u -> %u competitor triangles | %u pixels above threshold\n",
                sample.rivalTriangles,lean,reduced);
    r.fullGrid=false;
    r.camera=Camera::cabin;
    capture("spa-cabin");
    CHECK(sample.rivalsMain && sample.rivalsRear && sample.camera==unsigned(Camera::cabin));
    // The slot containing the exterior race is now reused at the exact
    // same pose. Neither the cube nor the mirror may keep old competitors.
    r.camera=Camera::chase;
    r.race={};
    r.session={Discipline::practice};
    auto alone=capture("spa-solo");
    CHECK(!sample.racePhase && !sample.rivalsMain && !sample.rivalsRear && !sample.rivalsShadow);
    CHECK(!sample.rivalTriangles && !sample.crowdTriangles && !sample.spectators && changes(alone,moving)>80000);
    CHECK(lightDelta(renderer.readIrradiance(),light)>.0001f);

    r.session={Discipline::race,1,1};
    r.race=run.field();
    r.race.clean=false;
    // The first excursion changes bonus eligibility. It is the most
    // recent adjudication that starts the timed penalty notification.
    auto& driver=r.race.entries[0];
    driver.lastCutAt=r.race.cutAt=r.race.seconds-.1;
    driver.cuts=1;
    driver.penalty=1;
    auto firstPenalty=capture("spa-track-limits");
    CHECK(changes(moving,firstPenalty)>800 && sample.trackCuts==1 && sample.penalty==1);
    r.race.seconds+=4;
    driver.lastCutAt=r.race.seconds;
    driver.cuts=2;
    driver.penalty=2.3;
    auto total=capture("spa-total-penalty");
    CHECK(changes(total,firstPenalty)>150 && sample.trackCuts==2 && sample.penalty==2.3);
    r.race.seconds+=4;
    auto expired=capture(nullptr);
    CHECK(changes(expired,total)>800 && sample.trackCuts==2 && sample.penalty==2.3);
    r.race=run.field();
    r.touch.screen={844,390,47,0,47,21};
    r.width=2532;r.height=1170;r.scale=.67f;r.preferMSL=true;
    advance(0);
    capture("phone-race");
    CHECK(sample.rivalsMain && sample.rivalsRear && !sample.metalFX && sample.width<r.width);
    advance(25.4);
    capture("phone-eau");
    CHECK(sample.rivalsMain && sample.racePhase==unsigned(RacePhase::racing));
    advance(260);
    CHECK(r.race.complete());
    r.paused=true;
    auto results=capture("phone-results");
    CHECK(sample.bestLap>0 && sample.racePhase==unsigned(RacePhase::classified));
    r.touch={};r.width=1920;r.height=1080;r.scale=1;
    capture("spa-results");
    CHECK(!results.empty() && sample.racePosition==r.race.position);
    r.session.mixed=true;
    LapRun mixed(track,-43,false,{},r.car,0,r.session);
    mixed.seek(0,6.6);
    r.race=mixed.field();
    r.pose=mixed.car.state();
    r.time=float(mixed.ticks*FixedClock::period);
    r.paused=false;
    auto multi=capture("spa-mixed");
    CHECK(sample.mixedGrid && !sample.fullGrid && sample.rivalsMain && sample.rivalsRear && sample.rivalsReflected);
    CHECK(changes(moving,multi)>60000);
    r.fullGrid=true;
    capture("spa-mixed-full");
    CHECK(sample.mixedGrid && sample.fullGrid && sample.rivalsMain && sample.rivalsRear);
    r.camera=Camera::front;
    capture("spa-stands");
    CHECK(sample.spectators && sample.crowdTriangles>=sample.spectators*24);
    r.camera=Camera::chase;
    // Follow a rival exiting La Source. Both draws use the exact same
    // transforms and frame slot contents apart from physical tyre marks.
    r.fullGrid=false;
    mixed.seek(0,11.05);
    r.race=mixed.field();
    r.pose=mixed.car.state();
    r.time=float(mixed.ticks*FixedClock::period);
    r.trail=mixed.wake();
    RivalTrails traffic;
    mixed.race->readTrails(traffic);
    auto clean=capture(nullptr);
    auto baseline=sample.mainTriangles;
    r.traffic=&traffic;
    auto wake=capture("spa-rubber");
    auto extra=sample.mainTriangles-baseline;
    std::printf("Opponent wakes | %u triangles | %u changed pixels above threshold\n",extra,changes(wake,clean));
    CHECK(sample.mainTriangles>baseline && extra<=4*rivals*TireTrail::maxSegments && wake!=clean);
    // Place the entire mixed field behind the chase camera. Under a
    // completely overcast sky only the cube renders these competitors.
    r.traffic=nullptr;
    r.hud=false;
    r.session.weather=Weather::storm;
    for(unsigned i=0;i<rivals;++i) {
        auto& p=r.race.opponents[i];
        p=r.pose;
        p.position-=direction(r.pose.heading)*(11.f+3.75f*i);
        p.position+=rightOf(direction(r.pose.heading))*(i%2?2.f:-2.f);
    }
    auto overcast=capture(nullptr);
    CHECK(sample.rivalsReflected==rivals && sample.rivalTriangles);
    CHECK(!sample.rivalsShadow && !sample.rivalsMain && !sample.rivalsRear);
    auto cube=renderer.readIrradiance();
    r.session.weather=Weather::dry;
    capture(nullptr);
    CHECK(sample.rivalsShadow==rivals && sample.rivalsReflected==rivals);
    r.session.weather=Weather::storm;
    CHECK(!changes(overcast,capture(nullptr)));
    CHECK(lightDelta(renderer.readIrradiance(),cube)<.0001f);
    std::puts("Race scene, lights, rear traffic, local reflections, LOD, phone layout, mixed field, tyre marks and results passed.");
}
