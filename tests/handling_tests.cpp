#include "Check.hpp"
#include "sim/ProvingGround.hpp"
using namespace autodromo;
int main() {
    using Rig=ProvingGround;
    Track strip(Track::TestCourse::dragStrip);
    CHECK(strip.length()>2*Track::stripLength);
    for(int n=30;n<6000;n+=31) {
        auto contact=strip.project({-Track::skidRadius,-float(n)});
        CHECK(std::abs(contact.offset)<.0005f && contact.surface==Surface::asphalt);
        CHECK(std::abs(contact.road.distance-n)<.002f && !contact.road.curvature);
    }
    for(auto model:cars) {
        Rig rig(model);
        auto run=rig.sprint();
        CHECK(run.rollout>.25 && run.rollout<.6);
        CHECK(run.to60>3 && run.to60<7 && run.quarter>run.to60 && run.to100>run.to100kmh);
        CHECK(run.trap>39 && run.trap<66);
        CHECK(!run.kmh.front() && run.kmh.back()>130);
        auto left=rig.corner(false),right=rig.corner(true);
        CHECK(left.g>.9 && right.g<1.32 && std::abs(left.g-right.g)<.001);
        CHECK(left.error<.82 && right.error<.82 && left.seconds>10 && left.seconds<15);
        auto stops=rig.stops(70*Rig::mph);
        for(auto result:stops) {
            CHECK(result.metres>35 && result.metres<53);
            CHECK(result.initial>=70*Rig::mph && result.initial<70.5*Rig::mph);
        }
        CHECK(stops[4].temperature>stops[0].temperature && stops[5].temperature<stops[4].temperature);
        CHECK(stops[0].metres==rig.stop(70*Rig::mph).metres);
        auto dry=rig.stop(100/3.6);
        CHECK(dry.metres>30 && dry.metres<42);
        CHECK(Rig(model,{},Weather::storm).stop(100/3.6).metres>dry.metres);
        auto ventilated=rig;
        ventilated.setup.upgrades=brakeKit;
        auto kit=ventilated.stops(70*Rig::mph);
        CHECK(kit[4].temperature<stops[4].temperature*.91f);
        CHECK(Rig(model,{.upgrades=powerKit}).sprint().to100<run.to100);
        CHECK(Rig(model,{.compound=Compound::soft}).stop(100/3.6).metres<dry.metres);
    }
}
