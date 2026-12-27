#include "Check.hpp"
#include "render/Guidance.hpp"
#include "sim/TireTrail.hpp"
#include <cstdio>
using namespace autodromo;

namespace {
// Check every speed stencil around the complete loop, including a
// transition into and out of each degraded state on the same renderer.
void limits(const Track& track,Car car,Weather weather,Guidance& guide) {
    auto profile=[&](const Pose& p) {
        std::vector<float> limits;
        FrameData f{};
        for(float station=0;station<track.length();station+=85.f) {
            guide.sample(f,station,car,weather,p);
            CHECK(f.route.y==track.length());
            for(auto g:f.guide) {
                CHECK(std::isfinite(g.x) && g.y>=17.99f && g.y<375.f);
                limits.push_back(g.y);
            }
        }
        return limits;
    };
    const auto good=profile({});
    float worst=0.f;
    auto reduction=[&](const Pose& pose) {
        const auto reduced=profile(pose);
        float difference=0;
        for(size_t i=0;i<good.size();++i) {
            worst=std::max(worst,reduced[i]-good[i]);
            difference+=good[i]-reduced[i];
        }
        return difference/good.size();
    };
    FrameData clear{},loaded{};
    guide.sample(clear,0,car,weather);
    for(int i=0;i<4;++i) {
        Pose p;
        p.wheels[i].pickup=1;
        guide.sample(loaded,0,car,weather,p);
        for(unsigned k=0;k<GuideSamples;++k) {
            CHECK(loaded.guide[k].x==clear.guide[k].x);
            CHECK(loaded.guide[k].y<=clear.guide[k].y);
            if(k<4) CHECK(loaded.guide[k].y<clear.guide[k].y);
            if(k>=10) CHECK(loaded.guide[k].y==clear.guide[k].y);
        }
    }
    Pose worn;
    for(auto& wheel:worn.wheels) wheel.tireC=180.f;
    float rubber=reduction(worn);
    Pose hot;
    for(auto& wheel:hot.wheels) wheel.brakeC=794.f;
    float fade=reduction(hot);
    Pose dented;
    dented.damage.front=dented.damage.rear=.64f;
    float aero=reduction(dented);
    Pose engine;
    engine.damage.drive=.72f;
    float power=reduction(engine);
    Pose flat;
    flat.damage.tires[3]=.72f;
    for(auto speed:profile(flat)) CHECK(speed<=60.f);
    auto first=profile(flat);
    flat.wheels[3].deflation=1.f;
    CHECK(first==profile(flat));
    auto empty=[&](const Pose& p) {
        FrameData f{};
        guide.sample(f,0,car,weather);
        guide.sample(f,0,car,weather,p);
        CHECK(!f.route.y);
    };
    if(spec(car).electric()) {
        Pose battery;
        battery.battery=Vehicle::lowCharge*.26f;
        CHECK(reduction(battery)>1);
        battery.battery=0;
        empty(battery);
    }
    engine.damage.drive=1;
    empty(engine);
    CHECK(profile({})==good);
    std::printf("%s %s %s | km/h reduction | rubber %.2f, fade %.2f, panels %.2f, power %.2f | worst gain %.4f\n",
                track.name(),spec(car).id,weatherTitle(weather),rubber,fade,aero,power,worst);
    CHECK(rubber>1 && fade>.1f && aero>0 && power>1);
    CHECK(worst==0);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    Pose p;
    auto& tyre=p.wheels[0];
    tyre.surface=Surface::gravel;
    tyre.load=3400;
    tyre.pickup=.75f;
    CHECK(TireTrail::signal(p,tyre)==0);
    p.speed=24;
    float gravel=TireTrail::signal(p,tyre);
    tyre.surface=Surface::kerb;
    auto dust=TireTrail::signal(p,tyre);
    CHECK(gravel<dust && dust<0);
    tyre.surface=Surface::asphalt;
    CHECK(TireTrail::signal(p,tyre)==dust);
    tyre.slip=.90f;
    CHECK(TireTrail::signal(p,tyre)>0);
    tyre.slip=0;
    tyre.load=0;
    CHECK(TireTrail::signal(p,tyre)==0);
    for(auto id:circuits) {
        Track track(id,argv[1]);
        Guidance guide(track);
        for(auto model:cars) for(auto weather:{Weather::dry,Weather::rain,Weather::storm})
            limits(track,model,weather,guide);
    }
}
