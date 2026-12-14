#include "Synth.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace autodromo {
void AudioControls::publish(Sound s) noexcept {
    car.store(s.car,std::memory_order_relaxed);
    rpm.store(s.rpm,std::memory_order_relaxed);
    throttle.store(s.throttle,std::memory_order_relaxed);
    speed.store(s.speed,std::memory_order_relaxed);
    slip.store(s.slip,std::memory_order_relaxed);
    gain.store(s.gain,std::memory_order_relaxed);
    cabin.store(s.cabin,std::memory_order_relaxed);
    ignition.store(s.ignition,std::memory_order_relaxed);
    rollLeft.store(s.rollLeft,std::memory_order_relaxed);
    rollRight.store(s.rollRight,std::memory_order_relaxed);
    gravelLeft.store(s.gravelLeft,std::memory_order_relaxed);
    gravelRight.store(s.gravelRight,std::memory_order_relaxed);
    hitLeft.store(s.hitLeft,std::memory_order_relaxed);
    hitRight.store(s.hitRight,std::memory_order_relaxed);
    rate.store(s.rate,std::memory_order_relaxed);
    trackside.store(s.trackside,std::memory_order_relaxed);
    left.store(s.left,std::memory_order_relaxed);
    right.store(s.right,std::memory_order_relaxed);
    air.store(s.air,std::memory_order_relaxed);
    startCue.store(s.startCue,std::memory_order_relaxed);
    for(unsigned i=0;i<trafficVoices;++i) {
        auto& v=s.traffic[i];auto& t=traffic[i];
        t.hz.store(v.hz,std::memory_order_relaxed);
        t.load.store(v.load,std::memory_order_relaxed);
        t.left.store(v.left,std::memory_order_relaxed);
        t.right.store(v.right,std::memory_order_relaxed);
    }
}
Sound AudioControls::sample() const noexcept {
    Sound s{rpm.load(std::memory_order_relaxed),throttle.load(std::memory_order_relaxed),
            speed.load(std::memory_order_relaxed),slip.load(std::memory_order_relaxed),
            gain.load(std::memory_order_relaxed),cabin.load(std::memory_order_relaxed),
            ignition.load(std::memory_order_relaxed),
            rollLeft.load(std::memory_order_relaxed),rollRight.load(std::memory_order_relaxed),
            gravelLeft.load(std::memory_order_relaxed),gravelRight.load(std::memory_order_relaxed),
            hitLeft.load(std::memory_order_relaxed),hitRight.load(std::memory_order_relaxed),
            rate.load(std::memory_order_relaxed),trackside.load(std::memory_order_relaxed),
            left.load(std::memory_order_relaxed),right.load(std::memory_order_relaxed),
            air.load(std::memory_order_relaxed),car.load(std::memory_order_relaxed)};
    for(unsigned i=0;i<trafficVoices;++i) {
        auto& t=traffic[i];
        s.traffic[i]={t.hz.load(std::memory_order_relaxed),t.load.load(std::memory_order_relaxed),
                      t.left.load(std::memory_order_relaxed),t.right.load(std::memory_order_relaxed)};
    }
    s.startCue=startCue.load(std::memory_order_relaxed);
    return s;
}
float Synth::random() noexcept {
    seed_ ^= seed_<<13; seed_ ^= seed_>>17; seed_ ^= seed_<<5;
    return float(seed_>>8)*(2.f/16777216.f)-1.f;
}
float Synth::Pipe::process(float in, unsigned length, float feedback) noexcept {
    float delayed = delay[cursor];
    previous += .52f*(delayed-previous);
    delay[cursor] = in + previous*feedback;
    if (++cursor>=length) cursor=0;
    return previous;
}

float Synth::Bank::pulse(float turbulence) noexcept {
    // A pressure front, followed by expansion and a slower low-pressure tail.
    energy*=.977f;
    pressure+=.20f*(energy-pressure);
    slow+=.008f*(pressure-slow);
    float signal=pressure*(1.f+.21f*turbulence)-slow*.88f;
    dc+=.0024f*(signal-dc);
    return signal-dc;
}
float Synth::Resonance::filter(float pressure,float frequency,float damping) noexcept {
    // State variable bandpass with frequency expressed as 2 sin(pi f / fs).
    low+=frequency*band;
    band+=frequency*(pressure-low-damping*band);
    return band*damping;
}

