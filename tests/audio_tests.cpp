#include "audio/Synth.hpp"
#include "app/DriveSound.hpp"
#include "app/PitRadio.hpp"
#include "sim/LapRun.hpp"
#include "Check.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <limits>
#include <thread>
using namespace autodromo;
namespace {
double projection(const float* wave,double hz,unsigned first=Synth::sampleRate/2,unsigned end=Synth::sampleRate) {
    // Default to the steady second half of a one-second block.
    double real=0,imag=0;
    for(unsigned i=first;i<end;++i) {
        double phase=i*2*std::numbers::pi*hz/Synth::sampleRate;
        real+=wave[i]*std::cos(phase);
        imag+=wave[i]*std::sin(phase);
    }
    return std::hypot(real,imag);
}

constexpr unsigned rateHz=Synth::sampleRate;
using Channel=std::array<float,rateHz>;
struct Recording {
    Channel left{},right{};
    void render(Synth& synth,Sound sound) {
        synth.render(left.data(),right.data(),rateHz,sound);
    }
    void take(Sound sound) {
        Synth synth;
        render(synth,sound);
    }
};
double energy(const Channel& channel,unsigned from=rateHz/2,unsigned to=rateHz) {
    double sum=0;
    for(unsigned i=from;i<to;++i) sum+=square(channel[i]);
    return sum;
}
double tonePower(const Channel& channel,double hz) {
    auto level=projection(channel.data(),hz);
    return 4*level*level/(rateHz*energy(channel));
}

void receiver() {
    PitRadio radio;
    Request r;
    r.session.mode=Discipline::race;
    r.session.weekend.strategy=true;
    r.time=8.f;
    r.pose.speed=23.f;
    r.race.seconds=5;
    r.race.phase=RacePhase::racing;
    r.race.participants=3;
    r.race.laps=3;
    auto sample=[&](float dt) {
        r.time+=dt;
        r.radio=radio.update(r);
        return r.radio.call;
    };
    auto& a=r.race.opponents[0];
    auto& b=r.race.opponents[1];
    a.position=rightOf(direction(r.pose.heading))*-2.1f;
    a.height=5;
    CHECK(sample(.01f)==Call::none && sample(.2f)==Call::none);
    a.height=0;
    CHECK(sample(.01f)==Call::none && sample(.05f)==Call::none);
    CHECK(sample(.03f)==Call::left);
    auto signal=driveSound(r);
    auto serial=signal.radio.serial;
    CHECK(serial && signal.radio.pan()==-1);
    CHECK(sample(.025f)==Call::left && r.radio.serial==serial);
    a.height=3;
    CHECK(sample(.08f)==Call::left && sample(.33f)==Call::left);
    a.height=0;
    CHECK(sample(.035f)==Call::left && r.radio.serial==serial);
    b.position=-a.position;
    CHECK(sample(.1f)==Call::left && sample(.1f)==Call::between);
    a.height=4;
    CHECK(sample(.01f)==Call::between && sample(.49f)==Call::right);
    b.height=4;
    CHECK(sample(.01f)==Call::right && sample(.51f)==Call::clear);
    CHECK(sample(.3f)==Call::clear && !driveSound(r).radio.serial);
    r.race.localYellow=true;
    CHECK(sample(.01f)==Call::caution);
    r.race.localYellow=false;
    CHECK(sample(.01f)==Call::green);
    r.paused=true;
    CHECK(sample(0)==Call::none && !driveSound(r).radio.serial);
    r.paused=false;
    CHECK(sample(.01f)==Call::none);
    r.race.entries[0].callPit=true;
    r.race.seconds=25;
    for(int i=0;i<4;++i) sample(.6f);
    CHECK(r.radio.call==Call::box);
    r.race.entries[0].pitPhase=PitPhase::lane;
    CHECK(sample(.05f)==Call::none);
    r.race.entries[0].pitPhase=PitPhase::track;
    r.race.entries[0].callPit=false;
    CHECK(sample(.01f)==Call::release);
    r.time=0;
    r.race.range={30,1,100,200};
    CHECK(sample(.01f)==Call::save);
    r.race.range={350,1,100,400};
    r.time=0;
    CHECK(sample(0)==Call::energy);
    r.race.range={};
    r.pose.damage.tires[1]=.81f;
    radio.reset();
    CHECK(sample(.03f)==Call::flat);
    r.pose.damage={};
    r.pose.wheels[3].wear=.78f;
    radio.reset();
    CHECK(sample(.03f)==Call::wear);
    r.teamRadio=false;
    CHECK(sample(.03f)==Call::none);
    r.teamRadio=true;
    r.race={};
    r.trial.phase=TrialPhase::timed;
    r.trial.brakeTurn=2;
    r.trial.lap=3;
    r.trial.brakeIn=20.f;
    r.trial.mode=GhostMode::best;
    CHECK(sample(.1f)==Call::none);
    r.trial.brakeIn=7;
    r.pose.brake=.45f;
    CHECK(sample(.1f)==Call::none);
    r.pose.brake=0;
    CHECK(sample(.1f)==Call::brake && r.radio.serial>serial && !r.radio.visible());
    auto prev=r.radio.serial;
    CHECK(sample(.03f)==Call::brake && r.radio.serial==prev);
    r.tv.active=true;
    CHECK(!driveSound(r).radio.serial && sample(.1f)==Call::none);
    r.tv.active=false;
    CHECK(sample(.1f)==Call::none);
    ++r.trial.lap;
    CHECK(sample(.03f)==Call::brake && r.radio.serial!=prev);

    // Compare against an identical engine over irregular callback lengths.
    // Repeating a mailbox value must neither retrigger nor consume RNG.
    for(auto call:{Call::left,Call::right,Call::between,Call::brake,Call::wear,Call::clear,Call::penalty}) {
        Synth plain,receiver;
        std::array<float,737> l{},rr{},plainL{},plainR{};
        double le=0,re=0;
        Sound clean=signal;
        clean.radio={};
        signal.radio.call=call;
        for(unsigned at=0;at<rateHz;at+=l.size()) {
            plain.render(plainL.data(),plainR.data(),l.size(),clean);
            receiver.render(l.data(),rr.data(),l.size(),signal);
            for(size_t i=0;i<l.size();++i) {
                CHECK(std::isfinite(l[i]) && std::isfinite(rr[i]));
                if(at+i>rateHz*.32) CHECK(l[i]==plainL[i] && rr[i]==plainR[i]);
                le+=square(l[i]-plainL[i]);
                re+=square(rr[i]-plainR[i]);
            }
        }
        CHECK(le+re>2);
        if(call==Call::left) CHECK(le>re*16);
        if(call==Call::right) CHECK(re>le*16);
        if(!signal.radio.pan()) CHECK(std::abs(le-re)<.20f*(le+re));
    }
}

void coherentControls() {
    AudioControls controls;
    CHECK(controls.sample().gain==0);
    constexpr int count=65000;
    std::atomic<bool> done=false;
    std::thread display([&] {
        for(int i=1;i<=count;++i) {
            Sound frame;
            frame.rpm=float(i);
            frame.car=cars[i%cars.size()];
            frame.powerKW=-float(i);
            frame.tires[1].wheelHz=float(i+1);
            frame.tires[0].front=float(i+4);
            frame.tires[1].rear=float(i+5);
            frame.tires[1].pickup=float(i+6);
            frame.brakeTime=float(i+7);
            frame.tires[0].brakes.valve=float(i+8);
            frame.tires[1].brakes.rotor=float(i+9);
            frame.tires[1].brakes.rotorHz=float(i+10);
            frame.traffic.back().delay=float(i-1);
            frame.traffic.back().brakes={float(i+11),float(i+12),float(i+13)};
            frame.reflections[2].delay=float(i+2);
            frame.wiper=float(i+3);
            frame.windshield={float(i+14),float(i+15)};
            controls.publish(frame);
        }
        done=true;
    });
    unsigned prior=0;
    do {
        auto s=controls.sample();
        if(!s.gain) continue;
        auto id=unsigned(s.rpm);
        CHECK(id>=prior && s.car==cars[id%cars.size()]);
        CHECK(s.powerKW==-s.rpm && s.tires[1].wheelHz==s.rpm+1 && s.traffic.back().delay==s.rpm-1);
        CHECK(s.reflections[2].delay==s.rpm+2 && s.wiper==s.rpm+3);
        CHECK(s.tires[0].front==s.rpm+4 && s.tires[1].rear==s.rpm+5);
        CHECK(s.tires[1].pickup==s.rpm+6);
        CHECK(s.brakeTime==s.rpm+7 && s.tires[0].brakes.valve==s.rpm+8);
        CHECK(s.tires[1].brakes.rotor==s.rpm+9 && s.tires[1].brakes.rotorHz==s.rpm+10);
        auto pass=s.traffic.back().brakes;
        CHECK(pass.valve==s.rpm+11 && pass.rotor==s.rpm+12 && pass.rotorHz==s.rpm+13);
        CHECK(s.windshield[0]==s.rpm+14 && s.windshield[1]==s.rpm+15);
        prior=id;
    } while(!done);
    display.join();
    CHECK(controls.sample().rpm==count && controls.sample().rpm==count);
}

void powertrains() {
    static Recording clip;
    for(auto car:{Car::cala,Car::bruma,Car::filo}) {
        float rpm=car==Car::bruma?3600.f:5200.f;
        Sound drive{rpm,.90f,0,0,.57f};
        drive.car=car;
        clip.take(drive);
        double cycle=rpm/120.;
        double firing=cycle*spec(car).cylinders;
        double ratio=tonePower(clip.left,firing);
        // The firing order should remain prominent without swallowing the
        // remaining harmonics and turbulent flow at a pipe resonance.
        CHECK(ratio>.08 && ratio<.86);
        CHECK(ratio>10*tonePower(clip.left,firing+19.));
        auto odd=tonePower(clip.left,3*cycle)+tonePower(clip.left,5*cycle);
        if(car==Car::filo) CHECK(odd>.10);
        auto full=energy(clip.left);
        drive.ignition=0;
        clip.take(drive);
        CHECK(energy(clip.left)<.32*full);
        std::printf("%s | firing %.1f Hz %.1f%% | 3rd + 5th cycle orders %.1f%%\n",
                    spec(car).name,firing,ratio*100,odd*100);
    }

    // The cabin should retain both a distinct firing rate and intake texture
    // under constant load. At 6000 RPM the analysis window spans 25 cycles.
    Sound cabin{6000,.9f,0,0,.57f,1};
    cabin.car=Car::filo;
    clip.take(cabin);
    double periodic=0;
    for(unsigned order=1;order<=28;++order) periodic+=tonePower(clip.left,50*order);
    double firing=tonePower(clip.left,400);
    CHECK(periodic>.45 && periodic<.90 && firing>.12 && firing<.58);
    std::printf("V8 cabin | 400 Hz firing %.1f%% | first 28 cycle orders %.1f%%\n",firing*100,periodic*100);

    Sound rotor{7800,.88f,0,0,.57f};
    rotor.car=Car::arco;
    rotor.powerKW=340;
    clip.take(rotor);
    double drive=tonePower(clip.left,520);
    // Near-field bearing and air noise have a stereo component independent
    // of tire contact. Neither channel should be dominated by one sine.
    double side=0;
    for(unsigned i=rateHz/2;i<rateHz;++i) side+=square(clip.left[i]-clip.right[i]);
    CHECK(side>.03*energy(clip.left) && side<.3*energy(clip.left));
    CHECK(drive>.15 && drive<.55 && tonePower(clip.right,520)<.55);
    CHECK(drive>2*tonePower(clip.left,1040));
    CHECK(drive>100*tonePower(clip.left,390));
    rotor.throttle=0;
    rotor.powerKW=-126;
    clip.take(rotor);
    double regen=tonePower(clip.left,1040);
    CHECK(regen>1.3*tonePower(clip.left,520));
    std::printf("Arco E | drive at 520 Hz %.1f%% | regeneration at 1040 Hz %.1f%%\n",100*drive,100*regen);
    // At equal recovered power, the generator transmits more torque
    // to the lower body mode as the shaft slows.
    rotor.powerKW=-50;
    rotor.rpm=9600;
    clip.take(rotor);
    double fast=projection(clip.left.data(),320);
    rotor.rpm=3600;
    clip.take(rotor);
    CHECK(projection(clip.left.data(),120)>1.08*fast);
    rotor.rpm=0;
    clip.take(rotor);
    CHECK(!energy(clip.left,0) && !energy(clip.right,0));
    rotor.powerKW=0;
    clip.take(rotor);
    CHECK(!energy(clip.left,0) && !energy(clip.right,0));

    // Identical RPM and torque envelopes isolate the gear-change transient.
    Synth shifted,fixed;
    static Recording baseline;
    Sound gas{6800,.9f,47,0,.57f};
    gas.car=Car::filo;
    baseline.render(fixed,gas);
    clip.render(shifted,gas);
    gas.ignition=0;
    baseline.render(fixed,gas);
    gas.gear=2;
    clip.render(shifted,gas);
    for(unsigned i=0;i<rateHz;++i) clip.left[i]-=baseline.left[i];
    CHECK(energy(clip.left,0,4800)>.05 && energy(clip.left)<1.e-9);
}

void gearChanges(const Track& track) {
    // Launch at the start of the pit straight and compare full and part
    // throttle through the first upshift. Keep the actual ignition and RPM.
    constexpr unsigned fps=60, block=rateHz/fps;
    static_assert(FixedClock::hz%fps==0 && rateHz%fps==0);
    for(auto car:{Car::cala,Car::bruma}) for(float load:{1.f,.46f}) {
        Vehicle vehicle(track,car);
        vehicle.reset(-43);
        Synth synth;
        static Channel gap;
        std::array<float,block> left{},right{};
        std::array<double,6> approach{};
        double minimum=1.e9;
        unsigned count=0;
        float before=0,after=0,middle=0;
        bool limit=false;
        for(unsigned i=0;i<fps*8;++i) {
            for(unsigned j=0;j<FixedClock::hz/fps;++j) {
                auto input=vehicle.benchmarkInput(.988f);
                if(vehicle.state().rpm>spec(car).shiftRPM-790.f) limit=true;
                if(limit) input.throttle=load;
                vehicle.step(input);
            }
            auto next=driveSound(vehicle.state(),true,false,car);
            if(next.gear==2 && next.ignition) break;
            CHECK(count+block<=gap.size());
            synth.render(left.data(),right.data(),block,next);
            double sum=0;
            for(unsigned n=0;n<block;++n) {
                float y=(left[n]+right[n])*.5f;
                sum+=y*y;
                if(next.gear==2) gap[count+n]=y;
            }
            float firing=next.rpm*spec(car).cylinders/120.f;
            if(next.gear==1) {
                approach[i%approach.size()]=sum;
                before=firing;
            } else {
                CHECK(next.gear==2 && !next.ignition);
                minimum=std::min(sum,minimum);
                middle=after;
                after=firing;
                count+=block;
            }
        }
        CHECK(count>=3*block && before>after);
        double mean=0;
        for(double x:approach) mean+=x/approach.size();
        // Compare the firing order at the middle of the last 33 ms with
        // the old order. The engine should stay audible as its pitch falls.
        CHECK(minimum>.105*mean && minimum<.58*mean);
        double oldTone=projection(gap.data(),before,count-2*block,count);
        double newTone=projection(gap.data(),middle,count-2*block,count);
        CHECK(newTone>1.4*oldTone);
        std::printf("%s load %.2f | %u ms, dip %.2f dB | %.0f -> %.0f Hz, %.2fx\n",
                    spec(car).name,load,count*1000/rateHz,10*std::log10(minimum/mean),before,after,newTone/oldTone);
    }
    // At the gearbox reversal threshold there should be no selector impact.
    for(int gear:{1,-1}) {
        Sound signal{940,0,.35f*gear,0,.57f,1};
        signal.gear=gear;
        static Recording coast,change;
        Synth holding,swapping;
        coast.render(holding,signal);
        change.render(swapping,signal);
        signal.speed=0;
        coast.render(holding,signal);
        signal.gear=-gear;
        change.render(swapping,signal);
        float difference=0;
        for(unsigned i=0;i<rateHz/500;++i)
            difference=std::max(difference,std::abs(change.left[i]-coast.left[i]));
        CHECK(difference<.0004f);
    }
}

void surfaceAndDamage() {
    Request req;
    req.car=Car::arco;
    req.pose.rpm=0;
    req.session.weather=Weather::rain;
    static Recording rain,storm;
    rain.take(driveSound(req));
    req.session.weather=Weather::storm;
    storm.take(driveSound(req));
    CHECK(energy(rain.left)>.05 && energy(storm.left)>1.25*energy(rain.left));
    req.pose.speed=34;
    for(auto& wheel:req.pose.wheels) {
        wheel.speed=16*tau;
        wheel.load=spec(req.car).weight()*.25f;
    }
    auto wet=driveSound(req);
    CHECK(wet.wet==1 && wet.tires[0].spray>.99f && wet.tires[1].spray>.99f);
    req.pose.wheels[0].swept=req.pose.wheels[2].swept=.74f;
    auto line=driveSound(req);
    CHECK(line.tires[0].spray<wet.tires[0].spray*.63f && line.tires[0].film<=wet.tires[0].film*.35f);
    CHECK(line.tires[1].spray==wet.tires[1].spray && line.tires[1].film==wet.tires[1].film);
    req.pose.wheels[0].swept=req.pose.wheels[2].swept=0;
    req.session.weather=Weather::dry;
    auto intact=driveSound(req);
    req.pose.damage.tires[0]=.9f;
    req.pose.wheels[0].slip=1;
    CHECK(!driveSound(req).tires[0].flat);
    req.pose.wheels[0].deflation=.5f;
    auto partial=driveSound(req);
    req.pose.wheels[0].deflation=1;
    auto flat=driveSound(req);
    CHECK(partial.tires[0].flat==flat.tires[0].flat*.5f);
    CHECK(flat.tires[0].wheelHz==16 && flat.tires[0].flat>.49f && !flat.tires[1].flat && flat.slipPan<0);
    rain.take(intact);
    storm.take(flat);
    static Recording halfway,locked;
    halfway.take(partial);
    flat.tires[0].wheelHz=0;
    locked.take(flat);
    CHECK(locked.left==rain.left && locked.right==rain.right);
    float previous=0,jump=0;
    for(unsigned i=0;i<rateHz;++i) {
        float pressure=storm.left[i]-rain.left[i];
        jump=std::max(jump,std::abs(pressure-previous));
        previous=pressure;
        storm.left[i]=std::abs(pressure);
        storm.right[i]-=rain.right[i];
        halfway.left[i]-=rain.left[i];
    }
    auto ratio=energy(halfway.left)/energy(storm.left);
    CHECK(ratio>.2 && ratio<.3 && jump<.1f);
    CHECK(energy(storm.left)>6*energy(storm.right));
    CHECK(projection(storm.left.data(),16)>6*projection(storm.left.data(),22));
    req.pose={};
    req.car=Car::filo;
    req.pose.damage.drive=1;
    req.pose.impact=1;
    req.pose.impactPan=1;
    auto wreck=driveSound(req);
    CHECK(!wreck.rpm && !wreck.throttle && !wreck.ignition);
    storm.take(wreck);
    auto attack=energy(storm.right,0,4800);
    CHECK(attack>1 && attack>5*energy(storm.left,0,4800));
    CHECK(energy(storm.right)<attack*.001);
    std::printf("Puncture at 16 Hz | held impact first 100 ms %.3f, last 500 ms %.6f\n",
                attack,energy(storm.right));
}

double band(const Channel& signal,unsigned low,unsigned high,unsigned start=0) {
    double sum=0;
    for(unsigned hz=low;hz<=high;hz+=10) {
        auto magnitude=projection(signal.data(),hz,start,start+rateHz/10);
        sum+=magnitude*magnitude;
    }
    return sum;
}

void brakeContacts() {
    Request r;
    r.car=Car::arco;
    auto& p=r.pose;
    p.speed=35;
    p.rpm=8300;
    p.brake=.87f;
    for(auto& w:p.wheels) {
        w.speed=p.speed/Vehicle::radius;
        w.load=.25f*spec(r.car).weight();
    }
    auto& wheel=p.wheels[0];
    wheel.speed=16*tau;
    wheel.brakeC=WheelHeat::fadeStart;
    CHECK(!driveSound(r).tires[0].brakes.rotor);
    wheel.brakeC+=40;
    auto warm=driveSound(r).tires[0].brakes.rotor;
    wheel.brakeC=780;
    auto hot=driveSound(r);
    CHECK(warm>0 && hot.tires[0].brakes.rotor>warm && hot.tires[0].brakes.rotorHz==16 && !hot.tires[1].brakes.rotor);
    wheel.brakeC=22;
    wheel.speed*=.9f;
    CHECK(!driveSound(r).tires[0].brakes.valve);
    p.absActive=true;
    auto pump=driveSound(r);
    CHECK(pump.tires[0].brakes.valve>0 && !pump.tires[1].brakes.valve && !pump.tires[0].brakes.rotor);
    wheel.brakeC=780;
    auto inactive=[&] {
        auto left=driveSound(r).tires[0];
        CHECK(!left.brakes.valve && !left.brakes.rotor && !left.brakes.rotorHz);
    };
    p.speed=0;
    inactive();
    p.speed=35;
    wheel.load=0;
    inactive();
    wheel.load=.25f*spec(r.car).weight();
    wheel.speed=0; // the chassis slides but the disc has stopped
    inactive();
    p.absActive=false;
    p.wheels[2].brakeC=780;
    p.brake=0;
    inactive();
    p.brake=.10f;
    CHECK(driveSound(r).tires[0].brakes.rotor>0);
    p.powerKW=-80; // generator covers the rear demand
    inactive();
    r.camera=Camera::trackside;
    r.clip.sound.seconds=2.75;
    r.clip.sound.emitted=p;
    CHECK(driveSound(r).brakeTime==2.75f);

    // Isolate each new voice by subtracting the same engine and road.
    static Recording reference,delta;
    auto render=[](Sound mix,unsigned fps) {
        auto clean=mix;
        for(auto& t:clean.tires) t.brakes.valve=t.brakes.rotor=t.brakes.rotorHz=0;
        reference.take(clean);
        Synth synth;
        unsigned step=fps?rateHz/fps:rateHz;
        for(unsigned i=0;i<rateHz;i+=step) {
            mix.brakeTime=float(i)/rateHz;
            synth.render(delta.left.data()+i,delta.right.data()+i,step,mix);
        }
        for(unsigned i=0;i<rateHz;++i) {
            delta.left[i]-=reference.left[i];
            delta.right[i]-=reference.right[i];
        }
    };
    for(auto mix:{hot,pump}) {
        render(mix,30);
        CHECK(energy(delta.left)>.005 && energy(delta.left)>8*energy(delta.right));
        auto first=delta.left;
        render(mix,120);
        CHECK(first==delta.left);
        if(mix.tires[0].brakes.rotor) {
            CHECK(band(first,1800,2400)>band(first,150,900));
            for(auto& v:first) v=std::abs(v);
            CHECK(projection(first.data(),16)>3*projection(first.data(),24));
        } else CHECK(band(first,150,900)>band(first,1800,2400));
        render(mix,0); // a frozen snapshot cannot keep either voice alive
        CHECK(energy(delta.left,0,rateHz/8)>0 && !energy(delta.left) && !energy(delta.right));
        if(mix.tires[0].brakes.valve)
            CHECK(energy(delta.left,rateHz/16,rateHz/8)<.01*energy(delta.left,0,rateHz/16));
        mix.reverseView=1;
        render(mix,60);
        CHECK(energy(delta.right)>8*energy(delta.left));
        mix.speed=0; // stale wheel data must stay silent with the car stopped
        render(mix,60);
        CHECK(!energy(delta.left,0) && !energy(delta.right,0));
    }
}

void wetBraking() {
    Track track;
    constexpr unsigned fps=60,block=rateHz/fps;
    static Recording audio,bed;
    for(auto model:{Car::bruma,Car::arco}) {
        Vehicle vehicle(track,model);
        vehicle.setWeather(Weather::storm);
        vehicle.setAids({.abs=true});
        vehicle.reset(-54);
        for(int i=0;i<12*FixedClock::hz && vehicle.state().kmh()<104;++i) vehicle.step({1});
        CHECK(vehicle.state().kmh()>=104);
        Request view;
        view.car=model;
        view.camera=Camera::cabin;
        view.session.weather=Weather::storm;
        view.trial.phase=TrialPhase::timed;
        Synth both,control;
        for(unsigned frame=0;frame<fps;++frame) {
            for(unsigned tick=0;tick<FixedClock::hz/fps;++tick)
                vehicle.step({0,1,vehicle.benchmarkInput().steer});
            view.pose=vehicle.state();
            view.time=float(frame)/fps;
            view.trial.distance=vehicle.contact().road.distance;
            auto live=driveSound(view,&track);
            both.render(audio.left.data()+frame*block,audio.right.data()+frame*block,block,live);
            view.pose.absActive=false;
            control.render(bed.left.data()+frame*block,bed.right.data()+frame*block,block,driveSound(view,&track));
        }
        CHECK(view.pose.brake>.95f && vehicle.state().absActive && !vehicle.state().impact);
        float peak=0;
        for(unsigned i=0;i<rateHz;++i) {
            peak=std::max({peak,std::abs(audio.left[i]),std::abs(audio.right[i])});
            audio.left[i]-=bed.left[i];
            audio.right[i]-=bed.right[i];
        }
        auto ratio=(energy(audio.left)+energy(audio.right))/(energy(bed.left)+energy(bed.right));
        auto local=[](const Recording& take) {
            return band(take.left,100,900,rateHz/2)+band(take.right,100,900,rateHz/2);
        };
        auto pressure=local(audio)/local(bed);
        std::printf("%s storm cabin | ABS %.1f dB relative to engine and road, %.1f dB at 100–900 Hz, peak %.4f\n",
                    spec(model).name,10*std::log10(ratio),10*std::log10(pressure),peak);
        CHECK(peak<.56f && ratio>.003 && ratio<.30 && pressure>.003 && pressure<.50);
    }
}

void splitGrip() {
    Track track;
    constexpr unsigned hz=FixedClock::hz;
    for(auto model:{Car::arco,Car::filo}) for(int side:{0,1}) {
        Vehicle v(track,model);
        v.setAids({.abs=true});
        v.setWeather(Weather::storm);
        v.reset(-54,side?5.5f:-5.5f);
        for(unsigned i=0;i<6*hz && v.state().kmh()<55;++i) v.step({1});
        CHECK(v.state().kmh()>=55);
        unsigned heard=0,estimated=0;
        for(unsigned tick=0;tick<hz;++tick) {
            v.step({.brake=model==Car::arco?.51f:.48f});
            auto p=v.sample(.4f);
            if(!p.absActive) continue;
            CHECK((p.brakes[side].release || p.brakes[side+2].release) && !p.impact);
            CHECK(!p.brakes[1-side].release && !p.brakes[3-side].release);
            auto bus=driveSound(p,true,false,model,Weather::storm);
            CHECK(!bus.tires[1-side].brakes.valve);
            heard+=bus.tires[side].brakes.valve>0;
            // The same wheel speeds also suggest slip on the high-grip
            // side. Only the pressure observation resolves the ambiguity.
            p.brakes={};
            estimated+=driveSound(p,true,false,model,Weather::storm).tires[1-side].brakes.valve>0;
        }
        CHECK(heard>hz*9/10 && estimated>hz*8/10);
    }
}

void frictionEffort() {
    Track track;
    Vehicle v(track,Car::arco);
    v.reset(-54);
    constexpr unsigned hz=FixedClock::hz;
    auto& p=v.state();
    for(unsigned i=0;i<10*hz && p.kmh()<100;++i) v.step({1});
    // Preheat just the rear rotors on this test vehicle. A lift, a light
    // press and a firm press can all charge the battery.
    for(int i:{2,3}) const_cast<Pose&>(p).wheels[i].brakeC=800;
    auto listen=[&] {return driveSound(p,true,false,v.model());};
    for(float pedal:{0.f,.10f,.95f}) {
        for(unsigned tick=0;tick<hz/3;++tick) v.step({.brake=pedal});
        auto sound=listen();
        CHECK(p.powerKW< -20 && bool(sound.brake)==bool(pedal));
        for(int i:{2,3}) {
            CHECK(p.wheels[i].brakeC>WheelHeat::fadeStart);
            CHECK(bool(p.brakes[i].pad)==(pedal>.5f));
            CHECK(bool(sound.tires[i%2].brakes.rotor)==(pedal>.5f));
        }
    }
    v.step({.handbrake=true});
    CHECK(p.brakes[2].frictionNm()>3000 && listen().tires[0].brakes.rotor>0);
    for(unsigned tick=0;tick<hz/4;++tick) v.step({.handbrake=true});
    CHECK(!p.wheels[2].speed && !listen().tires[0].brakes.rotor);
    v.step({});
    CHECK(!p.brakes[2].pad && !listen().tires[0].brakes.rotor);
    v.recover(60);
    for(unsigned i=0;i<6*hz && p.kmh()<40;++i) v.step({.reverse=true});
    CHECK(p.gear<0 && p.speed< -11);
    for(unsigned i=0;i<hz/8;++i) v.step({.brake=1});
    CHECK(p.powerKW>=0 && p.wheels[2].speed<0 && p.brakes[2].pad);
    auto rear=listen().tires[0].brakes;
    CHECK(rear.rotor>0 && rear.rotorHz==-p.wheels[2].speed/tau);
}

void opponentBrakes() {
    Request r;
    r.race.phase=RacePhase::racing;
    r.race.seconds=5;
    auto& car=r.race.opponents[0];
    car.speed=31;car.rpm=5100;car.absActive=true;car.brake=.8f;
    car.brakes.fill({0,0});
    car.brakes[0]=BrakeContact::measure(.7f,950);
    auto& w=car.wheels[0];
    w.speed=80;w.load=3600;w.brakeC=790;
    car.position={3,0};
    auto near=driveSound(r);
    auto side=near.traffic[0].brakes;
    CHECK(side.valve>0 && side.rotor>0 && side.rotorHz==w.speed/tau);
    car.position={-3,0}; // the far side is screened by the body
    auto far=driveSound(r).traffic[0].brakes;
    CHECK(far.valve>0 && far.valve<side.valve && far.rotor>0 && far.rotor<side.rotor);
    auto quiet=[&] {
        auto b=driveSound(r).traffic[0].brakes;
        CHECK(!b.valve && !b.rotor);
    };
    car.position={24,0};
    quiet();
    car.position={3,0};
    r.race.entries[1].retired=true;
    quiet();
    r.race.entries[1].retired=false;
    car.speed=0;
    quiet();
    constexpr unsigned block=rateHz/60;
    static Recording delta,base;
    for(bool advancing:{true,false}) {
        Synth sound,bed;
        for(unsigned i=0;i<rateHz;i+=block) {
            auto mix=near;
            mix.brakeTime=advancing?float(i)/rateHz:0;
            sound.render(delta.left.data()+i,delta.right.data()+i,block,mix);
            mix.traffic[0].brakes={};
            bed.render(base.left.data()+i,base.right.data()+i,block,mix);
        }
        for(unsigned i=0;i<rateHz;++i) {
            delta.left[i]-=base.left[i];
            delta.right[i]-=base.right[i];
        }
        if(advancing) CHECK(energy(delta.right)>.01 && energy(delta.right)>8*energy(delta.left));
        else CHECK(!energy(delta.left) && !energy(delta.right));
    }
}

void lateralScrub() {
    Request view;
    view.car=Car::filo;
    view.camera=Camera::cabin;
    auto& p=view.pose;
    auto& wheel=p.wheels[0];
    wheel.load=.25f*spec(view.car).weight();
    wheel.steer=.12f;
    CHECK(!driveSound(view).tires[0].front);
    p.speed=31;
    for(auto surface:{Surface::asphalt,Surface::kerb,Surface::runoff,Surface::grass,Surface::gravel}) {
        wheel.surface=surface;
        auto tire=driveSound(view).tires[0];
        bool paved=surface!=Surface::grass && surface!=Surface::gravel;
        CHECK((tire.front>.49f)==paved && !tire.rear);
    }
    wheel.surface=Surface::asphalt;
    wheel.steer=0;
    wheel.speed=180;
    wheel.slip=p.slip=1;
    CHECK(!driveSound(view).tires[0].front); // pure longitudinal slip
    wheel.steer=.12f;
    wheel.load=0;
    CHECK(!driveSound(view).tires[0].front);

    // Compare the same loaded side, changing only the axle. Isolating
    // these bands prevents engine harmonics from obscuring either one.
    static Recording clip,reference;
    auto ratio=[&](bool front) {
        Sound target{0};
        target.car=Car::arco;
        target.speed=31;
        reference.take(target);
        (front?target.tires[0].front:target.tires[0].rear)=.65f;
        clip.take(target);
        for(unsigned i=0;i<rateHz;++i) {
            clip.left[i]-=reference.left[i];
            clip.right[i]-=reference.right[i];
        }
        CHECK(energy(clip.left)>6*energy(clip.right));
        return band(clip.left,1200,1900)/band(clip.left,450,820);
    };
    double front=ratio(true),rear=ratio(false);
    CHECK(front>3 && rear<.5);

    // Match the 120 km/h power turn from the vehicle maneuver suite.
    // The outside front scrubs first. The steering correction aligns the
    // front patches before the rear has stopped sliding.
    Track track;
    Vehicle car(track,view.car);
    car.reset(-54.f,-3.65f);
    for(int i=0;i<12*FixedClock::hz && car.state().kmh()<120;++i) car.step({1});
    CHECK(car.state().kmh()>=120);
    auto advance=[&](unsigned ticks,Controls controls) {
        for(unsigned i=0;i<ticks;++i) car.step(controls);
        p=car.state();
        return driveSound(view);
    };
    auto entry=advance(96,{1,0,1});
    CHECK(std::abs(p.lateral)<.07f*p.speed);
    CHECK(entry.tires[0].front>.6f && entry.tires[0].front>1.5f*entry.tires[0].rear);
    CHECK(entry.tires[0].front>2*entry.tires[1].front);
    advance(67,{1,0,1});
    auto catchSlide=advance(25,{0,0,-.85f});
    CHECK(catchSlide.tires[0].rear>.6f && catchSlide.tires[0].front<.05f);
    Synth synth;
    clip.render(synth,catchSlide);
    view.paused=true;
    auto paused=driveSound(view);
    CHECK(!paused.gain);
    reference.render(synth,paused);
    CHECK(std::abs(reference.left.front()-clip.left.back())<.12f);
    CHECK(energy(reference.left,0,rateHz/50)>.01);
    CHECK(!energy(reference.left) && !energy(reference.right));
    reference.render(synth,paused);
    CHECK(!energy(reference.left,0) && !energy(reference.right,0));
    view.paused=false;
    clip.render(synth,driveSound(view));
    CHECK(std::abs(clip.left.front())<.001f && energy(clip.left)>1);
    advance(30,{0,0,-.85f});
    auto recovered=advance(89,{});
    for(auto& side:recovered.tires) CHECK(!side.front && !side.rear);
    std::printf("Lateral scrub | high/low power ratio front %.2f rear %.2f\n",front,rear);
}

void localImpacts() {
    Request r;
    r.car=Car::arco;
    r.camera=Camera::chase;
    auto& p=r.pose;
    p.rpm=0;
    // Same saturated display envelope, different impulses and body panels.
    p.impact=1;
    p.strike.normal=direction(p.heading);
    p.strike.deltaV=4;
    static Recording strong,other;
    other.take(driveSound(r));
    p.strike.deltaV=19;
    strong.take(driveSound(r));
    auto attack=energy(strong.left,0,rateHz/6);
    CHECK(attack>2*energy(other.left,0,rateHz/6));
    CHECK(energy(strong.left)<.0001*attack);
    p.strike.normal=-p.strike.normal;
    other.take(driveSound(r));
    auto ratio=[&](const Channel& a){return band(a,250,360)/band(a,130,220);};
    CHECK(ratio(strong.left)>2*ratio(other.left));
    p.strike.normal=-p.strike.normal;
    r.camera=Camera::cabin;
    other.take(driveSound(r));
    // The cabin filters exterior sound. Strong strikes retain more low
    // energy through the body than midrange energy through the air.
    double low=band(other.left,60,160)/band(strong.left,60,160);
    double mid=band(other.left,300,600)/band(strong.left,300,600);
    CHECK(low>.75 && low>1.2*mid);
    CHECK(energy(other.left)<.0001*attack);

    r.camera=Camera::chase;
    p.impactPan=-1;
    p.strike.normal=-rightOf(direction(p.heading));
    p.strike.deltaV=3;
    strong.take(driveSound(r));
    p.strike.carry=direction(p.heading)*38.f;
    other.take(driveSound(r));
    CHECK(band(other.left,900,3200)>3*band(strong.left,900,3200));
    CHECK(energy(other.left,0)>6*energy(other.right,0));
    // Switching the view while a frame is held must not trigger a second
    // collision on the other side of the stereo image.
    Synth changing;
    strong.render(changing,driveSound(r));
    r.camera=Camera::front;
    strong.render(changing,driveSound(r));
    CHECK(energy(strong.left,0)+energy(strong.right,0)<.0001);
    strong.take(driveSound(r));
    for(unsigned i=0;i<rateHz;++i) {
        CHECK(std::abs(strong.left[i]-other.right[i])<1.e-6f);
        CHECK(std::abs(strong.right[i]-other.left[i])<1.e-6f);
    }
    p.strike.age=.5f;
    CHECK(!driveSound(r).impulse);
}

void waterFilm(const Track& track) {
    Pose p,wetSpot;
    p.rpm=0;
    p.speed=31;
    for(auto& w:p.wheels) w.load=.25f*spec(Car::arco).weight();
    auto controls=[&](Weather weather){return driveSound(p,false,false,Car::arco,weather);};
    for(auto weather:{Weather::rain,Weather::storm}) {
        Sound deepest;
        float contrast=0;
        for(float s=0;s<track.length();s+=2) {
            auto road=track.at(s);
            p.position=road.point;
            p.heading=std::atan2(road.forward.x,-road.forward.y);
            auto sound=controls(weather);
            auto f=direction(p.heading),l=p.position-rightOf(f)*Vehicle::halfAxle;
            float a=ponding(l+f*Vehicle::front,wetness(weather));
            float b=ponding(l-f*Vehicle::rear,wetness(weather));
            CHECK(std::abs(sound.tires[0].film-.5f*(a+b))<.0003f);
            float delta=sound.tires[0].film-sound.tires[1].film;
            if(delta>contrast) {contrast=delta;deepest=sound;wetSpot=p;}
        }
        CHECK(contrast>.45f);
        static Recording wet,base;
        wet.take(deepest);
        deepest.tires[0].film=0;
        base.take(deepest);
        for(unsigned i=0;i<rateHz;++i) {
            wet.left[i]-=base.left[i];
            wet.right[i]-=base.right[i];
        }
        CHECK(energy(wet.left)>1 && energy(wet.left)>6*energy(wet.right));
    }
    p=wetSpot;
    CHECK(!controls(Weather::dry).tires[0].film);
    for(auto surface:{Surface::kerb,Surface::runoff,Surface::gravel,Surface::grass}) {
        for(auto& w:p.wheels) w.surface=surface;
        bool paved=surface==Surface::kerb || surface==Surface::runoff;
        CHECK((controls(Weather::storm).tires[0].film>.4f)==paved);
    }
    for(auto& w:p.wheels) {w.surface=Surface::kerb;w.load=0;}
    CHECK(!controls(Weather::storm).tires[0].film);
    p=wetSpot;
    p.position.x=INFINITY;
    CHECK(!controls(Weather::storm).tires[0].film);
}

void retirement(const Track& track) {
    // A fast wall impact leaves the car moving after its engine stops.
    // Let the actual simulation freeze the car before pausing playback.
    LapRun session(track,-260,false);
    Request view;
    view.camera=Camera::cabin;
    view.car=session.car.model();
    view.trial.phase=TrialPhase::practice;
    Synth synth;
    constexpr int fps=60;
    std::array<float,rateHz/fps> left{},right{};
    bool turning=false;
    unsigned coasting=0;
    for(int frame=0;frame<25*fps;++frame) {
        for(int i=0;i<FixedClock::hz/fps;++i) {
            if(session.car.state().speed>=45) turning=true;
            session.step(turning?Controls{.throttle=.32f,.steer=-.035f}:session.car.benchmarkInput());
        }
        if(!turning) continue;
        view.pose=session.car.state();
        view.paused=view.retired=session.retired();
        auto sound=driveSound(view,&track);
        if(view.retired) {
            CHECK(!sound.gain && coasting>=2*fps-1 && coasting<=2*fps);
            static Recording tail;
            tail.render(synth,sound);
            CHECK(std::abs(tail.left.front()-left.back())<.10f);
            CHECK(std::abs(tail.right.front()-right.back())<.10f);
            CHECK(energy(tail.left,0,rateHz/50)+energy(tail.right,0,rateHz/50)>.001);
            CHECK(!energy(tail.left) && !energy(tail.right));
            return;
        }
        if(view.pose.damage.wrecked()) {
            CHECK(sound.gain>0 && !sound.rpm && !sound.ignition);
            ++coasting;
        }
        synth.render(left.data(),right.data(),unsigned(left.size()),sound);
    }
    CHECK(false);
}

void roadside(const Track& track) {
    waterFilm(track);
    if(track.mountain()) retirement(track);
    Request r;
    r.trial.phase=TrialPhase::timed;
    auto road=track.at(0);
    r.pose.position=road.point;
    r.pose.heading=std::atan2(road.forward.x,-road.forward.y);
    auto center=driveSound(r,&track).reflections;
    for(unsigned i:{0u,1u}) {
        const auto& tap=center[i];
        float expected=2*road.boundary(i?1:-1)*rateHz/Trackside::soundSpeed;
        CHECK(std::abs(tap.delay-expected)<.001f && tap.air>0 && tap.air<1);
        CHECK(tap.left>0 && tap.right>0 && (tap.left>tap.right)==(i==0));
    }
    CHECK(center[2].left>0 && (center[2].left>center[2].right)==track.mountain());
    r.pose.position=road.at(road.rightWall-1.5f);
    auto close=driveSound(r,&track).reflections;
    CHECK(std::abs(close[1].delay-3*float(rateHz)/Trackside::soundSpeed)<.07f);
    CHECK(close[1].right>center[1].right*2 && close[0].left<center[0].left);
    r.camera=Camera::front;
    auto behind=driveSound(r,&track).reflections;
    CHECK(behind[1].left==close[1].right && behind[1].right==close[1].left);
    r.trial.phase=TrialPhase::practice;
    CHECK(std::abs(driveSound(r,&track).reflections[1].delay-close[1].delay)<.2f);
    r.race.phase=RacePhase::racing;
    r.race.entries[0].station=500;
    r.pose.position=track.at(500).point;
    auto remote=driveSound(r,&track).reflections;
    CHECK((remote[2].left>0)==track.spa()); // second garage bank below La Source
    r.camera=Camera::trackside;
    CHECK(!driveSound(r,&track).reflections[0].delay);
    r.camera=Camera::cabin;
    r.inspecting=true;
    CHECK(!driveSound(r,&track).reflections[0].delay);
}

void reflectionDelay() {
    Sound source{3700,.61f,0,0,.42f};
    static Recording dry,early,late,between,filtered;
    dry.take(source);
    source.reflections[0]={501,.29f,0,.44f};
    early.take(source);
    CHECK(early.right==dry.right && early.left!=dry.left);
    CHECK(std::equal(dry.left.begin(),dry.left.begin()+501,early.left.begin()));
    source.reflections[0].delay=502;
    late.take(source);
    source.reflections[0].delay=501.25f;
    between.take(source);
    source.reflections[0].air=.004f;
    filtered.take(source);
    // Undo the output limiter in the steady part of the block. A quarter
    // sample must fall one quarter of the way between integer arrivals.
    auto inverse=[&](float x){return std::atanh(x/source.gain);};
    double error=0,separation=0;
    for(unsigned i=rateHz/2;i<rateHz;++i) {
        auto a=inverse(early.left[i]),b=inverse(late.left[i]);
        error+=square(inverse(between.left[i])-std::lerp(a,b,.25f));
        separation+=square(b-a);
        filtered.left[i]-=dry.left[i];
        between.left[i]-=dry.left[i];
    }
    CHECK(separation>1.e-4 && error<separation*.0001);
    CHECK(energy(filtered.left)<energy(between.left)*.1);
    // A large path change should fade before the new read position takes
    // over. Subtract the direct signal to isolate jumps in the reflection.
    Synth reference,scene;
    std::array<float,256> left{},right{},direct{},other{};
    float peak=0,jump=0,previous=0;
    for(unsigned block=0;block<270;++block) {
        source.reflections={};
        reference.render(direct.data(),other.data(),left.size(),source);
        float delay=block/35%2?5800.f:450.f+6*(block%35);
        source.reflections[0]={delay,.47f,.11f,.33f};
        scene.render(left.data(),right.data(),left.size(),source);
        for(unsigned i=0;i<left.size();++i) {
            float delta=left[i]-direct[i];
            peak=std::max(peak,std::abs(delta));
            jump=std::max(jump,std::abs(delta-previous));
            previous=delta;
        }
    }
    CHECK(peak>.015f && jump<.06f);
    std::printf("Reflection | quarter-sample relative error %.7f | peak %.4f jump %.4f\n",
                std::sqrt(error/separation),peak,jump);
}

void wiperSound() {
    Request r;
    r.camera=Camera::cabin;
    r.car=Car::arco;
    r.pose.rpm=0;
    CHECK(driveSound(r).wiper<0);
    for(auto weather:{Weather::rain,Weather::storm}) {
        r.session.weather=weather;
        float period=1/wiperHz(weather);
        r.time=period*.997f;
        CHECK(driveSound(r).wiper==1);
        r.time=period*(weather==Weather::storm?.25f/1.02f:.25f/1.22f);
        auto wet=driveSound(r);
        CHECK(std::abs(wet.wiper-.25f)<.0001f);
        static Recording active,fixed;
        active.take(wet);
        wet.wiper=-1;
        fixed.take(wet);
        for(unsigned i=0;i<rateHz;++i) active.left[i]-=fixed.left[i];
        CHECK(energy(active.left,1500,6200)>.002 && !energy(active.left));
        Synth a,b;
        std::array<float,800> l{},rr{},direct{},other{};
        auto difference=[&](float phase) {
            wet.wiper=phase;
            a.render(l.data(),rr.data(),l.size(),wet);
            wet.wiper=-1;
            b.render(direct.data(),other.data(),direct.size(),wet);
            double sum=0;
            for(unsigned i=0;i<l.size();++i) sum+=square(l[i]-direct[i]);
            return sum;
        };
        difference(.49999f);
        double turn=difference(.50001f);
        for(int i=0;i<8;++i) difference(.50001f);
        CHECK(turn>.0001 && difference(.50001f)<turn*.001);
        difference(.9999f);
        CHECK(difference(1.f)>.0001);
        r.paused=true;
        CHECK(driveSound(r).wiper<0);
        r.paused=false;
        r.camera=Camera::chase;
        CHECK(driveSound(r).wiper<0);
        r.camera=Camera::cabin;
    }
}

void arrivalDelay() {
    Sound source{0};
    source.car=Car::arco;
    auto& voice=source.traffic[0];
    voice.left=voice.right=.5f;
    voice.road=.6f;
    voice.delay=18;
    static Recording clip;
    clip.take(source);
    auto error=[&](int delay) {
        double diff=0;
        for(unsigned i=rateHz/2;i<rateHz;++i) diff+=square(clip.left[i]-clip.right[i-delay]);
        return diff;
    };
    CHECK(error(18)<.20*error(0) && error(18)<error(17) && error(18)<error(19));
}

Request closeRace() {
    Request race;
    race.car=Car::filo;
    race.pose.rpm=7150;
    race.pose.throttle=.94f;
    race.pose.speed=63;
    race.pose.gear=4;
    race.pose.slip=.76f;
    race.pose.lateral=-5.1f;
    race.pose.yawRate=.51f;
    race.pose.wheels[0].steer=race.pose.wheels[1].steer=.071f;
    race.session.weather=Weather::storm;
    race.race.phase=RacePhase::racing;
    race.race.seconds=12;
    for(auto& wheel:race.pose.wheels) wheel.load=spec(race.car).weight()*.25f;
    for(unsigned i=0;i<rivals;++i) {
        race.race.entries[i+1].model=cars[i%cars.size()];
        auto& pose=race.race.opponents[i];
        pose.position={i%2?-3.f:3.f,6.f*(float(i/2)-1)};
        pose.speed=54+4*i;
        pose.rpm=4200+620*i;
        pose.throttle=.81f;
        pose.slip=.12f;
    }
    return race;
}
Sound closeGrid() {return driveSound(closeRace());}

void windshieldSpray() {
    Request race=closeRace();
    race.camera=Camera::cabin;
    race.race.spray.rate=V2{.30f,.70f};
    auto tone=driveSound(race);
    CHECK(tone.windshield[0]==.30f && tone.windshield[1]==.70f);
    auto dry=[](const Request& req) {
        auto view=driveSound(req);
        CHECK(!view.windshield[0] && !view.windshield[1]);
    };
    for(auto camera:{Camera::chase,Camera::front,Camera::trackside}) {
        auto outside=race;
        outside.camera=camera;
        dry(outside);
    }
    auto idle=race;
    idle.session.weather=Weather::dry;dry(idle);
    idle=race;idle.inspecting=true;dry(idle);
    idle=race;idle.paused=true;dry(idle);
    idle=race;idle.race.phase=RacePhase::none;dry(idle);
    idle=race;idle.race.phase=RacePhase::classified;dry(idle);
    idle=race;idle.race.entries[0].crossing=11;dry(idle);

    // Subtract the same car, opponents and ordinary rain. Wet glass can
    // remain visible after the last new droplet has reached the car.
    static Recording residual,reference;
    auto render=[&](float left,float right,unsigned fps) {
        auto target=tone;
        target.windshield={left,right};
        auto clear=target;
        clear.windshield={};
        Synth a,b;
        unsigned block=fps?rateHz/fps:rateHz;
        for(unsigned i=0;i<rateHz;i+=block) {
            target.brakeTime=clear.brakeTime=float(i)/rateHz;
            a.render(residual.left.data()+i,residual.right.data()+i,block,target);
            b.render(reference.left.data()+i,reference.right.data()+i,block,clear);
        }
        for(unsigned i=0;i<rateHz;++i) {
            residual.left[i]-=reference.left[i];
            residual.right[i]-=reference.right[i];
        }
        // The instant the plume ends, all other signals retain their phase.
        std::array<float,256> x{},y{},l{},r{};
        clear.brakeTime=1;
        a.render(x.data(),y.data(),x.size(),clear);
        b.render(l.data(),r.data(),x.size(),clear);
        CHECK(x==l && y==r);
    };
    render(.30f,0,30);
    double active=energy(residual.left),far=energy(residual.right);
    CHECK(active>8*far && far>0);
    double level=active/energy(reference.left);
    CHECK(level>.0001 && level<.05);
    auto first=residual.left;
    render(.30f,0,120);
    CHECK(first==residual.left);
    render(0,.30f,60);
    CHECK(energy(residual.right)>8*energy(residual.left));
    render(.10f,0,60);
    CHECK(energy(residual.left)<.45*active);
    render(.65f,0,60);
    CHECK(energy(residual.left)>1.5*active);
    render(.30f,.70f,0);
    CHECK(energy(residual.left,0,rateHz/8)>0 && !energy(residual.left,rateHz/8) && !energy(residual.right,rateHz/8));
    render(-1,std::numeric_limits<float>::quiet_NaN(),60);
    CHECK(!energy(residual.left,0) && !energy(residual.right,0));
    std::printf("Windshield spray at 0.30 | %.1f dB relative to the wet grid, %.1f dB to the left\n",
                10*std::log10(level),10*std::log10(active/far));
}

void raceFade() {
    constexpr unsigned span=18000;
    std::array<float,span> l{},r{};
    auto silent=[&]{return std::ranges::all_of(l,[](float v){return v==0;}) && l==r;};
    Request idle;
    idle.car=Car::arco;
    idle.pose.rpm=0;
    Synth stopped;
    stopped.render(l.data(),r.data(),span,driveSound(idle));
    CHECK(silent());
    // A generic mute request must not briefly start the default engine.
    auto garage=stopped;
    garage.render(l.data(),r.data(),span,{.gain=0});
    CHECK(silent());
    for(unsigned signal:{2u,4u}) {
        auto start=idle;
        start.race.phase=signal==4?RacePhase::racing:RacePhase::countdown;
        start.race.seconds=double(signal)-4;
        auto tone=driveSound(start);
        auto playing=stopped;
        // Both tones are near a crest at sample 2,100.
        playing.render(l.data(),r.data(),2100,tone);
        float a{},b{};
        auto reference=playing;
        reference.render(&a,&b,1,tone);
        CHECK(std::abs(a)>.10f);
        start.paused=true;
        for(bool menu:{false,true}) {
            auto fading=playing;
            fading.render(l.data(),r.data(),span,menu?Sound{.gain=0}:driveSound(start));
            CHECK(std::abs(l.front()-a)<.001f && std::abs(r.front()-b)<.001f);
            CHECK(!l.back() && !r.back());
            fading.render(l.data(),r.data(),span,tone);
            if(menu) CHECK(!silent()); // a fresh signal after leaving the session
            else CHECK(silent());      // resume the same light
            auto next=tone;
            next.startCue=signal==4?1:3;
            fading.render(l.data(),r.data(),span,next);
            CHECK(!silent());
        }
    }
    for(auto camera:{Camera::cabin,Camera::chase}) {
        auto race=closeRace();
        race.camera=camera;
        auto live=driveSound(race);
        Synth grid;
        grid.render(l.data(),r.data(),span,live);
        auto unchanged=grid;
        float a{},b{};
        unchanged.render(&a,&b,1,live);
        auto cut=[&](bool fade) {
            auto alt=grid;
            alt.render(l.data(),r.data(),span,driveSound(race));
            CHECK(std::abs(l.front()-a)<.002f && std::abs(r.front()-b)<.002f);
            bool quiet=std::all_of(l.end()-1024,l.end(),[](float v){return v==0;}) &&
                       std::all_of(r.end()-1024,r.end(),[](float v){return v==0;});
            CHECK(quiet==fade);
        };
        race.camera=camera==Camera::cabin?Camera::chase:Camera::cabin;
        cut(false);
        race.camera=camera;
        race.race.entries[0].crossing=11.8;
        cut(true);
        race.race.phase=RacePhase::classified;
        race.paused=true;
        cut(true);
    }
}

void transitions() {
    Synth full,sliced;
    auto target=closeGrid();
    std::array<float,769> l{},r{},a{},b{};
    for(unsigned block=0;block<140;++block) {
        bool switching=block>0 && block%11==0;
        target.car=cars[(block/11)%cars.size()];
        target.cabin=(block/7)%2;
        target.gear=1+(block/5)%4;
        target.gain=(block>=51 && block<=79)?0.f:.57f;
        target.rate=block%3==0?.79f:block%3==1?1.46f:1;
        target.trackside=(block/9)%2;
        target.wiper=wiperPhase(Weather::storm,block*.016f);
        target.tires[1].pickup=block%5?.6f:0.f;
        target.brakeTime=block*.016f;
        target.tires[1].brakes.valve=block%3?.65f:0.f;
        target.brake=.75f;
        target.tires[0].brakes.rotor=.45f;
        target.tires[0].brakes.rotorHz=14;
        target.traffic[0].brakes={.35f,.2f,16};
        target.reflections[0]={830.f+222.f*(block%17),.35f,.11f,.38f};
        float previous=l.back();
        full.render(l.data(),r.data(),unsigned(l.size()),target);
        for(unsigned first=0;first<a.size();first+=113)
            sliced.render(a.data()+first,b.data()+first,std::min(unsigned(a.size())-first,113u),target);
        CHECK(l==a && r==b);
        if(switching) CHECK(std::abs(l.front()-previous)<.012f);
        if(block==79) CHECK(!l.back() && !r.back());
    }
    // A malformed control block cannot poison subsequent frames.
    Sound invalid=target;
    invalid.car=Car(99);
    invalid.rpm=invalid.powerKW=invalid.traffic[3].delay=invalid.tires[1].wheelHz=NAN;
    invalid.reflections[0].delay=invalid.reflections[1].left=invalid.wiper=NAN;
    invalid.slip=invalid.rate=invalid.traffic[4].hz=INFINITY;
    invalid.nose=invalid.impulse=invalid.tires[0].film=NAN;
    invalid.tires[0].front=NAN;
    invalid.tires[1].rear=INFINITY;
    invalid.tires[0].pickup=NAN;
    invalid.tires[1].brakes.valve=invalid.brakeTime=NAN;
    invalid.tires[0].brakes.rotor=invalid.tires[0].brakes.rotorHz=INFINITY;
    invalid.traffic[1].brakes={INFINITY,NAN,INFINITY};
    invalid.shear=invalid.reverseView=INFINITY;
    full.render(l.data(),r.data(),unsigned(l.size()),invalid);
    full.render(l.data(),r.data(),unsigned(l.size()),target);
    for(unsigned i=0;i<l.size();++i) CHECK(std::isfinite(l[i]) && std::isfinite(r[i]));
}

void callbackCost() {
    // Synthetic six-car load. Measure only the control read and DSP, without
    // file I/O or an audio device. Host scheduling makes timings diagnostic.
    constexpr unsigned count=256,blocks=2048;
    std::array<float,count> l{},r{};
    std::array<double,blocks> times{};
    AudioControls controls;
    Synth mix;
    auto target=closeGrid();
    target.reflections={Reflection{1700,.23f,.08f,.41f},Reflection{2450,.06f,.19f,.31f},
                        Reflection{4635,.02f,.07f,.27f}};
    for(auto& v:target.traffic) CHECK(v.hz>0 && v.left>0 && v.right>0);
    double sum=0,dc=0;
    float peak=0;
    for(unsigned i=0;i<blocks;++i) {
        target.cabin=(i/300)%2;
        target.windshield={.32f*target.cabin,.48f*target.cabin};
        target.slip=.48f+.4f*std::sin(i*.023f);
        target.hitRight=i%187==0?.9f:0;
        target.reflections[0].delay=1700+800*std::sin(i*.009f);
        target.wiper=wiperPhase(Weather::storm,float(i*count)/rateHz);
        target.brakeTime=float(i*count)/rateHz;
        for(auto& v:target.traffic) v.brakes={.56f,.20f,15.f};
        target.tires[0].pickup=remainingPickup(1,Weather::storm,(i%300)*.2f);
        controls.publish(target);
        using Clock=std::chrono::steady_clock;
        auto start=Clock::now();
        mix.render(l.data(),r.data(),count,controls.sample());
        times[i]=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
        for(unsigned j=0;j<count;++j) {
            CHECK(std::isfinite(l[j]) && std::isfinite(r[j]));
            peak=std::max({peak,std::abs(l[j]),std::abs(r[j])});
            dc+=l[j]+r[j];
            sum+=square(l[j])+square(r[j]);
        }
    }
    constexpr auto samples=2.*count*blocks;
    double rms=std::sqrt(sum/samples);
    CHECK(peak<=target.gain && peak>.15f && rms<.35 && std::abs(dc/samples)<.008);
    std::sort(times.begin(),times.end());
    std::printf("Wet six-car mix | peak %.4f RMS %.4f DC %.5f | %u frames median %.1f P99 %.1f us (offline)\n",
                peak,rms,dc/samples,count,times[blocks/2],times[blocks*99/100]);
}

void passBySound() {
    Request shot;
    shot.camera=Camera::trackside;
    shot.paused=true;
    shot.clip.turn=1;
    shot.pose.rpm=1000;
    shot.trial.hasGhost=true;
    shot.trial.ghost.rpm=8150;
    CHECK(driveSound(shot).gain==0);
    auto& heard=shot.clip.sound;
    heard.emitted.rpm=3600;
    heard.emitted.throttle=.87f;
    heard.emitted.speed=34.3f;
    heard.seconds=2;
    heard.distance=12;
    constexpr unsigned rate=Synth::sampleRate;
    static std::array<float,rate> l{},r{};
    for(int side:{-1,1}) {
        heard.pan=.91f*side;
        heard.rate=1.f/(1+.1f*side);
        const auto sound=driveSound(shot);
        CHECK(sound.rpm==3600 && sound.trackside && sound.gain>0 && sound.cabin==0);
        CHECK(std::abs(square(sound.left)+square(sound.right)-2.f)<.00001f);
        shot.trial.hasGhost=!shot.trial.hasGhost;
        shot.trial.ghost.rpm=3100;
        AudioControls controls;
        controls.publish(driveSound(shot));
        auto sample=controls.sample();
        CHECK(sample.left==sound.left && sample.right==sound.right && sample.rate==heard.rate);
        CHECK(sample.rpm==sound.rpm && sample.air==sound.air && sample.trackside==sound.trackside);
        Synth engine,blocked;
        engine.render(l.data(),r.data(),rate,sample);
        double energyL=0,energyR=0;
        std::array<float,137> bl{},br{};
        for(unsigned start=0;start<rate;start+=137) {
            auto count=std::min(rate-start,137u);
            blocked.render(bl.data(),br.data(),count,sound);
            for(unsigned i=0;i<count;++i) {
                CHECK(l[start+i]==bl[i] && r[start+i]==br[i]);
                if(start+i>=rate/2) {
                    energyL+=square(bl[i]);
                    energyR+=square(br[i]);
                }
            }
        }
        auto* near=side<0?l.data():r.data();
        double tone=180.*heard.rate;
        double ratio=projection(near,tone)/projection(near,180.);
        std::printf("Pass-by %.2f Hz | energy L %.2f R %.2f | vs unshifted %.1fx\n",
                    tone,energyL,energyR,ratio);
        CHECK(std::isfinite(ratio) && ratio>5.);
        CHECK(side<0 ? energyL>3*energyR : energyR>3*energyL);
        shot.clip.still=true;
        CHECK(driveSound(shot).gain==0);
        engine.render(l.data(),r.data(),rate,driveSound(shot));
        CHECK(std::abs(l.back())<1.e-6f && std::abs(r.back())<1.e-6f);
        shot.clip.still=false;
    }
    const auto close=driveSound(shot);
    heard.distance=120;
    CHECK(driveSound(shot).gain<.15f*close.gain && driveSound(shot).air<close.air);
    shot.camera=Camera::cabin;
    auto car=driveSound(shot);
    CHECK(car.rpm==shot.pose.rpm && car.rate==1 && car.cabin==1 && car.trackside==0);
    shot.muted=true;
    CHECK(driveSound(shot).gain==0);
}

void startTones() {
    Request r;
    r.race.phase=RacePhase::countdown;
    for(unsigned step=1;step<=4;++step) {
        r.race.seconds=double(step)-4;
        if(step==4) r.race.phase=RacePhase::racing;
        AudioControls controls;
        controls.publish(driveSound(r));
        auto active=controls.sample();
        CHECK(active.startCue==step);
        auto silent=active;
        silent.startCue=0;
        Synth tones,reference,sliced;
        constexpr unsigned count=19200;
        static std::array<float,count> l{},right{},left0{},right0{},left1{},right1{};
        tones.render(l.data(),right.data(),count,active);
        reference.render(left0.data(),right0.data(),count,silent);
        for(unsigned i=0;i<count;i+=128) sliced.render(left1.data()+i,right1.data()+i,128,active);
        CHECK(l==left1 && right==right1);
        unsigned crossings=0;
        float previous=0;
        for(unsigned i=0;i<count;++i) {
            auto value=l[i]-left0[i];
            if(previous<=0 && value>0) ++crossings;
            if(i>12400) CHECK(!value && right[i]==right0[i]);
            previous=value;
        }
        CHECK(step==4?(crossings>246 && crossings<258):(crossings>64 && crossings<72));
    }
    r.race.seconds=.5;
    CHECK(!driveSound(r).startCue);
}
void raceSound() {
    Request r;
    r.car=Car::bruma;
    r.race.phase=RacePhase::racing;
    r.race.seconds=8;
    for(auto& bot:r.race.opponents) bot.position={0,200};
    auto& other=r.race.opponents[0];
    other.rpm=4600;
    other.throttle=.96f;
    other.position={-3,0};
    auto atLeft=driveSound(r);
    auto voice=atLeft.traffic[0];
    CHECK(voice.hz==230 && voice.left>3*voice.right && voice.right>0);
    CHECK(voice.delay<0 && voice.air<1);
    r.race.entries[1].model=Car::arco;
    other.powerKW=-95;
    auto rotor=driveSound(r).traffic[0];
    CHECK(rotor.car==Car::arco && std::abs(rotor.hz-4*other.rpm/60)<.001f && rotor.regen>.6f);
    r.race.entries[1].retired=true;
    CHECK(!driveSound(r).traffic[0].hz);
    r.race.entries[1].retired=false;
    r.race.entries[1].model=Car::filo;
    CHECK(std::abs(driveSound(r).traffic[0].hz-voice.hz*8/6)<.001f);
    r.race.entries[1].model=Car::bruma;
    CHECK(!atLeft.traffic[1].hz && !atLeft.traffic[1].left);
    r.camera=Camera::front;
    CHECK(driveSound(r).traffic[0].right==voice.left);
    r.camera=Camera::cabin;
    CHECK(driveSound(r).traffic[0].left<voice.left*.5f);
    r.camera=Camera::chase;
    other.speed=33;
    other.position={0,12};
    CHECK(driveSound(r).traffic[0].hz>voice.hz);
    other.position={0,-12};
    CHECK(driveSound(r).traffic[0].hz<voice.hz);
    r.pose.speed=33;
    CHECK(std::abs(driveSound(r).traffic[0].hz-voice.hz)<.01f);
    r.paused=true;
    CHECK(!driveSound(r).traffic[0].hz);
    r.paused=false;
    r.race.entries[0].crossing=7.8;
    r.race.entries[0].finish=8.8;
    r.race.entries[0].penalty=1;
    CHECK(r.race.pending() && !driveSound(r).gain && !driveSound(r).traffic[0].hz);
    r.race.entries[0]={};
    CHECK(driveSound(r).gain>0);
    r.race.phase=RacePhase::none;
    CHECK(!driveSound(r).traffic[0].hz);
    AudioControls controls;
    controls.publish(atLeft);
    auto signal=controls.sample();
    CHECK(signal.traffic[0].hz==voice.hz && signal.traffic[0].right==voice.right);
    constexpr unsigned rate=Synth::sampleRate;
    static std::array<float,rate> l{},right{},a{},b{};
    Synth cars,alone;
    cars.render(l.data(),right.data(),rate,signal);
    signal.traffic={};
    alone.render(a.data(),b.data(),rate,signal);
    float dl=0,dr=0;
    for(unsigned i=0;i<rate;++i) {
        CHECK(std::isfinite(l[i]) && std::isfinite(right[i]));
        l[i]-=a[i];right[i]-=b[i];
        dl+=square(l[i]);dr+=square(right[i]);
    }
    CHECK(dl>5*dr && dl>1.f);
    CHECK(projection(l.data(),230)>5*projection(l.data(),255));
    std::printf("Race pass-by at 230 Hz | isolated left %.3f, right %.3f\n",dl,dr);
}
void pickupSound() {
    Pose car;
    car.speed=25;
    car.rpm=5900;
    car.powerKW=16;
    for(auto& tire:car.wheels) {
        tire.load=.25f*spec(Car::arco).weight();
        tire.speed=car.speed/Vehicle::radius;
    }
    auto sound=[&](bool cabin=false) {return driveSound(car,cabin,false,Car::arco);};
    auto& wheel=car.wheels[1];
    CHECK(!sound().tires[1].pickup);
    wheel.pickup=1;
    for(auto surface:{Surface::asphalt,Surface::kerb,Surface::runoff,Surface::grass,Surface::gravel}) {
        wheel.surface=surface;
        auto mix=sound();
        CHECK(!mix.tires[0].pickup);
        CHECK((mix.tires[1].pickup>0)==(surface!=Surface::grass && surface!=Surface::gravel));
    }
    wheel.surface=Surface::asphalt;
    const float level=sound().tires[1].pickup;
    wheel.speed*=.5f;
    CHECK(std::abs(sound().tires[1].pickup-.5f*level)<.00001f);
    wheel.speed=0;
    CHECK(!sound().tires[1].pickup); // locked while the chassis moves
    wheel.speed=car.speed/Vehicle::radius;
    car.speed=0;
    CHECK(!sound().tires[1].pickup);
    car.speed=25;
    wheel.load=0;
    CHECK(!sound().tires[1].pickup);
    wheel=car.wheels[0];

    // Keep the rolling texture and every other voice identical. Compare
    // only the left arch with direct stone strikes, then a real decay.
    static Recording reference,clip;
    for(bool cabin:{false,true}) {
        car.wheels[0].pickup=car.wheels[2].pickup=0;
        auto clean=sound(cabin);
        reference.take(clean);
        auto delta=[&](Sound target) {
            clip.take(target);
            for(unsigned i=0;i<rateHz;++i) {
                clip.left[i]-=reference.left[i];
                clip.right[i]-=reference.right[i];
            }
            return energy(clip.left,rateHz/4);
        };
        car.wheels[0].pickup=car.wheels[2].pickup=1;
        auto loaded=sound(cabin);
        auto direct=clean;
        direct.gravelLeft=loaded.tires[0].pickup;
        double gravel=delta(direct),full=delta(loaded);
        CHECK(full>.025*gravel && full<.35*gravel && full>8*energy(clip.right,rateHz/4));
        for(unsigned i=1;i<rateHz;++i) CHECK(std::abs(clip.left[i]-clip.left[i-1])<.16f);
        car.wheels[0].pickup=car.wheels[2].pickup=.5f;
        CHECK(delta(sound(cabin))<.85*full);
        Synth synth;
        constexpr unsigned block=rateHz/60;
        for(unsigned at=0;at<rateHz;at+=block) {
            float retained=remainingPickup(1,Weather::dry,car.speed*at/rateHz);
            car.wheels[0].pickup=car.wheels[2].pickup=retained;
            synth.render(clip.left.data()+at,clip.right.data()+at,block,sound(cabin));
        }
        for(unsigned i=0;i<rateHz;++i) clip.left[i]-=reference.left[i];
        CHECK(energy(clip.left,0,rateHz/4)>.005 && !energy(clip.left,3*rateHz/4));
        std::printf("Wheel arch %s | pickup %.1f dB relative to gravel at 90 km/h\n",
                    cabin?"cabin":"chase",10*std::log10(full/gravel));
    }
}
void roadSound() {
    Pose v;
    v.speed=31;
    for(auto& wheel:v.wheels) wheel.load=.25f*Vehicle::weight;
    Sound clean=driveSound(v,false,false);
    v.wheels[0].surface=Surface::gravel;
    v.wheels[2].surface=Surface::kerb;
    Sound side=driveSound(v,false,false);
    CHECK(side.gravelLeft==.5f && side.gravelRight==0);
    CHECK(side.rollLeft>5*clean.rollLeft && side.rollRight==clean.rollRight);
    // Stones excite the wheel arch. Bound individual steps in an isolated
    // gravel pass while the normal mix below still checks audibility.
    Pose gravel=v;
    gravel.rpm=0;
    gravel.wheels[2].surface=Surface::gravel;
    static Recording stones;
    stones.take(driveSound(gravel,false,false,Car::arco));
    float jump=0;
    for(unsigned i=1;i<rateHz;++i) jump=std::max(jump,std::abs(stones.left[i]-stones.left[i-1]));
    CHECK(jump<.40f);
    v.speed=0;
    CHECK(driveSound(v,false,false).rollLeft==0);
    AudioControls controls;
    for(int mode:{0,1}) {
        Sound changed=mode?clean:side;
        if(mode) changed.hitRight=1;
        controls.publish(changed);
        Synth baseline,contact;
        std::array<float,256> l{},r{},refL{},refR{};
        double diffL=0,diffR=0;
        for(int i=0;i<96;++i) {
            baseline.render(refL.data(),refR.data(),l.size(),clean);
            contact.render(l.data(),r.data(),l.size(),controls.sample());
            for(unsigned j=0;j<l.size();++j) {
                diffL+=square(l[j]-refL[j]);
                diffR+=square(r[j]-refR[j]);
            }
        }
        CHECK(mode ? diffR>4*diffL && diffR>10 : diffL>4*diffR && diffL>10);
        std::printf("Contact %s delta energy L %.3f R %.3f\n",mode?"wall":"gravel",diffL,diffR);
    }
    v.impact=.9f;
    for(float pan:{-1.f,-.02f,0.f,.6f,1.f}) {
        v.impactPan=pan;
        auto level=driveSound(v,false,false);
        CHECK(std::abs(std::hypot(level.hitLeft,level.hitRight)-v.impact)<.00001f);
        CHECK(pan!=0 || level.hitLeft==level.hitRight);
        CHECK((level.hitRight-level.hitLeft)*pan>=0);
    }
}
}
void pitSound() {
    Request req;
    req.race.phase=RacePhase::racing;
    auto& entry=req.race.entries[0];
    entry.inPit=true;
    entry.serviceTotal=12;
    entry.serviceLeft=10.4;
    auto active=driveSound(req);
    CHECK(active.serviceTime>1.59f && active.serviceDuration==12 && !active.ignition);
    Recording clip,quiet;
    Synth activeSynth,idleSynth;
    constexpr unsigned samples=rateHz/60;
    for(unsigned j=0;j<60;++j) {
        auto signal=active;
        signal.serviceTime+=float(j)/60.f;
        signal.brakeTime=signal.serviceTime;
        activeSynth.render(clip.left.data()+j*samples,clip.right.data()+j*samples,samples,signal);
        signal.serviceTime=-1;
        idleSynth.render(quiet.left.data()+j*samples,quiet.right.data()+j*samples,samples,signal);
    }
    CHECK(energy(clip.left)>energy(quiet.left)*1.15);
    double side=0;
    for(unsigned i=0;i<rateHz;++i) {
        CHECK(std::isfinite(clip.left[i]) && std::isfinite(clip.right[i]));
        side+=square(clip.left[i]-clip.right[i]);
    }
    CHECK(side>1);
    req.paused=true;
    CHECK(!driveSound(req).gain);
}
void ceremonySound() {
    Request shot;
    shot.paused=true;
    shot.ceremony=.1f;
    CHECK(!driveSound(shot).ignition && driveSound(shot).gain>0);
    Recording quiet,cheers;
    Synth track;
    constexpr unsigned block=rateHz/60;
    for(unsigned j=0;j<120;++j) {
        shot.ceremony=(j<60?.15f:3.18f)+(j%60)/60.f;
        auto sound=driveSound(shot);
        auto& r=j<60?quiet:cheers;
        track.render(r.left.data()+(j%60)*block,r.right.data()+(j%60)*block,block,sound);
    }
    CHECK(energy(quiet.left)>1 && energy(cheers.left)>2*energy(quiet.left));
    double stereo=0;
    for(unsigned i=0;i<rateHz;++i) {
        CHECK(std::isfinite(cheers.left[i]) && std::abs(cheers.left[i])<.69f);
        CHECK(std::isfinite(cheers.right[i]) && std::abs(cheers.right[i])<.69f);
        stereo+=square(cheers.left[i]-cheers.right[i]);
    }
    CHECK(stereo>1);
    shot.muted=true;
    CHECK(!driveSound(shot).gain);
    quiet.render(track,driveSound(shot));
    CHECK(!energy(quiet.left) && !energy(quiet.right));
    shot.muted=false;shot.ceremony=0;
    CHECK(!driveSound(shot).gain && driveSound(shot).ceremony<0);
}
int main(int argc,char** argv) {
    receiver();
    ceremonySound();
    pitSound();
    coherentControls();
    powertrains();
    surfaceAndDamage();
    brakeContacts();
    wetBraking();
    splitGrip();
    frictionEffort();
    opponentBrakes();
    lateralScrub();
    localImpacts();
    roadside(Track{});
    if(argc>1) {
        Track mount(Circuit::panorama,argv[1]);
        gearChanges(mount);
        roadside(mount);
        roadside(Track(Circuit::spa,argv[1]));
    }
    reflectionDelay();
    wiperSound();
    arrivalDelay();
    transitions();
    windshieldSpray();
    raceFade();
    callbackCost();
    pickupSound();
    roadSound();
    passBySound();
    startTones();
    raceSound();
    constexpr unsigned size=48000;
    static std::array<float,size> left{},right{};
    Synth a, b;
    AudioControls controls;
    controls.publish({3600,.87f,23,.2f,.58f,0});
    auto sound = controls.sample();
    a.render(left.data(),right.data(),size,sound);
    double rms=0,stereo=0, amplitude=0, off=0;
    for(unsigned i=0;i<size;++i) {
        CHECK(std::isfinite(left[i]) && std::abs(left[i])<.59f);
        CHECK(std::isfinite(right[i]) && std::abs(right[i])<.59f);
        rms+=left[i]*left[i];
        stereo+=std::abs(left[i]-right[i]);
        if(i>size/2) {
            amplitude+=left[i]*std::sin(i*180.*6.283185307/size);
            off+=left[i]*std::sin(i*193.*6.283185307/size);
        }
    }
    std::printf("RMS %.4f | 180 Hz projection %.3f vs 193 Hz %.3f\n",std::sqrt(rms/size),amplitude,off);
    CHECK(std::sqrt(rms/size)>.02 && stereo>100 && std::abs(amplitude)>10*std::abs(off));
    std::array<float,256> l{},r{};
    for(unsigned i=0;i<size;i+=256) {
        unsigned n=std::min(256U,size-i);
        b.render(l.data(),r.data(),n,sound);
        for(unsigned j=0;j<n;++j) CHECK(left[i+j]==l[j] && right[i+j]==r[j]);
    }
    sound.gain=0;
    a.render(left.data(),right.data(),size,sound);
    CHECK(std::abs(left.back())<1e-6f);
    Pose vehicle;
    vehicle.rpm=Vehicle::redline;vehicle.speed=78;vehicle.slip=1;vehicle.throttle=1;
    auto exterior=driveSound(vehicle,false,false);
    CHECK(exterior.gain>0 && exterior.ignition==1 && exterior.cabin==0);
    vehicle.torqueCut=true;
    auto interior=driveSound(vehicle,true,false);
    auto silent=driveSound(vehicle,false,true);
    CHECK(interior.ignition==0 && interior.cabin==1 && silent.gain==0);
    // Rapid ignition cuts, cabin transitions and gain changes at maximum load.
    for(int i=0;i<500;++i) {
        Sound next=i%3==0?interior:(i%3==1?exterior:silent);
        controls.publish(next);
        auto params=controls.sample();
        CHECK(params.cabin==next.cabin && params.gain==next.gain && params.ignition==next.ignition);
        a.render(l.data(),r.data(),l.size(),params);
        for(unsigned j=0;j<l.size();++j)
            CHECK(std::isfinite(l[j]) && std::isfinite(r[j]) && std::max(std::abs(l[j]),std::abs(r[j]))<=.58f);
    }
    a.render(left.data(),right.data(),size,silent);
    CHECK(std::abs(left.back())<1e-6f && std::abs(right.back())<1e-6f);
}
