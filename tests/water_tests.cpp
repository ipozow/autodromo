#include "Check.hpp"
#include "sim/LapRun.hpp"
using namespace autodromo;

namespace {
void distribution() {
    constexpr float length=7004;
    WaterLine line(length);
    CHECK(!line && line.at(3,4)==0);
    auto pass=[&] {line.sweep({length-2.7f,-.8f,.32f},{2.7f,-.8f,.32f});};
    pass();
    auto before=line;
    float single=line.at(0,-.8f);
    CHECK(single>.28f && single<=.323f && line.at(0,.8f)==0);
    CHECK(line.at(0,-.8f)==line.at(length,-.8f) && line.at(length-1,-.8f)>.28f);
    pass();
    auto pair=line.at(0,-.8f);
    CHECK(pair>single && pair<2*single && before.at(0,-.8f)==single);
    // Reversing over the same row also clears it. A reset, an airborne
    // patch or a jump sideways cannot join two unrelated tracks.
    line.sweep({2.7f,-.8f,.32f},{length-2.7f,-.8f,.32f});
    float triple=line.at(0,-.8f);
    CHECK(triple>pair);
    line.sweep({1,1,.5f},{70,1,.5f});
    line.sweep({61,1,0},{65,1,.5f});
    line.sweep({61,-1,.5f},{66,4,.5f});
    CHECK(line.at(63,1)==0);
    line.refill(1,3);
    float residual=line.at(0,-.8f);
    CHECK(std::abs((triple-residual)-.132f)<.004f && before.at(0,-.8f)==single);
    // Slot texture sampling uses exactly the same two rows and columns.
    WaterLine::Window window;
    int centre=line.extract(length-5,window);
    float largest=0;
    for(float s=length-4.f;s<length+4;s+=.13f) for(float x=-1.6f;x<.5f;x+=.017f) {
        float y=s*line.density()-centre+WaterLine::depth*.5f;
        float u=x*WaterLine::perMetre+WaterLine::width*.5f;
        auto row=[&](int j){return std::lerp(float(window[j][int(u)]),float(window[j][int(u)+1]),u-int(u));};
        auto gpu=std::lerp(row(int(y)),row(int(y)+1),y-int(y))/255.f;
        largest=std::max(largest,std::abs(gpu-line.at(s,x)));
    }
    std::printf("Bilinear sample error %.7f\n",largest);
    CHECK(largest<.0005f); // Allow a fused multiply-add at the 4096th row.
    auto drying=line;
    line.refill(1,16);
    drying.refill(0,16);
    CHECK(line.at(0,-.8f)==0 && drying.at(0,-.8f)>residual-.06f);
    line.reset();
    CHECK(!line && before.at(0,-.8f)==single);
}

void handling() {
    Track track(Track::TestCourse::dragStrip);
    Vehicle untouched(track);
    untouched.setWeather(Weather::storm);
    untouched.reset(100);
    for(unsigned tick=0;tick<5*FixedClock::hz;++tick) untouched.step({.throttle=.8f});
    CHECK(untouched.state().speed>12);
    auto following=untouched;
    WaterLine film(track.length());
    float station=untouched.contact().road.distance;
    float left=untouched.contact().offset-Vehicle::halfAxle;
    for(int i=-4;i<=4;++i) {
        float p=station+float(i);
        film.sweep({p,left,.6f},{p+1,left,.6f});
    }
    following.step({}, {}, &film);
    untouched.step({});
    auto spray=[&](const Vehicle& car) {
        TireTrail trail;
        trail.push(car.state(),track,car.contact().segment,car.film());
        return trail.latest().contact;
    };
    auto original=spray(untouched),reduced=spray(following);
    CHECK(reduced[2].w>0 && reduced[2].w<original[2].w*.85f);
    CHECK(std::abs(reduced[3].w-original[3].w)<.001f);
    for(int k=0;k<4;++k) {
        auto& a=untouched.state().wheels[k];
        auto& b=following.state().wheels[k];
        CHECK(!a.swept);
        if(k%2==0) CHECK(b.swept>.50f && b.friction>a.friction);
        else CHECK(!b.swept && b.friction==a.friction);
    }
}

void history(const Track& track) {
    SessionConfig config{Discipline::race,1,1,true,Weather::storm};
    LapRun run(track,-43,false,{},Car::arco,0,config);
    run.seek(0,12.6);
    auto frozen=run.field();
    CHECK(frozen.waterLine);
    auto station=run.car.contact().road.distance;
    WaterLine::Window expected,actual;
    frozen.waterLine.extract(station,expected);
    unsigned damp=0;
    for(auto& row:expected) for(auto value:row) damp+=value>4;
    CHECK(damp>250);
    for(int i=0;i<50*FixedClock::hz;++i) run.step();
    // The original sample is now in the lower frequency replay archive.
    // Seek forward, backward, switch cars and revisit the same wet lap.
    VideoFrame video;
    Playback replay{.active=true,.cursor=12.6,.duration=run.tape.duration()};
    CHECK(run.tape.read(track,replay,video));
    video.field.waterLine.extract(station,actual);
    CHECK(actual==expected);
    replay.cursor=1.6;
    CHECK(run.tape.read(track,replay,video) && !video.field.waterLine);
    replay.subject=3;
    replay.cursor=12.6;
    CHECK(run.tape.read(track,replay,video));
    video.field.waterLine.extract(station,actual);
    CHECK(actual==expected);
    run.field().waterLine.extract(station,actual);
    CHECK(actual!=expected);
    std::printf("Wet race | %u swept samples | archived field unchanged\n",damp);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    distribution();
    handling();
    history(Track(Circuit::spa,argv[1]));
}
