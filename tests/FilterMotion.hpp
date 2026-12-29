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
// Freeze the chassis to isolate the exposure of just one wheel. Compare
// forward and reverse rotations, then a stationary, locked tyre.
inline void spin(Renderer& renderer,const Track& track) {
    Vehicle car(track,Car::filo);
    car.reset(70);
    Request r;
    r.hud=r.hints=r.performance=r.bloom=r.contacts=false;
    r.car=Car::filo;
    r.selected=track.id();
    r.pose=car.state();
    r.camera=Camera::quarter;
    auto still=capture(renderer,r,1);
    r.pose.wheels[3].speed=171.f;
    auto moving=capture(renderer,r,1);
    r.pose.wheels[3].speed=-171.f;
    auto reverse=capture(renderer,r,1);
    r.pose.wheels[3].speed=0;
    auto locked=capture(renderer,r,1);
    unsigned changed=0,leaks=0,asymmetric=0,residual=0;
    unsigned x1=0,y1=0,x0=width,y0=height;
    for(unsigned i=0;i<still.size();++i) {
        unsigned x=i%width,y=i/width;
        if(std::abs(still[i]-moving[i])>=3) {
            ++changed;
            x0=std::min(x0,x); x1=std::max(x1,x);
            y0=std::min(y0,y); y1=std::max(y1,y);
            leaks+=x<width*.40 || x>width*.60 || y<height*.45 || y>height*.86;
        }
        asymmetric+=std::abs(reverse[i]-moving[i])>=2;
        residual+=std::abs(locked[i]-still[i])>=2;
    }
    std::printf("Wheel | %u changed (%u..%u %u..%u), %u outside, %u asymmetric, %u locked\n",
                changed,x0,x1,y0,y1,leaks,asymmetric,residual);
    CHECK(changed>180 && changed<7500 && leaks<8 && asymmetric<8 && residual<8);
}
// Capture the same camera with and without contact shadows. Measure the
// effect on moving silhouettes independently of changes in the source image.
inline void contacts(MTL::Device* gpu,const std::filesystem::path& assets) {
    Track track(Circuit::bahia,assets);
    for(unsigned samples:{1u,2u,4u}) {
        Renderer renderer(gpu,track,assets,0,samples);
        spin(renderer,track);
        Request r;
        r.hud=r.hints=r.performance=false;
        r.session.mode=Discipline::race;
        r.session.mixed=true;
        r.selected=track.id();
        r.car=Car::filo;
        r.camera=Camera::quarter;
        LapRun run(track,-43,false,{},r.car,0,r.session);
        run.seek(0,7.3);
        Difference difference;
        Image previous(width*height);
        unsigned highlights=0,brightened=0,creases=0;
        for(unsigned n=0;n<12;++n) {
            r.race=run.field();
            r.pose=run.car.state();
            r.trial=run.trial.read();
            r.time=float(run.ticks*FixedClock::period);
            r.contacts=false;
            auto source=capture(renderer,r,1);
            r.contacts=true;
            auto shaded=capture(renderer,r,1);
            for(unsigned i=0;i<source.size();++i) {
                float d=source[i]-shaded[i];
                difference.add(d,previous[i],n>0);
                previous[i]=d;
                brightened+=d<-1;
                creases+=d>=4;
                highlights+=d>=38;
            }
            for(unsigned j=0;j<4;++j) run.step();
        }
        std::printf("Depth %ux | %u concavities, %u brightened, %u deep creases\n",
                    samples,creases,brightened,highlights);
        difference.print("Contact");
        CHECK(creases>difference.pixels/1000);
        CHECK(brightened<difference.pixels/10000);
        CHECK(highlights<difference.pixels/1000);
        CHECK(difference.jumps<difference.pairs/80);
        CHECK(std::sqrt(difference.temporal/difference.pairs)<2.5);
    }
}
inline void steering(MTL::Device* gpu,const std::filesystem::path& assets) {
    Track track(Circuit::spa,assets);
    Renderer renderer(gpu,track,assets,0,4,Light::afternoon);
    sequence(renderer,track,View::wetWheel,10.);
    for(double at:{55.,64.,109.}) sequence(renderer,track,View::wheel,at);
}
}
