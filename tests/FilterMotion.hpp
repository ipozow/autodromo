#pragma once
#include "render/Renderer.hpp"
#include "sim/LapRun.hpp"

namespace autodromo::filtertest {
// Optional comparison. Hold the frame dimensions constant within each
// sequence so each slot only resizes at the change to 4K.
using Image=std::vector<float>;
constexpr unsigned width=960,height=540;
struct Difference {
    double total{},square{},temporal{};
    unsigned jumps{},pixels{},pairs{};
    void add(float error,float prior,bool adjacent) {
        total+=std::abs(error);
        square+=error*error;
        ++pixels;
        if(!adjacent) return;
        float change=error-prior;
        temporal+=change*change;
        jumps+=std::abs(change)>16;
        ++pairs;
    }
    void print(const char* name) const {
        std::printf("  %-8s | MAE %.3f | RMSE %.3f | temporal RMS %.3f | above 16 %.3f%%\n",
                    name,total/pixels,std::sqrt(square/pixels),std::sqrt(temporal/pairs),100.*jumps/pairs);
    }
};

inline Image capture(Renderer& renderer,Request r,unsigned factor) {
    r.width=width*factor;
    r.height=height*factor;
    renderer.draw(r);
    std::vector<std::byte> data(r.width*r.height*4);
    renderer.copyFrame(data,r.width*4);
    Image luma(width*height);
    // Compare displayed luma codes after tone mapping. Do not interpret
    // these as a measurement of radiometric energy.
    for(unsigned y=0;y<height;++y) for(unsigned x=0;x<width;++x) {
        float value=0;
        for(unsigned v=0;v<factor;++v) for(unsigned u=0;u<factor;++u) {
            auto k=((y*factor+v)*r.width+x*factor+u)*4;
            value+=.0722f*int(data[k])+.7152f*int(data[k+1])+.2126f*int(data[k+2]);
        }
        luma[x+y*width]=value/(factor*factor);
    }
    return luma;
}
enum class View {solo,field,storm,wheel,wetWheel};
inline void sequence(Renderer& renderer,const Track& track,View view,double at) {
    const bool wheel=view==View::wheel || view==View::wetWheel;
    const bool wet=view==View::storm || view==View::wetWheel;
    const bool grid=wet || view==View::field,cabin=view!=View::field;
    unsigned frames=wheel?24:16;
    Request r;
    r.hud=r.hints=r.performance=r.bloom=r.motion=false;
    r.session.mode=grid?Discipline::race:Discipline::timeTrial;
    r.session.weather=wet?Weather::storm:Weather::dry;
    r.session.mixed=grid;
    r.selected=track.id();
    r.camera=cabin?Camera::cabin:Camera::chase;
    r.car=view==View::storm?Car::arco:Car::filo;
    LapRun run(track,-43,!grid && !wheel,{},r.car,0,r.session);
    run.seek(0,at);
    std::vector<Request> shots;
    std::vector<Image> native;
    for(unsigned i=0;i<frames;++i) {
        r.race=run.field();
        r.pose=run.car.state();
        r.trial=run.trial.read();
        r.time=float(run.ticks*FixedClock::period);
        shots.push_back(r);
        native.push_back(capture(renderer,r,1));
        for(unsigned k=0;k<4;++k) run.step();
    }
    Difference all,lower,upper;
    Image last(width*height);
    for(unsigned i=0;i<frames;++i) {
        auto reference=capture(renderer,shots[i],4);
        for(unsigned y=0;y<height;++y) for(unsigned x=0;x<width;++x) {
            unsigned k=y*width+x;
            float d=native[i][k]-reference[k];
            // Fixed crops. They can contain a passing rival or a bridge.
            if(wheel) {
                if(y>=268 && x>243 && x<692) all.add(d,last[k],i>0);
                if(y>=362 && y<516 && ((x>=252 && x<=370) || (x>=561 && x<=685)))
                    lower.add(d,last[k],i>0);
                if(y>=276 && y<=343 && x>=352 && x<=596) upper.add(d,last[k],i>0);
            } else {
                all.add(d,last[k],i>0);
                if(cabin?(y>height*.37 && y<height*.47 && x>width*.27 && x<width*.68):
                         (y>height*.73 && x>width*.17 && x<width*.83)) lower.add(d,last[k],i>0);
                if(y>height*.20 && y<height*.32 && x>width*.20 && x<width*.59) upper.add(d,last[k],i>0);
            }
            last[k]=d;
        }
    }
    std::printf("%s | %s | %s | %s | %.1f s\n",track.name(),spec(r.car).id,
                cabin?"cabin":"chase",wet?"storm":"dry",at);
    all.print(wheel?"Wheel":"Frame");
    lower.print(wheel?"Hands":"Lower");
    upper.print(wheel?"Rim":"Upper");
}
inline void motion(MTL::Device* gpu,const std::filesystem::path& assets) {
    for(auto id:circuits) {
        Track track(id,assets);
        Renderer renderer(gpu,track,assets,0,4,Light::day);
        sequence(renderer,track,View::solo,track.spa()?55:track.mountain()?56:26);
        sequence(renderer,track,View::field,7.2);
        sequence(renderer,track,View::storm,7.5);
    }
}
inline void steering(MTL::Device* gpu,const std::filesystem::path& assets) {
    Track track(Circuit::spa,assets);
    Renderer renderer(gpu,track,assets,0,4,Light::afternoon);
    sequence(renderer,track,View::wetWheel,10.);
    for(double at:{55.,64.,109.}) sequence(renderer,track,View::wheel,at);
}
}
