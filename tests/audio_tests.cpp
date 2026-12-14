#include "audio/Synth.hpp"
#include "app/DriveSound.hpp"
#include "Check.hpp"
#include <array>
#include <cmath>
#include <algorithm>
using namespace autodromo;
namespace {
double projection(const float* wave,double hz) {
    // Inspect the steady second half of a one-second block, after smoothing.
    constexpr unsigned rate=Synth::sampleRate;
    double real=0,imag=0;
    for(unsigned i=rate/2;i<rate;++i) {
        double phase=i*2*std::numbers::pi*hz/rate;
        real+=wave[i]*std::cos(phase);
        imag+=wave[i]*std::sin(phase);
    }
    return std::hypot(real,imag);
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
int main() {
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
