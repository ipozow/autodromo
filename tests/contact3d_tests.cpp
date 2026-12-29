#include "Check.hpp"
#include "sim/ContactDynamics.hpp"
#include <random>
#include <cstdio>

using namespace autodromo;
using namespace autodromo::collision;
namespace {
struct Supported {
    Pose p{};
    Suspension s{};
    float mass() const {return spec(s.model).mass+s.payload;}
    float yaw() const {return spec(s.model).yawInertia+.105f*s.payload;}
    double energy() const {
        const auto m=s.inertia();
        return .5*(mass()*(square(p.speed)+square(p.lateral))+yaw()*square(p.yawRate)
                  +m.body*square(s.heaveRate)+m.pitch*square(s.pitchRate)+m.roll*square(s.rollRate));
    }
    ContactBody contact(const Hull& hull,V3 point) const {return {hull,point,p,s,mass(),yaw()};}
};
void randomImpacts() {
    std::mt19937 rng(824297);
    auto pick=[&](float lo,float hi){return std::uniform_real_distribution<float>(lo,hi)(rng);};
    unsigned cases=0,rolls=0,pitches=0,lifts=0;
    double error=0;
    for(unsigned i=0;i<50000;++i) {
        Supported a,b;
        const float grade=pick(-.234f,.234f),bank=pick(-.14f,.14f);
        b.p.position={pick(-2.4f,2.4f),-pick(3.2f,4.61f)};
        b.p.height=b.p.position.x*std::tan(bank)-b.p.position.y*std::tan(grade);
        for(auto v:{&a,&b}) {
            v->s.model=Car(rng()%4);
            v->s.payload=pick(-31,0);
            v->s.rollRate=pick(-.31f,.31f);
            v->s.pitchRate=pick(-.26f,.26f);
            v->s.heaveRate=pick(-.48f,.48f);
            v->p.yawRate=pick(-1.3f,1.3f);
            v->p.heading=pick(-.38f,.38f);
            v->p.lateral=pick(-10,10);
            v->p.roadPitch=grade+pick(-.036f,.036f);
            v->p.roadRoll=bank+pick(-.03f,.03f);
            v->p.pitch=pick(-.095f,.095f);
            v->p.roll=pick(-.132f,.132f);
            v->p.heave=pick(-.097f,.184f);
        }
        a.p.speed=pick(8,84);
        b.p.speed=pick(-22,53);
        auto before=a.energy()+b.energy();
        Hull first(a.p),second(b.p);
        auto hit=test(first,second,true);
        if(!hit.hit) continue;
        auto position=point(first,second,hit,true);
        auto x=a.contact(first,position),y=b.contact(second,position);
        auto strike=solve(x,y,hit.normal);
        CHECK(std::isfinite(strike.closing) && std::isfinite(strike.normal));
        if(!strike.closing) continue;
        auto reverse=solve(y,x,-hit.normal);
        CHECK(simd_length(reverse.impulse+strike.impulse)<.001f);
        CHECK(simd_length(strike.impulse-strike.normal*hit.normal)<.281f*strike.normal+.0001f);
        auto after=x.atPoint()-y.atPoint()-x.response(strike.impulse)-y.response(strike.impulse);
        CHECK(simd_dot(after,hit.normal)<.0003f);
        auto original=a.s;
        x.apply(-strike.impulse,a.p,a.s);
        y.apply(strike.impulse,b.p,b.s);
        double ratio=(a.energy()+b.energy())/before;
        CHECK(ratio<=1.00001);
        error=std::max(error,ratio-1.);
        ++cases;
        rolls+=std::abs(a.s.rollRate-original.rollRate)>.15f;
        pitches+=std::abs(a.s.pitchRate-original.pitchRate)>.15f;
        lifts+=std::abs(a.s.heaveRate-original.heaveRate)>.15f;
    }
    std::printf("Contact pairs %u | pitch %u | roll %u | heave %u | energy gain %.6f%%\n",
                cases,pitches,rolls,lifts,error*100.);
    CHECK(cases>18000 && rolls>5000 && pitches>5000 && lifts>5000);
}

void bumpers() {
    Supported a,b;
    a.p.speed=15;
    b.p.position={0,-4.4f};
    auto testPair=[&](float height) {
        b.p.heave=height;
        Hull aa(a.p),bb(b.p);
        auto hit=test(aa,bb,true);
        CHECK(hit.hit);
        auto joint=point(aa,bb,hit,true);
        auto x=a.contact(aa,joint),y=b.contact(bb,joint);
        auto r=solve(x,y,hit.normal);
        auto after=a,other=b;
        x.apply(-r.impulse,after.p,after.s);
        y.apply(r.impulse,other.p,other.s);
        CHECK(std::abs(a.p.speed-after.p.speed-other.p.speed)<.0001f);
        CHECK(std::abs(after.p.yawRate)<.0001f && std::abs(other.p.yawRate)<.0001f);
        return after.s.pitchRate;
    };
    float low=testPair(0),lifted=testPair(.37f),high=testPair(.90f);
    CHECK(low<lifted && lifted<high);
    std::printf("Nose angular velocity %.5f (beam) %.5f (high)\n",low,high);
    CHECK(low*high<0 && std::abs(high-low)>.45f);
    // A roof impact must push the supported vehicle into its springs,
    // returning the other car upward. The horizontal road speed is zero.
    a.p.speed=0;
    b.p.position={0,0};
    b.p.heave=1.31f;
    b.p.tumble={simd_quaternion(pi,V3{0,0,1}),{},-3,true,true};
    Hull aa(a.p),bb(b.p);
    auto hit=test(aa,bb);
    CHECK(hit.hit && hit.normal.y>.99f);
    auto joint=point(aa,bb,hit,false);
    auto x=a.contact(aa,joint),y=b.contact(bb,joint);
    auto impact=solve(x,y,hit.normal);
    x.apply(-impact.impulse,a.p,a.s);
    y.apply(impact.impulse,b.p,b.s);
    CHECK(a.s.heaveRate<-.4f && b.p.tumble.vertical>a.s.heaveRate);
    CHECK(std::abs(a.p.speed)+std::abs(b.p.speed)<.001f);
}
}

int main() {
    randomImpacts();
    bumpers();
}
