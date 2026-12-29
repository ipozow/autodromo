#include "Check.hpp"
#include "sim/Collision.hpp"
#include "sim/Coach.hpp"
#include "sim/LapRun.hpp"
#include "app/WheelFeedback.hpp"

using namespace autodromo;
namespace {
constexpr unsigned hz=FixedClock::hz;
void deposits(const Track& track) {
    RubberHistory rubber;
    Vehicle car(track);
    car.reset(75);
    auto p=car.state();
    p.speed=28;
    for(auto& w:p.wheels) {w.surface=Surface::asphalt;w.slip=.94f;w.load=3600;}
    auto step=[&](float t,float water) {
        p.position+=direction(p.heading)*.36f;
        rubber.trace(0,track,car.contact().segment,p,water,t);
    };
    step(0,1);step(.025f,1);
    CHECK(!rubber.snapshot());
    step(.05f,0);step(.075f,0);
    auto first=rubber.snapshot();
    std::array<TireTrail::Segment,32> strips{};
    CHECK(first && first->encode(strips,p.position,.95f)==0);
    CHECK(first->encode(strips,p.position,8)==4);
    CHECK(first->encode(strips,p.position+V2{400,400},8)==0);
    step(.1f,0);
    auto second=rubber.snapshot();
    CHECK(first->encode(strips,p.position,1000)==4 && second->encode(strips,p.position,1000)==8);
    CHECK(second->encode(std::span(strips).first(2),p.position,25)==2);
    rubber.interrupt(0);
    step(.125f,0);
    CHECK(rubber.snapshot()==second);
    p.position+=V2{20,20};
    step(.15f,0);
    CHECK(rubber.snapshot()==second);
}
void coaching() {
    TurnSample ref{74,118,142,3,21,3.5,6.1};
    CHECK(Advice::compare(ref).cue==Cue::observe);
    CHECK(Advice::compare(ref,ref).cue==Cue::repeat);
    auto lap=ref;
    lap.duration+=.24;lap.toApex+=.18;
    lap.brakeBefore+=5;
    auto tip=Advice::compare(lap,ref);
    CHECK(tip.cue==Cue::brakeLater && tip.adjustment==5);
    CHECK(std::abs(tip.delta-.24)<1e-6 && std::abs(tip.exitDelta-.06)<1e-6);
    lap.brakeBefore-=11;
    CHECK(Advice::compare(lap,ref).cue==Cue::brakeEarlier);
    lap.brakeBefore=-1;lap.offset+=1;
    CHECK(Advice::compare(lap,ref).cue==Cue::adjustLine && Advice::compare(lap,ref).adjustment==-1);
    lap.offset-=1;lap.apexKmh-=8;
    CHECK(Advice::compare(lap,ref).cue==Cue::release);
    lap.exitKmh-=12;lap.throttleAfter+=8;
    CHECK(Advice::compare(lap,ref).cue==Cue::accelerate);
}
void transmission(const Track& track) {
    Vehicle car(track);
    car.setSetup({.transmission=Transmission::clutch});
    car.reset();
    for(unsigned i=0;i<hz;++i) car.step({.throttle=1,.clutch=1});
    CHECK(car.state().groundSpeed()<.05f && car.state().rpm>5000);
    car.step({.shift=1});
    CHECK(car.state().gear==1);
    car.step({});
    for(unsigned i=0;i<hz;++i) car.step({.shift=1,.clutch=1});
    CHECK(car.state().gear==2);
    car.step({});
    car.step({.shift=-1,.clutch=.8f});
    CHECK(car.state().gear==1);
    for(unsigned i=0;i<hz;++i) car.step({1});
    CHECK(car.state().speed>3);
    car.reset();
    for(unsigned i=0;i<hz;++i) car.step({.throttle=1,.slot=0});
    CHECK(!car.state().gear && car.state().groundSpeed()<.05f && car.state().rpm>5000);
    car.step({.slot=3});
    CHECK(!car.state().gear);
    car.step({.clutch=1,.slot=3});
    CHECK(car.state().gear==3);
    for(unsigned i=0;i<hz;++i) car.step({.slot=0});
    car.step({.clutch=1,.slot=-1});
    CHECK(car.state().gear==-1);
    for(unsigned i=0;i<hz/2;++i) car.step({.slot=-1});
    CHECK(car.state().groundSpeed()<.05f);
    for(unsigned i=0;i<hz;++i) car.step({.throttle=.6f,.slot=-1});
    CHECK(car.state().speed<-1);
    car.step({.clutch=1,.slot=1});
    CHECK(!car.state().gear);
    car.reset();
    for(unsigned i=0;i<hz;++i) car.step({.throttle=1,.slot=1});
    CHECK(car.state().speed>3);
    car.step({.clutch=1,.slot=-1});
    CHECK(!car.state().gear);
    car.step({});
    CHECK(car.state().gear==1);
    car.setSetup({.transmission=Transmission::sequential});
    car.reset();
    car.step({.shift=1});
    CHECK(car.state().gear==2);
    Vehicle ev(track,Car::arco);
    ev.setSetup({.transmission=Transmission::clutch});
    ev.reset();
    ev.step({.shift=1,.clutch=1});
    CHECK(!ev.state().clutch && !ev.state().fuelL && ev.state().gear==1);
    bool rejected=false;
    try {car.setSetup({.pressure=10});} catch(const std::invalid_argument&) {rejected=true;}
    CHECK(rejected);
}
void tuning(const Track& track) {
    ChassisSettings standard{};
    for(auto field:ChassisSettings::controls()) {
        auto t=standard;
        t.*field=5;
        CHECK(!t.valid());
        t.*field=-5;
        CHECK(!t.valid());
    }
    Setup wrong{.pressure=235,.tune={.rearPressure=3}};
    CHECK(!wrong.valid());
    for(int i=-4;i<=4;++i) {
        Setup a{.tune={i,i,i,i,i,i,i,i}};
        CHECK(a.valid() && a.cold(0)==205 && a.cold(2)==205+5*i && a.stock()==Setup{});
        CHECK(std::abs(a.tune.brakeShare(true)+a.tune.brakeShare(false)-.5f)<1.e-6f);
        CHECK(a.lockRate(1)==1 && std::abs(a.lockRate(0)-(1+.14f*i))<1.e-6f);
        Damage damage;
        float shift=a.tune.aeroShift();
        CHECK(std::abs(damage.frontDownforceFactor(shift)+damage.rearDownforceFactor(shift)-1)<1.e-6f);
        damage.front=1;
        CHECK(damage.frontDownforceFactor(shift)<.08f && damage.rearDownforceFactor(shift)>.53f);
        for(auto model:cars) {
            Vehicle v(track,model);
            v.setSetup(a);
            v.reset();
            CHECK(v.state().wheels[0].kPa==205 && v.state().wheels[2].kPa==205+5*i);
            CHECK(v.service() && v.state().wheels[3].kPa==205+5*i);
            for(int j=0;j<3*int(hz);++j) v.step({.throttle=.55f,.steer=.03f});
            const auto& p=v.state();
            CHECK(p.speed>4 && std::abs(p.heave)<.08f && std::abs(p.roll)<.12f);
            if(model==Car::arco) {
                float rate=.5f*std::abs(p.wheels[2].speed+p.wheels[3].speed);
                CHECK(std::abs(p.rpm-rate*a.tune.finalDrive(spec(model))*60/tau)<.1f);
            }
        }
    }
    auto stop=[&](int shift) {
        Vehicle v(track,Car::filo);
        v.setSetup({.tune={.bias=shift}});
        v.reset();
        for(int i=0;i<2*int(hz);++i) v.step({.throttle=.8f});
        for(int i=0;i<50;++i) v.step({.brake=.25f});
        return v.state().brakes;
    };
    auto rear=stop(-4),front=stop(4);
    CHECK(front[0].frictionNm()>rear[0].frictionNm() && front[3].frictionNm()<rear[3].frictionNm());
    auto impulse=[](ChassisSettings c,float motion,float stroke=0) {
        Suspension sus;
        sus.configure(Setup{.tune=c});
        std::array<float,4> loads;
        for(unsigned i=0;i<4;++i) loads[i]=Suspension::staticLoad(i);
        sus.hubs[0]={stroke,motion};
        sus.step(loads,0,0,0);
        return sus;
    };
    auto bump=impulse({.bump=4},.26f),regular=impulse({},.26f);
    CHECK(bump.heaveRate>regular.heaveRate);
    CHECK(impulse({.rebound=4},-.26f).heaveRate<impulse({},-.26f).heaveRate);
    CHECK(impulse({.rebound=4},.26f).heaveRate==regular.heaveRate);
    CHECK(impulse({.bars=4},0,.02f).hubs[1].speed>impulse({.bars=-4},0,.02f).hubs[1].speed);
}
void fuelBalance(const Track& track) {
    for(auto model:cars) {
        Vehicle full(track,model),light(track,model);
        light.setSetup({.fuel=3});
        light.reset();
        bool ev=spec(model).electric();
        float removed=ev?0.f:.745f*45;
        CHECK(std::abs(full.runningMass()-light.runningMass()-removed)<.0002f);
        CHECK(full.runningMass()==spec(model).mass);
        CHECK(ev || light.yawInertia()<full.yawInertia());
        float start=light.state().heave;
        CHECK(ev || start>full.state().heave);
        auto balanced=[&] {
            float force=0;
            for(auto& w:light.state().wheels) force+=w.load;
            CHECK(std::abs(force-light.runningMass()*9.80665f)<.05f);
        };
        balanced();
        for(unsigned i=0;i<hz;++i) {light.step({});full.step({});}
        balanced();
        CHECK(std::abs(start-light.state().heave)<.00001f);
        for(unsigned i=0;i<3*hz;++i) {light.step({1});full.step({1});}
        if(ev) CHECK(full.state().speed==light.state().speed);
        else CHECK(light.state().speed>full.state().speed);
        float before=light.runningMass();
        light.recover(-43);
        CHECK(light.runningMass()==before);
        balanced();
        CHECK(light.service() && light.runningMass()==spec(model).mass);
        balanced();
        for(unsigned i=0;i<hz;++i) light.step({});
        CHECK(std::abs(light.state().heave)<.00001f);
    }
}
void endurance(const Track& track) {
    Vehicle car(track);
    car.setSetup({.pressure=186,.fuel=1});
    car.reset();
    CHECK(std::abs(car.state().wheels[0].kPa-186)<.001);
    CHECK(TireLife::pressure(205,75,0)>TireLife::pressure(205,22,0));
    CHECK(TireLife::pressure(205,75,1)==0);
    CHECK(TireLife::grip(1,215)<TireLife::grip(0,215));
    CHECK(TireLife::grip(0,165)<TireLife::grip(0,215));
    float fuel=1,wear=0;
    for(unsigned i=0;i<600*hz && fuel>0;++i) {
        car.step(car.benchmarkInput());
        auto& p=car.state();
        CHECK(p.fuelL<=fuel && p.fuelL>=0 && p.worstWear()>=wear && p.worstWear()<=1);
        if(i==hz) CHECK(!car.refuel() && !car.service());
        CHECK(!p.damage.wrecked());
        fuel=p.fuelL;
        wear=p.worstWear();
    }
    CHECK(!fuel && wear>.001f);
    car.step({1});
    CHECK(!car.state().rpm && car.state().torqueCut && !car.state().litresPerHour);
    float pressure=car.state().wheels[2].kPa;
    car.recover(-32);
    CHECK(car.state().wheels[2].kPa==pressure && car.state().worstWear()>=wear && !car.state().fuelL);
    CHECK(car.service() && car.state().fuelL==48 && !car.state().worstWear());
    CHECK(car.state().wheels[2].kPa==186);
    LapRun fixed(track,-43,true,{},Car::bruma,0,{.setup={.wing=2,.fuel=20,.upgrades=7,.tune={1,-1,4,4,-4,1,2,1}}});
    CHECK(fixed.car.setup()==Setup{});
    Vehicle upgraded(track);
    upgraded.setSetup({.springs=-2,.differential=-1,.wing=2,.upgrades=7});
    upgraded.reset();
    Vehicle stock(track);
    for(unsigned i=0;i<hz*3;++i) {upgraded.step({1});stock.step({1});}
    CHECK(upgraded.state().speed>stock.state().speed);
    CHECK(upgraded.state().pitch!=stock.state().pitch);
}
void impacts(const Track& spa) {
    Pose a,b;
    using namespace collision;
    b.heave=1.55f;
    CHECK(!test(Hull(a),Hull(b)).hit);
    b.heave=1.20f;
    auto top=test(Hull(a),Hull(b));
    CHECK(top.hit && top.normal.y>.99f && top.depth<.16f);
    b.heave=1.55f;
    b.roll=.62f;
    CHECK(test(Hull(a),Hull(b)).hit);
    LapRun crash(spa,-43,false,{},Car::filo);
    bool trip=false,roof=false;
    float h=0;
    for(unsigned i=0;i<hz*18 && !crash.retired();++i) {
        crash.step({1});
        const auto& p=crash.car.state();
        if(!p.tumble.active) continue;
        trip=true;
        h=std::max(h,p.heave);
        roof|=p.tumble.inverted;
        CHECK(std::isfinite(p.tumble.vertical) && std::abs(simd_length(p.tumble.orientation.vector)-1)<.001f);
        CHECK(p.damage.wrecked() && p.heave<5 && p.heave>-.3f);
    }
    const auto& p=crash.car.state();
    CHECK(trip && roof && h>.7f && crash.retired());
    CHECK(p.groundSpeed()<.5f && std::abs(p.tumble.vertical)<.5f);
    CHECK(!crash.car.service());
}
void compounds(const Track& track) {
    CHECK(Tread::recommend(.03f,.1f,1400)==Compound::soft);
    CHECK(Tread::recommend(.03f,.1f,11800)==Compound::endurance);
    CHECK(Tread::recommend(.12f,.6f,21000)==Compound::rain);
    CHECK(Tread::recommend(.3f,.2f,1400)==Compound::road);
    for(auto weather:{Weather::dry,Weather::storm}) {
        std::array<float,compoundCount> wear{},acceleration{};
        for(auto set:{Compound::road,Compound::soft,Compound::endurance,Compound::rain,Compound::touring}) {
            Vehicle v(track,Car::filo);
            v.setSetup({.compound=set});
            v.setWeather(weather);
            v.reset(-60);
            for(unsigned i=0;i<2*hz;++i) v.step({.throttle=1});
            const auto& pose=v.state();
            CHECK(!pose.damage.wrecked() && !v.service(Compound::road));
            CHECK(v.setup().compound==set && pose.speed>3);
            wear[unsigned(set)]=pose.worstWear();
            acceleration[unsigned(set)]=pose.speed;
            v.reset(-30);
            CHECK(v.service(Compound::soft) && v.setup().compound==Compound::soft);
            CHECK(!v.state().worstWear());
        }
        if(weather==Weather::dry) {
            CHECK(wear[1]<wear[0] && wear[0]<wear[2] && wear[2]<wear[3]);
            CHECK(acceleration[2]>acceleration[0] && acceleration[0]>acceleration[3]);
            CHECK(acceleration[4]<acceleration[0] && wear[4]>0);
        } else CHECK(acceleration[3]>acceleration[0] && acceleration[0]>acceleration[2]);
    }
}
void feedback() {
    SteeringFeel rack;
    Pose pose;
    pose.wheels[0].lateralForce=pose.wheels[1].lateralForce=8000;
    CHECK(!rack.sample(pose,.25f,.016f));
    pose.speed=40;
    for(unsigned i=0;i<100;++i) {
        auto v=rack.sample(pose,1,.016f);
        CHECK(v<0 && v>=-.30f);
    }
    CHECK(std::abs(rack.sample(pose,.05f,.008f))<=.05f);
    CHECK(!rack.sample(pose,INFINITY,.016f));
    pose.tumble.active=true;
    CHECK(!rack.sample(pose,.25f,.016f));
    pose.tumble.active=false;
    CHECK(!rack.sample(pose,1,.101f));
    pose.wheels[0].lateralForce=pose.wheels[1].lateralForce=-6000;
    float first=rack.sample(pose,.15f,.01f);
    CHECK(first>0 && first<=.0181f);
    CHECK(!rack.sample(pose,.15f,0.f));
    float dry=rack.sample(pose,.15f,.09f);
    pose.wheels[0].slip=pose.wheels[1].slip=1;
    rack.stop();
    float slide=rack.sample(pose,.15f,.09f);
    CHECK(slide>0 && slide<.4f*dry);
    CHECK(!rack.sample(pose,0,.016f));
    pose.damage.drive=1;
    CHECK(!rack.sample(pose,.1f,.016f));
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    Track shortTrack;
    deposits(shortTrack);
    coaching();
    transmission(shortTrack);
    compounds(shortTrack);
    tuning(shortTrack);
    fuelBalance(shortTrack);
    endurance(shortTrack);
    impacts(Track(Circuit::spa,argv[1]));
    feedback();
}