float Synth::Contact::process(float noise,float shot,float rolling,float gravel,float hit) noexcept {
    // A continuous hub rumble, sparse stone impulses inside the arch and
    // a lower chassis resonance excited by barrier contacts.
    grit*=.986f;
    if(shot>1.f-.011f*gravel) grit+=.58f+.39f*noise;
    float low=hub.filter(noise*(rolling+hit*3.4f),.021f,.87f);
    float high=arch.filter(noise*grit,.263f,.53f);
    float thump=panel.filter(hit*noise,.0098f,.38f);
    return low*1.15f+high*.83f+noise*(.062f*rolling+.24f*grit+.157f*hit)+4.8f*thump;
}

Synth::Pair Synth::synthesize(const Sound& p) noexcept {
    constexpr float tau = 2*std::numbers::pi_v<float>;
    constexpr float step = tau/sampleRate;
    float n=random(), n2=random();
    drift_ += .0014f*(n-drift_);
    const auto& design=spec(p.car);
    float load=.39f+.56f*p.throttle+.11f*p.rpm/design.redline;
    // One four-stroke cycle per two crank turns. Alternate exhaust banks.
    phase_ += step*(p.rpm/120.f)*(1.f+.08f*drift_+flutter_);
    if (phase_>=tau) phase_-=tau;
    int cylinder=std::min(int(design.cylinders)-1,int(phase_*(design.cylinders/tau)));
    coast_+=.00032f*(p.throttle*p.ignition-coast_);
    if(cylinder!=lastCylinder_) {
        constexpr float balance[]={1.f,.94f,1.06f,.9f,.97f,1.02f,.93f,1.08f};
        // The cross-plane V8 fires unevenly within each separate header.
        constexpr unsigned v8Bank[]{0,1,0,0,1,0,1,1};
        auto& bank=banks_[p.car==Car::filo?v8Bank[cylinder]:unsigned(cylinder&1)];
        flutter_=random()*(.0021f+.011f*(1-p.throttle));
        bank.energy+=load*(.13f+.87f*p.ignition)*balance[cylinder]*(1+.11f*n);
        float lift=std::max(0.f,coast_-p.throttle*p.ignition);
        if(random()<lift-1.f) transients_+=.61f*lift;
        lastCylinder_=cylinder;
    }
    transients_*=.996f;
    float pressureL=banks_[0].pulse(n),pressureR=banks_[1].pulse(n2);
    float pulse=pressureL+pressureR;
    bool four=p.car==Car::cala,eight=p.car==Car::filo;
    float induction=intake_.process(pulse+.22f*n*p.throttle,four?97:eight?135:117,-.52f);
    float l=exhaustL_.process(pressureL+.26f*pressureR+.09f*transients_*n,four?304:eight?223:269,.59f);
    float r=exhaustR_.process(pressureR+.24f*pressureL+.09f*transients_*n2,four?327:eight?245:301,.56f);
    float body=body_.filter(l+r,four?.029f:eight?.018f:.024f,.48f);
    float intake=intakeFormant_.filter(induction,.065f,.43f);
    float throat=throat_.filter(pulse,.109f,.49f);
    float tail=tail_.filter(l+r,.183f,.37f);
    float valves=valve_.filter(pulse+.04f*n,.358f,.56f);
    float airflow = std::min(1.f,std::abs(p.speed)*.016f);
    windL_ += .095f*(n-windL_); windR_ += .095f*(n2-windR_);
    gearbox_ += step*(145.f+std::abs(p.speed)*24.f);
    if(gearbox_>=tau) gearbox_-=tau;
    tyrePhase_ += step*(860.f+65.f*n+105.f*p.slip);
    if(tyrePhase_>=tau) tyrePhase_-=tau;
    float scrub=(.16f*std::sin(tyrePhase_)+.82f*rubber_.filter(n2,.124f,.44f))*p.slip*p.slip;
    float common=.48f*pulse+.87f*body+.68f*throat+.47f*tail+.25f*valves
                +.82f*p.throttle*intake+.065f*load*std::sin(phase_*design.cylinders)
                +transients_*n*.34f+scrub+.042f*std::sin(gearbox_)*airflow;
    float roadL=contactL_.process(random(),n,p.rollLeft,p.gravelLeft,p.hitLeft);
    float roadR=contactR_.process(random(),n2,p.rollRight,p.gravelRight,p.hitRight);
    float a=common+.68f*l+.22f*r+.57f*airflow*windL_+roadL+.23f*roadR;
    float b=common+.68f*r+.22f*l+.57f*airflow*windR_+roadR+.23f*roadL;
    cabinL_+=.104f*(a-cabinL_); cabinR_+=.104f*(b-cabinR_);
    float internal=.25f*intake*p.throttle+.038f*airflow*std::sin(gearbox_);
    float left=std::lerp(a,cabinL_*.72f+internal,p.cabin);
    float right=std::lerp(b,cabinR_*.72f+internal,p.cabin);
    far_+=p.air*(.5f*(a+b)-far_);
    return {std::lerp(left,far_*p.left,p.trackside),std::lerp(right,far_*p.right,p.trackside)};
}

