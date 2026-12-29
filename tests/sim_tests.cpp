#include "Check.hpp"
#include "sim/Vehicle.hpp"
#include <random>
using namespace autodromo;

Pose replay(const Track& track, int fps) {
    Vehicle car(track);
    FixedClock clock;
    for(int frame=0;frame<fps*10;++frame) {
        clock.advance(1./fps,[&]{ car.step(car.benchmarkInput()); });
        auto interpolated = car.sample(clock.blend());
        CHECK(std::isfinite(interpolated.heading));
    }
    CHECK(clock.ticks()==2400);
    return car.state();
}
int main() {
    Track track;
    std::printf("Circuit %.2f m, %zu stations\n",track.length(),track.stations().size());
    CHECK(track.length()>1500 && track.length()<2400);
    CHECK(simd_distance(track.at(-10).point,track.at(track.length()-10).point)<.001f);
    for(auto& st:track.stations()) {
        CHECK(std::abs(simd_length(st.forward)-1)<1e-5);
        for(float x:{-10.f,0.f,6.6f,10.f}) {
            auto hit = track.project(st.at(x));
            CHECK(std::abs(hit.offset-x)<.02f);
        }
    }
    CHECK(Track::grip(Surface::asphalt)>Track::grip(Surface::gravel));
    CHECK(Track::surfaceAt(-6.8f)==Surface::kerb);
    CHECK(Track::surfaceAt(8.f)==Surface::runoff);
    FixedClock debt;
    CHECK(debt.advance(2,[]{})==30);
    CHECK(debt.discarded()==1.875);
    CHECK(debt.advance(-1,[]{})==0);
    Pose baseline = replay(track,30);
    for(int fps:{59,60,90,120,144,165}) {
        auto test = replay(track,fps);
        CHECK(simd_distance(test.position,baseline.position)==0 && test.rpm==baseline.rpm);
    }
    Vehicle car(track);
    for(int i=0;i<480;++i) car.step({});
    CHECK(car.state().speed==0);
    for(int i=0;i<960;++i) car.step({1,0,0});
    std::printf("4s %.2f km/h, gear %d\n",car.state().kmh(),car.state().gear);
    CHECK(car.state().kmh()>65 && car.state().kmh()<130);
    CHECK(car.state().wheels[0].load < car.state().wheels[2].load);
    float brakingStart=car.state().position.y;
    for(int i=0;i<950;++i) car.step({0,1,0});
    CHECK(std::abs(car.state().speed)<.01f);
    CHECK(brakingStart-car.state().position.y > 10 && brakingStart-car.state().position.y < 55);
    for(int i=0;i<280;++i) car.step({0,0,0,true});
    CHECK(car.state().speed < -3 && car.state().gear==-1);
    car.reset();
    for (int i=0;i<420;++i) car.step({1,0,.6f});
    CHECK(car.state().heading>.1f && car.state().position.x > 0);
    car.reset();
    float total = 0, peak = 0, high = 0;
    for(int i=0;i<240*210 && total<track.length()*2; ++i) {
        float s=car.contact().road.distance;
        car.step(car.benchmarkInput());
        total += std::remainder(car.contact().road.distance-s,track.length());
        peak = std::max(peak,std::abs(car.contact().offset));
        high = std::max(high,car.state().kmh());
    }
    std::printf("Drive %.1f m | peak offset %.2f m | max %.1f km/h\n",total,peak,high);
    CHECK(total>=track.length()*2 && peak<Track::halfWidth-1);
    for(float side:{-1.f,1.f}) for(float amount:{1.f,.35f}) {
        // Begin the full-lock run close enough to meet the wall
        // head-on on both the paved pit side and the gravel side.
        car.reset(-43,amount==1?1.5f*side:0);
        for(int i=0;i<1000 && car.state().impact==0;++i) car.step({1,0,side*amount});
        CHECK(car.state().impact>0 && car.state().impact<=1 && car.contact().offset*side>0);
        if(amount==1) {
            CHECK(std::abs(simd_dot(direction(car.state().heading),car.contact().road.forward))<.10f);
            CHECK(std::abs(car.state().impactPan)<.10f);
        }
        else CHECK(car.state().impactPan*side>.55f);
        for(int i=0;i<780;++i) car.step({0,1});
        CHECK(std::abs(car.state().impact)<.001f);
    }
    car.reset();
    std::mt19937 random(117);
    Controls inputs;
    for(int i=0;i<48000;++i) {
        if(i%130==0) inputs={float(random()%2),float(random()%4==0),float(int(random()%3)-1),random()%12==0,random()%9==0};
        car.step(inputs);
        CHECK(std::isfinite(car.state().speed) && std::isfinite(car.state().yawRate));
        CHECK(std::abs(car.contact().offset)<Track::wall);
        CHECK(std::abs(car.state().speed)<100 && std::abs(car.state().lateral)<100);
    }
}
