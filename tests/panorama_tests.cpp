#include "Check.hpp"
#include "sim/Vehicle.hpp"
#include <fstream>

using namespace autodromo;
namespace {
void survey(const Track& track) {
    CHECK(track.length()==6213.f && track.turns().size()==23 && track.mountain());
    CHECK(track.sectors()[0]==2414.f && track.sectors()[1]==3939.f);
    CHECK(simd_distance(track.at(-1).world(),track.at(6212).world())<.002f);
    for(float d:{0.f,131.f,6170.f,492.f,4100.f,5180.f}) {
        auto st=track.at(d);
        auto hit=track.project(st.at(st.width+2.52f));
        auto expected=d==492 || d==4100?Surface::grass:d==5180?Surface::gravel:Surface::runoff;
        CHECK(hit.surface==expected);
    }
    double length=0;
    auto last=track.stations().back().world();
    float bottom=1000,top=-1000,up=0,down=0,steep=0;
    int index=0;
    for(const auto& st:track.stations()) {
        auto p=st.world();
        length+=simd_distance(p,last);
        bottom=std::min(bottom,p.y);
        top=std::max(top,p.y);
        up+=std::max(0.f,p.y-last.y);
        down+=std::max(0.f,last.y-p.y);
        last=p;
        CHECK(st.leftWall>st.width+1 && st.rightWall>st.width+1);
        CHECK(std::abs(simd_length(st.normal())-1)<.0001f && st.normal().y>.97f);
        CHECK(std::abs(st.height-track.terrain(st.point))<5);
        steep=std::max(steep,std::abs(st.grade));
        for(float side:{-1.f,1.f}) {
            auto patch=track.project(st.at(side*(st.width-.04f)),index);
            CHECK(std::abs(patch.offset-side*(st.width-.04f))<.025f);
            CHECK(patch.surface==Surface::asphalt);
            auto edge=track.project(st.at(side*(st.width+.47f)),index);
            CHECK(edge.surface==Surface::kerb);
        }
        ++index;
    }
    std::printf("Mount Panorama %.3f m | min %.2f max %.2f rise %.2f down %.2f grade %.3f%%\n",
                length,bottom,top,up,down,100*steep);
    CHECK(std::abs(length-track.length())<.2 && std::abs(up-down)<.01f);
    CHECK(top-bottom>171 && top-bottom<176 && steep>.14f && steep<.166f);
    constexpr int sign[]={-1,1,-1,-1,1,1,-1,-1,-1,-1,1,-1,1,-1,1,-1,1,-1,-1,1,-1,1,-1};
    int i=0;
    for(const auto& t:track.turns()) {
        auto apex=track.at(t.apex);
        CHECK(apex.curvature*sign[i++]>.002f);
    }
}
void hills(const Track& track) {
    Vehicle climb(track),descent(track);
    climb.reset(1570.f);
    descent.reset(3858.f);
    for(int i=0;i<200;++i) {
        climb.step({1}); descent.step({1});
    }
    std::printf("Climb %.2f descent %.2f km/h\n",climb.state().kmh(),descent.state().kmh());
    CHECK(descent.state().speed>climb.state().speed+.95f);
    for(int i=0;i<480;++i) {climb.step({0,1});descent.step({0,1});}
    CHECK(climb.state().speed==0 && descent.state().speed==0);
}
void lap(const Track& track) {
    Vehicle car(track);
    double metres=0;
    float high=0,low=10000,offset=0,loc=0,speed=0,travel=0;
    bool crash=false;
    int ticks=0;
    while(ticks < 600*FixedClock::hz && metres<track.length()*2+43.f) {
        auto previous=car.contact().road.distance;
        car.step(car.benchmarkInput());
        auto& p=car.state();
        auto& c=car.contact();
        CHECK(std::isfinite(p.height) && std::isfinite(p.pitch) && std::isfinite(p.speed));
        CHECK(std::abs(p.height-c.height())<.005f);
        if(std::abs(c.offset)>offset) {offset=std::abs(c.offset);loc=c.road.distance;}
        speed=std::max(speed,p.kmh());
        if(p.impact>0) crash=true;
        for(const auto& wheel:p.wheels) {
            high=std::max(high,wheel.load);
            low=std::min(low,wheel.load);
            travel=std::max(travel,std::abs(wheel.compression));
        }
        metres+=std::remainder(c.road.distance-previous,track.length());
        ++ticks;
    }
    std::printf("Mount Panorama %.2f m in %.3f s | max offset %.2f at %.1f | %.2f km/h "
                "loads %.1f to %.1f N | travel %.1f mm | crash %d\n",metres,ticks*FixedClock::period,offset,loc,
                speed,low,high,travel*1000,crash);
    CHECK(metres>=2*track.length() && !crash && offset<3.25f);
    CHECK(speed>230 && travel<.12f && high<12500.f && low>=0);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    Track track(Circuit::panorama,argv[1]);
    survey(track);
    hills(track);
    lap(track);
    bool missing=false;
    try { Track invalid(Circuit::panorama,"unknown-directory"); }
    catch(const std::runtime_error&) {missing=true;}
    CHECK(missing);
}
