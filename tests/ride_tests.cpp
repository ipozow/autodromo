#include "Check.hpp"
#include "sim/Vehicle.hpp"

using namespace autodromo;
namespace {
using Corners=std::array<float,4>;
constexpr float weight=Vehicle::weight;
constexpr float wheelbase=Vehicle::front+Vehicle::rear;
Corners loads(const Suspension& s,Corners road={}) {
    Corners f;
    for(int i=0;i<4;++i) f[i]=s.load(i,road[i]);
    return f;
}

void equilibrium(float fx,float fy,float aero) {
    Suspension s;
    for(int i=0;i<1200;++i) s.step(loads(s),fx,fy,aero);
    auto [fl,fr,rl,rr]=loads(s);
    // At equilibrium the sum of contact forces must balance gravity and
    // downforce, even though no front/rear weight transfer was prescribed.
    float expectedFront=weight*Vehicle::rear/wheelbase+.42f*aero-fx*Suspension::cgHeight/wheelbase;
    float expectedLeft=.5f*(weight+aero+fy*Suspension::cgHeight/Vehicle::halfAxle);
    CHECK(std::abs((fl+fr+rl+rr)-(weight+aero))<.1f);
    CHECK(std::abs(fl+fr-expectedFront)<.1f);
    CHECK(std::abs(fl+rl-expectedLeft)<.1f);
    CHECK(std::abs(s.heaveRate)+std::abs(s.pitchRate)+std::abs(s.rollRate)<.0001f);
    if(fx>0) CHECK(s.pitch>0 && s.travel(2)>s.travel(0));
    if(fx<0) CHECK(s.pitch<0);
    if(fy>0) CHECK(s.roll>0 && fl>fr && rl>rr);
    if(aero>0) CHECK(s.heave<0);
    std::printf("Fx %.0f Fy %.0f down %.0f N | Fz %.1f %.1f %.1f %.1f N | pitch %.3f roll %.3f deg\n",
                fx,fy,aero,fl,fr,rl,rr,s.pitch*180/pi,s.roll*180/pi);
}

void damagedBodywork() {
    for(auto car:cars) {
        const float load=.5f*1.225f*spec(car).downArea*square(55.f);
        auto measure=[&](Damage damage) {
            float front=damage.frontDownforceFactor(),rear=damage.rearDownforceFactor();
            Suspension ride;
            ride.model=car;
            for(int i=0;i<1200;++i) ride.step(loads(ride),0,0,load*(front+rear),0,front/(front+rear));
            auto [fl,fr,rl,rr]=loads(ride);
            CHECK(std::abs(fl+fr+rl+rr-spec(car).weight()-load*(front+rear))<.15f);
            return V2{fl+fr,rl+rr};
        };
        Damage splitter{.front=.75f},wing{.rear=.75f};
        CHECK(splitter.extraDragArea()>0 && wing.extraDragArea()>0);
        auto base=measure({}),nose=measure(splitter),tail=measure(wing);
        CHECK(nose.x<base.x && std::abs(nose.y-base.y)<.15f);
        CHECK(tail.y<base.y && std::abs(tail.x-base.x)<.15f);
    }
}

void singleWheel() {
    CHECK(Track::elevation(Track::halfWidth)==0);
    CHECK(Track::elevation(Track::kerbPeak)==Track::kerbHeight);
    CHECK(Track::elevation(-Track::kerbPeak)==Track::kerbHeight);
    CHECK(Track::elevation(Track::shoulder)==0);
    CHECK(Track::elevation(Track::gravelEnd)==-Track::gravelFall);
    Suspension l,r;
    float maxLift=0,peak=0;
    for(int i=0;i<840;++i) {
        float bump=Track::elevation(Track::halfWidth+std::min(1.f,i/56.f));
        auto a=loads(l,{bump,0,0,0});
        auto b=loads(r,{0,bump,0,0});
        CHECK(a[0]>=0 && std::abs(a[0]-b[1])<.04f);
        peak=std::max(peak,a[0]);
        l.step(a,0,0,0);
        r.step(b,0,0,0);
        CHECK(std::abs(l.roll+r.roll)<.00001f);
        CHECK(std::abs(l.heave-r.heave)<.00001f);
        maxLift=std::max(maxLift,l.hubs[0].height);
        if(i==26) {
            CHECK(l.roll<0 && l.pitch>0);
            CHECK(l.hubs[0].height>l.hubs[1].height+.021f);
        }
    }
    CHECK(maxLift>.031f && maxLift<.066f && peak>4000);
    CHECK(std::abs(l.roll)+std::abs(l.pitch)+std::abs(l.heave)<.0001f);
    for(int i=0;i<4;++i) CHECK(std::abs(l.hubs[i].height)<.0001f);
    l.hubs[2].height=.06f;
    CHECK(l.load(2,0)==0);
    for(int i=0;i<480;++i) l.step(loads(l),0,0,0);
    CHECK(std::abs(l.load(2,0)-Suspension::staticLoad(2))<.5f);
    std::printf("45 mm kerb in 233 ms | peak hub rise %.2f mm | peak contact %.1f N\n",maxLift*1000,peak);
}
}
int main() {
    equilibrium(0,0,0);
    equilibrium(.65f*weight,0,0);
    equilibrium(-weight,0,0);
    equilibrium(0,weight,0);
    equilibrium(-.4f*weight,.7f*weight,1320);
    damagedBodywork();
    singleWheel();
}
