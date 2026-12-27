#pragma once
#include "app/DriveSound.hpp"
#include "sim/LapRun.hpp"
#include "render/Renderer.hpp"
#include "render/Device.hpp"
#include <algorithm>
#include <cstdio>
#include <numeric>
#include <vector>
#include <stdexcept>

namespace spot {
using namespace autodromo;
constexpr int fps=30, hz=FixedClock::hz, turn=14, exitGapMs=147;
static_assert(hz==240 && TimeTrial::sampleRate==120);
struct Eye {
    float along{}, side{}, height{};
    V3 position(const Pose& p) const {
        auto f=direction(p.heading);
        return xz(p.position,p.height)
            +along*xz(f*std::cos(p.roadPitch),std::sin(p.roadPitch))
            +side*xz(rightOf(f)) + V3{0,height,0};
    }
};
struct Take {
    int lap=1; // 0 for the grid, 3 for the two-lap local replay
    double time=0;
    Camera camera=Camera::chase;
    Light light=Light::day;
    bool hud=false;
    Eye mount{};
    Request frame{};
    Sound sound{};
    // Ratio of the uncropped film gate to the delivered frame, optical centre within it.
    float zoom=1, x=.5f, y=.5f;
    bool replay() const {return lap==3;}
    bool tracking() const {return camera==Camera::trackside && mount.height>0;}
};

inline void sample(std::vector<Take>& shots,const Track& track) {
    std::vector<int> order(shots.size());
    std::iota(order.begin(),order.end(),0);
    std::stable_sort(order.begin(),order.end(),[&](int a,int b) {
        return std::tie(shots[a].lap,shots[a].time)<std::tie(shots[b].lap,shots[b].time);
    });
    LapRun engine(track);
    engine.seek(0,0,true);
    int lap=0;
    unsigned firstTick=0;
    for(int i:order) {
        auto& s=shots[i];
        auto& f=s.frame;
        f.selected=track.id();
        f.selectedLight=s.light;
        f.hints=f.performance=false;
        f.camera=s.camera;
        f.hud=s.hud;
        while(lap<s.lap) {
            ++lap;
            while(int(engine.trial.lap())<lap && engine.ticks<450*hz) engine.step();
            if(int(engine.trial.lap())!=lap) throw std::runtime_error("Vuelta de prueba incompleta");
            firstTick=engine.ticks;
        }
        if(s.replay()) {
            auto review=engine.trial.review(defaultGhost,true,turn,s.time,true);
            if(!review || !review->timing.hasGhost || review->timing.lap!=2 || s.time>=review->clip.duration)
                throw std::runtime_error("No se pudo reconstruir la comparación de The Dipper");
            auto& clip=review->clip;
            auto ms=[](double seconds){return std::lround(1000*seconds);};
            if(!clip.trace || ms(clip.turnTime)!=4868 || ms(clip.comparison)!=4721 ||
               ms(clip.trace->apexGap)!=87 || ms(clip.turnTime-clip.comparison)!=exitGapMs)
                throw std::runtime_error("Han cambiado los parciales del montaje");
            f=turnView(f,*review,track,s.camera,false);
        } else {
            double tick=firstTick+s.time*hz;
            unsigned target=unsigned(std::ceil(tick));
            while(engine.ticks<target) engine.step();
            if(engine.ticks!=target) throw std::runtime_error("Muestreo no secuencial");
            f.pose=engine.car.sample(float(1.+tick-target));
            f.time=float(tick/hz);
            f.trial=engine.trial.read();
            f.trail=engine.wake();
        }
        if(s.tracking()) f.observer=s.mount.position(f.pose);
        s.sound=s.tracking()?driveSound(f.pose,false,false):driveSound(f);
    }
}
struct Stage {
    const char* assets;
    const Track& track;
    NS::SharedPtr<MTL::Device> device=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    std::unique_ptr<Renderer> renderer;
    Light light{};
    std::vector<std::byte> pixels;
    Stage(const char* resources,const Track& circuit):assets(resources),track(circuit) {
        if(!device) throw std::runtime_error("Falta el dispositivo Metal");
        queryDevice(device.get());
    }
    void shoot(Request& frame,unsigned width,unsigned height) {
        if(!renderer || light!=frame.selectedLight) {
            renderer.reset();
            light=frame.selectedLight;
            renderer=std::make_unique<Renderer>(device.get(),track,assets,0,4,light);
        }
        frame.width=width;
        frame.height=height;
        renderer->draw(frame);
        pixels.resize(4*width*height);
        renderer->copyFrame(pixels,4*width);
    }
};
} // namespace spot