float Synth::PassBy::run(EngineVoice target,float air,unsigned id) noexcept {
    if(target.hz<=0 && signal.left+signal.right<.00001f) {
        signal={};
        return 0;
    }
    if(!signal.hz) {
        signal.hz=target.hz;
        cycle=.19f*id;
    }
    if(target.hz>0) signal.hz+=.0021f*(target.hz-signal.hz);
    signal.load+=.0024f*(target.load-signal.load);
    signal.left+=.0013f*(target.left-signal.left);
    signal.right+=.0013f*(target.right-signal.right);
    cycle+=signal.hz/sampleRate;
    if(cycle>=1.f) {
        cycle-=1.f;
        constexpr float strength[]{1.f,.91f,1.06f,.95f,.92f,1.04f};
        header.energy+=signal.load*strength[(pulse++ + id)%6];
    }
    auto pressure=header.pulse(air);
    return .51f*pressure+.79f*pipe.filter(pressure,.027f,.57f)+.55f*tail.filter(pressure,.092f,.62f);
}

void Synth::render(float* left, float* right, unsigned count, Sound target) noexcept {
    const float rate=std::clamp(target.rate,.70f,1.5f);
    auto& p = smooth_;
    p.car=target.car;
    if(target.startCue!=cueStep_) {
        cueStep_=target.startCue;
        cueSample_=0;
    }
    const float cueLength=cueStep_==4?.255f:.109f;
    for (unsigned i=0;i<count;++i) {
        // Dezipper control changes, even if the render loop is late.
        p.rpm += .0016f*(target.rpm-p.rpm);
        p.throttle += .001f*(target.throttle-p.throttle);
        p.speed += .001f*(target.speed-p.speed);
        p.slip += .0008f*(target.slip-p.slip);
        p.gain += .001f*(target.gain-p.gain);
        p.cabin += .001f*(target.cabin-p.cabin);
        p.ignition += .005f*(target.ignition-p.ignition);
        p.rollLeft+=.0014f*(target.rollLeft-p.rollLeft);
        p.rollRight+=.0014f*(target.rollRight-p.rollRight);
        p.gravelLeft+=.001f*(target.gravelLeft-p.gravelLeft);
        p.gravelRight+=.001f*(target.gravelRight-p.gravelRight);
        p.hitLeft+=.012f*(target.hitLeft-p.hitLeft);
        p.hitRight+=.012f*(target.hitRight-p.hitRight);
        p.trackside+=.0015f*(target.trackside-p.trackside);
        p.rate+=.0022f*(rate-p.rate);
        p.left+=.0015f*(target.left-p.left);
        p.right+=.0015f*(target.right-p.right);
        p.air+=.0015f*(target.air-p.air);
        // Advance the complete engine, transmission and contact signals on
        // the emission clock. Doppler never changes the recorded engine RPM.
        // At most two source samples per output sample. The interpolation
        // state persists across calls regardless of Core Audio buffer size.
        while(fraction_>=1.f) {
            prior_=next_;
            next_=synthesize(p);
            fraction_-=1.f;
        }
        Pair rivals{};
        if(cueStep_ && cueSample_<unsigned(cueLength*sampleRate)) {
            float t=float(cueSample_++)/sampleRate;
            float envelope=std::min({1.f,180.f*t,28.f*(cueLength-t)});
            float phase=2.f*std::numbers::pi_v<float>*(cueStep_==4?988.f:622.f)*t;
            float signal=envelope*(.277f*std::sin(phase)+.038f*std::sin(2*phase));
            rivals={signal,signal};
        }
        for(unsigned id=0;id<trafficVoices;++id) {
            auto& engine=nearby_[id];
            float mono=engine.run(target.traffic[id],windL_+windR_,id);
            rivals.left+=mono*engine.signal.left;
            rivals.right+=mono*engine.signal.right;
        }
        left[i]=p.gain*std::tanh(.91f*(std::lerp(prior_.left,next_.left,fraction_)+rivals.left));
        right[i]=p.gain*std::tanh(.91f*(std::lerp(prior_.right,next_.right,fraction_)+rivals.right));
        if(rate==1 && std::abs(1.f-p.rate)<.00004f) {
            p.rate=1;
            // Ease back to an integer read head after leaving a replay. A
            // permanent fractional phase would soften the live stereo mix.
            if(!target.trackside)
                fraction_=fraction_<.0001f?0.f:fraction_*.997f;
        }
        fraction_+=p.rate;
    }
}
}
