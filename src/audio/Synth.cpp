#include "Synth.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace autodromo {
void AudioControls::publish(const Sound& sound) noexcept {
    slots_[write_]=sound;
    write_=ready_.exchange(write_|fresh,std::memory_order_acq_rel)&~fresh;
}
Sound AudioControls::sample() const noexcept {
    if(ready_.load(std::memory_order_acquire)&fresh)
        read_=ready_.exchange(read_,std::memory_order_acq_rel)&~fresh;
    return slots_[read_];
}

namespace {
constexpr float tau=2*std::numbers::pi_v<float>;
constexpr float step=tau/Synth::sampleRate;
float nextNoise(std::uint32_t& state) noexcept {
    state ^= state<<13; state ^= state>>17; state ^= state<<5;
    return float(state>>8)*(2.f/16777216.f)-1.f;
}
float unit(float x) {return std::clamp(x,0.f,1.f);}
float bounded(float x,float low=0,float high=1) {
    return std::isfinite(x)?std::clamp(x,low,high):0.f;
}
void constrain(BrakeVoice& b) {
    b.valve=bounded(b.valve,0,1.6f);
    b.rotorHz=bounded(b.rotorHz,0,160);
    b.rotor=b.rotorHz?bounded(b.rotor,0,1.6f):0.f;
}
void approach(BrakeVoice& voice,const BrakeVoice& target,bool advancing) {
    voice.valve=advancing?target.valve:0;
    voice.rotorHz=advancing?target.rotorHz:0;
    voice.rotor+=.0015f*((advancing?target.rotor:0)-voice.rotor);
}
// Validate one control snapshot per callback. Invalid inputs must never
// poison an integrator or reach a delay-line index.
void constrain(Sound& p) {
    if(!std::isfinite(p.serviceDuration) || p.serviceDuration<1 || p.serviceDuration>120 ||
       !(p.serviceTime>=0 && p.serviceTime<=p.serviceDuration)) p.serviceTime=-1;
    if(unsigned(p.car)>=cars.size()) p.car=Car::bruma;
    p.rpm=bounded(p.rpm,0,spec(p.car).electric()?20000:9000);
    p.speed=bounded(p.speed,-150,150);
    p.gain=bounded(p.gain,0,.95f);
    if(!(p.ceremony>=0 && p.ceremony<=11.f)) p.ceremony=-1;
    p.rate=bounded(p.rate,.70f,1.5f);
    if(!p.rate) p.rate=1;
    p.throttle=bounded(p.throttle);p.slip=bounded(p.slip);
    p.cabin=bounded(p.cabin);p.ignition=bounded(p.ignition);
    p.rollLeft=bounded(p.rollLeft,0,4);p.rollRight=bounded(p.rollRight,0,4);
    p.gravelLeft=bounded(p.gravelLeft,0,4);p.gravelRight=bounded(p.gravelRight,0,4);
    p.hitLeft=bounded(p.hitLeft);p.hitRight=bounded(p.hitRight);
    p.trackside=bounded(p.trackside);p.air=bounded(p.air);
    p.left=bounded(p.left,0,2);p.right=bounded(p.right,0,2);
    p.wet=bounded(p.wet);p.powerKW=bounded(p.powerKW,-1000,1000);
    p.precipitation=p.precipitation<0?p.wet:bounded(p.precipitation);
    p.brake=bounded(p.brake);p.driveDamage=bounded(p.driveDamage);
    p.slipPan=bounded(p.slipPan,-1,1);
    p.windPan=bounded(p.windPan,-.5f,.5f);
    p.impulse=bounded(p.impulse);
    // Older replays and brushes below the strike threshold carry only
    // the panned transient and the damage recorded on that frame.
    if(!p.impulse && (p.hitLeft || p.hitRight))
        p.impulse=unit((.56f+.44f*p.driveDamage)*std::hypot(p.hitLeft,p.hitRight));
    p.shear=bounded(p.shear);
    p.nose=bounded(p.nose,-1,1);
    p.reverseView=bounded(p.reverseView);
    if(!(p.wiper>=0 && p.wiper<=1 && p.cabin>0 && p.wet>0 && !p.trackside)) p.wiper=-1;
    if(p.cabin>0 && p.wet>0 && !p.trackside && !p.reverseView) {
        for(auto& level:p.windshield) {
            float rate=bounded(level);
            level=rate*(1.25f-.55f*rate);
        }
    } else p.windshield={};
    for(auto& echo:p.reflections) {
        if(!(echo.delay>=1 && echo.delay<=reflectionSamples-2)) echo={};
        echo.left=bounded(echo.left);
        echo.right=bounded(echo.right);
        echo.air=bounded(echo.air);
    }
    for(auto& side:p.tires) {
        side.flat=bounded(side.flat,0,2);
        side.wheelHz=bounded(side.wheelHz,0,160);
        side.spray=bounded(side.spray,0,3);
        side.film=bounded(side.film,0,3);
        side.kerb=bounded(side.kerb,0,3);
        side.front=bounded(side.front,0,1.5f);
        side.rear=bounded(side.rear,0,1.5f);
        side.pickup=p.speed?bounded(side.pickup,0,2):0.f;
        constrain(side.brakes);
        if(std::abs(p.speed)<=2) side.brakes.valve=0;
        if(!p.speed) side.brakes.rotor=0;
    }
    for(auto& v:p.traffic) {
        if(unsigned(v.car)>=cars.size()) v={};
        v.hz=bounded(v.hz,0,2000);
        v.load=bounded(v.load,0,2);
        v.left=bounded(v.left,0,2);v.right=bounded(v.right,0,2);
        v.air=bounded(v.air);v.delay=bounded(v.delay,-28,28);
        v.road=bounded(v.road);v.regen=bounded(v.regen);
        constrain(v.brakes);
    }
}

// Effective waveguide lengths in samples and damped formants, tuned separately
// for the street four, the six and the uneven headers of the cross-plane V8.
struct Tuning {
    unsigned intake,left,right;
    float reflection,crossover,body,induction,throat,tail,cam,level,overrun;
    float grain,rocking,spread;
    std::array<unsigned,8> runners;
};
constexpr std::array tuning{
    Tuning{ 97,304,327,.24f,.34f,.025f,.085f,.143f,.241f,.543f,1.04f,.24f,.225f,.24f,.16f,{58,68,51,62}},
    Tuning{117,269,301,.31f,.23f,.023f,.061f,.105f,.177f,.358f,1.15f,.42f,.132f,.14f,.10f,{44,48,52,42,48,40}},
    Tuning{135,223,245,.28f,.08f,.016f,.046f,.082f,.128f,.285f,1.22f,.72f,.089f,.91f,.23f,{62,47,34,76,40,72,56,37}}
};
static_assert(tuning.size()==unsigned(Car::arco) && tuning.size()+1==cars.size());
}
float Synth::random() noexcept {return nextNoise(seed_);}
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
    float signal=pressure*(1.f+.146f*turbulence)-slow*.88f;
    dc+=.0024f*(signal-dc);
    return signal-dc;
}
float Synth::Resonance::filter(float pressure,float frequency,float damping) noexcept {
    // State variable bandpass with frequency expressed as 2 sin(pi f / fs).
    low+=frequency*band;
    band+=frequency*(pressure-low-damping*band);
    return band*damping;
}

Synth::Pair Synth::Echoes::run(float source,const Reflections& target) noexcept {
    constexpr unsigned mask=reflectionSamples-1;
    static_assert((reflectionSamples&mask)==0);
    history[cursor]=source;
    Pair result{};
    for(unsigned i=0;i<taps.size();++i) {
        auto& tap=taps[i];
        auto& state=tap.state;
        const auto& next=target[i];
        bool present=next.left+next.right>1.e-5f;
        if(state.left+state.right<1.e-5f) {
            if(!present) continue;
            state.delay=next.delay;
            state.air=next.air;
            tap.bass=tap.filtered=0;
        }
        // A reset or a camera cut can change the path by many metres.
        // Fade that tap out before relocating it. Ordinary motion moves
        // the fractional read head smoothly, including between callbacks.
        float travel=next.delay-state.delay;
        bool follow=present && std::abs(travel)<640;
        if(follow) {
            state.delay+=std::clamp(.0013f*travel,-.16f,.16f);
            state.air+=.0013f*(next.air-state.air);
        }
        state.left+=.0019f*((follow?next.left:0)-state.left);
        state.right+=.0019f*((follow?next.right:0)-state.right);
        unsigned lag=unsigned(state.delay);
        float sample=std::lerp(stored>=lag?history[(cursor-lag)&mask]:0.f,
                              stored>lag?history[(cursor-lag-1)&mask]:0.f,state.delay-lag);
        tap.filtered+=state.air*(sample-tap.filtered);
        tap.bass+=.014f*(tap.filtered-tap.bass);
        float pressure=tap.filtered-.64f*tap.bass;
        result.left+=state.left*pressure;
        result.right+=state.right*pressure;
    }
    cursor=(cursor+1)&mask;
    stored=std::min(stored+1,mask);
    return result;
}

Synth::Pair Synth::Echoes::cockpit(float blend) noexcept {
    // Short paths through the cabin reuse the engine history. Unequal
    // lengths to glass, door and bulkhead put the driver off centre.
    if(blend<1.e-5f) {interior=bass={};return {};}
    auto tap=[&](unsigned samples) {
        return stored>samples?history[(cursor-1-samples)&(reflectionSamples-1)]:0.f;
    };
    auto damp=[](float pressure,float& filtered,float& low) {
        filtered+=.24f*(pressure-filtered);
        low+=.019f*(filtered-low);
        return filtered-low;
    };
    return {damp(.124f*tap(94)+.085f*tap(184)+.063f*tap(293),interior.left,bass.left),
            damp(.114f*tap(121)+.087f*tap(159)+.061f*tap(331),interior.right,bass.right)};
}

void Synth::Wipers::update(float next) noexcept {
    if(next==phase) return;
    if(hold && phase>=0 && next>=0) {
        bool reverse=phase<.5f && next>=.5f && next-phase<.35f;
        bool park=phase>=.5f && phase<1 && (next==1 || next<phase-.5f);
        if(reverse || park) turn=reverse?.68f:-1.f;
    }
    phase=next;
    // Derivative of the half-cosine sweep used by the blade geometry.
    desired=phase>0 && phase<1?std::abs(std::sin(tau*phase)):0.f;
    hold=phase>=0?sampleRate/6:0;
}
Synth::Pair Synth::Wipers::run(float a,float b) noexcept {
    // A frozen display frame cannot sustain a scrape or repeat a reversal.
    if(hold) --hold;
    if(!hold && speed<1.e-5f && std::abs(turn)<1.e-5f) return {};
    speed+=.00135f*((hold?desired:0)-speed);
    turn*=.9967f;
    float joint=hinge.filter(turn*(1+.38f*(a+b)),.028f,.47f);
    float slide=.044f+.026f*speed;
    float l=left.filter(a,slide,.52f),r=right.filter(b,slide*1.09f,.58f);
    return {.108f*joint+speed*(.116f*l+.045f*r+.006f*a),
            .106f*joint+speed*(.116f*r+.045f*l+.006f*b)};
}

float Synth::Glass::process(float flux,float noise,float mass) noexcept {
    if(!flux) return 0;
    level+=.0024f*(flux-level);
    // More water brings more impacts. Random drop mass excites a brief
    // lower glass response within the continuous hiss of fine droplets.
    burst*=.992f;
    if(std::abs(noise)>1-.012f*level)
        burst=std::min(.55f,burst+.045f+.125f*mass*mass);
    float drops=pane.filter(burst*(.85f+noise),.125f+.18f*burst,.445f);
    float veil=mist.filter((.154f*level+.22f*burst)*noise,.30f+.13f*level,.67f);
    return .82f*drops+veil;
}

float Synth::Brakes::process(const BrakeVoice& input,float seconds,float cabin,float noise,float shot,float rain) noexcept {
    float out=0;
    // The pressure pump and valves cycle on the source clock. A transient
    // drop in the displayed intervention flag cannot restart a pulse early.
    if(nextPulse) --nextPulse;
    if(!nextPulse && input.valve>.0001f && seconds!=lastPulse) {
        lastPulse=seconds;
        nextPulse=unsigned(sampleRate*(.066f+.007f*noise+.010f*input.valve));
        stroke=input.valve*(.62f+.07f*rain);
    }
    if(stroke>.00001f) {
        stroke*=.9987f;
        float pump=hydraulic.filter(stroke*(noise-.255f),.0205f,.58f);
        float tap=caliper.filter(stroke*(rain+.32f*shot),.083f,.7f);
        out+=(.85f+.54f*cabin)*(1.38f*pump+.58f*tap);
    }
    // A rotating pressure variation excites two damped disc and pad
    // resonances. Their excitation is friction noise, never a fixed tone.
    if(input.rotor>.00001f) {
        runout+=input.rotorHz/sampleRate;
        if(runout>=1) runout-=1;
        float patch=4*runout*(1-runout);
        float force=input.rotor*(.48f+.76f*patch*patch);
        float ring=disc.filter(force*rain,.279f-.010f*input.rotor,.035f);
        float rasp=pad.filter(force*noise,.405f,.18f);
        out+=(1.56f+.78f*cabin)*ring+(.28f+.24f*cabin)*rasp;
    }
    return out;
}

float Synth::Contact::process(const Sound& p,unsigned side,float noise,float shot,float rain) noexcept {
    const auto& tire=p.tires[side];
    const float rolling=side?p.rollRight:p.rollLeft;
    const float gravel=side?p.gravelRight:p.gravelLeft;
    const float hit=side?p.hitRight:p.hitLeft;

    // Only the attack excites the panel and glass. Holding the last pose
    // during a delayed frame cannot turn a crash into continuous static.
    const float onset=std::max(0.f,hit-lastHit);
    lastHit=hit;
    body=0;
    float impact=0;
    if(onset>0 || crush+debris+scuff+buckle>.00001f) {
        // The normal impulse drives the panel and collapsing structure.
        // Tangential speed drives a longer rasp along the contacted side.
        if(onset>0) tint=p.nose;
        crush=std::min(1.4f,.99937f*crush+onset*(.80f+.61f*p.impulse));
        debris=std::min(1.1f,.99976f*debris+onset*unit(.35f*hit+.85f*p.impulse));
        buckle=std::min(1.4f,.99965f*buckle+onset*(.17f+1.35f*p.impulse));
        scuff=std::min(1.f,.99970f*scuff+onset*p.shear*1.72f);
        crack*=.994f;
        if(shot>1.f-.003f*debris) crack+=.42f+.31f*rain;
        float thump=panel.filter(crush*(noise-.21f),.0098f,.38f);
        float fragments=glass.filter((.41f*debris+crack)*(noise+rain),.430f,.30f);
        float bend=fold.filter((buckle+.69f*crack)*(noise-.42f),.031f+.008f*tint,.23f);
        float metal=rail.filter((scuff+.46f*buckle+.42f*crack)*(rain+.48f*noise),.164f-.028f*tint,.20f);
        impact=4.1f*thump+.62f*fragments+2.45f*bend+1.29f*metal+
               noise*(.083f*crush+.042f*debris+.15f*scuff);
        // The frame transmits a short low knock to the occupants. Drive it
        // only above a substantial normal impulse, never from sliding speed.
        jolt=.9987f*jolt+onset*unit(2.f*p.impulse-1.f);
        if(jolt>.00001f)
            body=3.2f*bulkhead.filter((.29f*noise-.79f)*jolt,.0127f+.0018f*tint,.30f);
    }

    // A loose carcass strikes the road once per revolution, including when
    // the wheel speed departs from the car speed under braking or wheelspin.
    tread+=tire.wheelHz/sampleRate;
    flat*=.9952f;
    if(tread>=1) {tread-=1;flat+=tire.flat;}
    // The loose sidewall damps the high-frequency edge of a tread strike.
    sidewall+=.20f*(flat*noise-sidewall);
    float flap=carcass.filter(flat+.90f*sidewall,.018f,.52f)+.29f*sidewall;
    rumble+=std::abs(p.speed)*(2.2f/sampleRate);
    if(rumble>=1) rumble-=1;
    float ribs=tire.kerb>.0001f?.19f*tire.kerb*std::sin(tau*rumble):0.f;
    grit*=.9895f;
    if(shot>1.f-.008f*gravel) grit=std::min(2.3f,grit+.59f+.43f*noise);
    float low=hub.filter(noise*(rolling+crush*3.4f+.57f*grit),.021f,.87f);
    stones+=.24f*(grit*noise-stones);
    float high=arch.filter(.66f*noise*grit+stones,.201f,.48f);
    float road=low*1.40f+high*.85f+noise*(.092f*rolling)+.23f*stones;

    // Small pieces caught in the tread ping the liner without shaking
    // the hub. Density follows the material remaining on this side.
    if(tire.pickup>.00001f || grain>.00001f) {
        grain*=.983f;
        if(shot< -1.f+.0053f*tire.pickup) grain=std::min(.82f,grain+.40f+.24f*rain);
        road+=(1.17f+.50f*p.cabin)*liner.filter(grain*(.76f+.98f*noise),.252f+.105f*grain,.32f);
    }

    road+=brakes.process(tire.brakes,p.brakeTime,p.cabin,noise,shot,rain);

    // A sharper scrub through the front arches and a lower, coarser
    // resonance from the rear. Only the patch carrying load excites it.
    if(tire.front+tire.rear>.00001f) {
        float speed=std::abs(p.speed);
        float front=frontPatch.filter(tire.front*noise,.167f+.00074f*speed,.31f);
        float rear=rearPatch.filter(tire.rear*rain,.077f+.00048f*speed,.34f);
        road+=(1.f-.44f*p.wet)*((1.21f+.71f*p.cabin)*front+(1.75f+.47f*p.cabin)*rear);
    }

    // Rain keeps striking a stationary roof. Tire spray needs both wheel
    // load and motion over a wet, paved surface.
    droplet*=.976f;
    if(rain>1.f-.006f*p.precipitation) droplet+=.27f+.22f*shot;
    mist+=.24f*(rain-mist);
    float drops=roof.filter(droplet*(1+noise),.104f,.33f)*(.75f+1.8f*p.cabin);
    float wash=splash.filter(tire.film*noise,.079f,.75f);
    float water=.026f*p.precipitation*rain+(.092f*tire.spray+.047f*tire.film)*(rain-mist)+.48f*wash+drops;
    return road+impact+1.9f*flap+ribs+water;
}

Synth::Pair Synth::combustion(const Sound& p,float n,float n2,float& internal) noexcept {
    auto& m=motor_;
    const auto& design=spec(p.car);
    const auto& tune=tuning[unsigned(p.car)];
    float spin=p.rpm/design.redline;
    float running=unit(p.rpm/650.f)*(1-.72f*p.driveDamage);
    float load=running*(.34f+.62f*p.throttle+.11f*spin);
    m.drift+=.0014f*(n-m.drift);
    // One four-stroke cycle every two crank turns. Uneven individual bank
    // intervals give the V8 its half-order components before the crossover.
    m.phase+=step*(p.rpm/120.f)*(1+.058f*m.drift+m.flutter);
    if(m.phase>=tau) m.phase-=tau;
    int cylinder=std::min(int(design.cylinders)-1,int(m.phase*(design.cylinders/tau)));
    m.coast+=.00032f*(p.throttle-m.coast);
    // Residual pressure and pumping through the exhaust decay more
    // slowly than the ignition cut. The crank still drives each cylinder.
    m.flow+=(p.ignition-m.flow)*(p.ignition<m.flow?.00033f:.00118f);
    m.pumping=m.pumping<1.e-5f?0.f:m.pumping*.99985f;
    if(cylinder!=m.lastCylinder) {
        constexpr float balance[]{1.f,.94f,1.06f,.90f,.97f,1.02f,.93f,1.08f};
        constexpr unsigned v8Bank[]{0,1,0,0,1,0,1,1};
        unsigned bank=p.car==Car::filo?v8Bank[cylinder]:unsigned(cylinder&1);
        auto& arrival=m.arrivals[bank];
        // A bank keeps some of the previous stroke's charge. Vary pressure
        // and wavefront width per firing without moving the crankshaft.
        auto& fill=m.filling[bank];
        fill+=.24f*(n2-fill);
        float spread=tune.spread*(.66f+.43f*p.throttle);
        float pressure=1.f+spread*(n+.93f*fill);
        float breathing=.89f+.13f*design.torque(p.rpm)/design.peakTorque();
        m.flutter=random()*(.0016f+.009f*(1-p.throttle)+.007f*p.driveDamage);
        float firing=1.f;
        if(n2<.65f*p.driveDamage*p.driveDamage-1.f) firing=.14f;
        // Pulses from different runners don't reach the collector at the
        // same crank angle. Account for their travel and a weaker rarefaction.
        // During a loaded upshift the open throttle keeps drawing air as
        // RPM falls. Use those same moving pulses through the gap in torque.
        float air=.48f*m.pumping*p.throttle*(1-p.ignition);
        float energy=firing*load*(.15f+.39f*p.ignition+.46f*m.flow+air)*balance[cylinder]*pressure*breathing;
        int shift=int(spread*(19.f*n2+8.f*fill));
        unsigned at=m.cursor+unsigned(int(tune.runners[cylinder])+shift);
        arrival[at&127]+=energy;
        arrival[(at+unsigned(28-shift*2))&127]-=(.23f-.44f*spread*n)*energy;
        // A rapid lift at high RPM can fire a short pressure tail into the
        // exhaust. Steady closed-throttle coasting has no repeated pops.
        float lift=unit((m.coast-p.throttle)*1.6f)*unit((spin-.24f)*2.f);
        if(random()<.23f*lift-1.f) m.transients=std::min(1.f,m.transients+tune.overrun*lift);
        m.lastCylinder=cylinder;
    }
    for(unsigned i=0;i<2;++i) {
        m.banks[i].energy+=m.arrivals[i][m.cursor];
        m.arrivals[i][m.cursor]=0;
    }
    m.cursor=(m.cursor+1)&127;
    m.transients*=.9975f;
    float pl=m.banks[0].pulse(n),pr=m.banks[1].pulse(n2);
    // Slow pressure variations are independent between collectors. Bound
    // the modulation so a strong fluctuation cannot invert a firing pulse.
    float fillL=m.chargeL.filter(n,.0045f,.76f);
    float fillR=m.chargeR.filter(n2,.0057f,.72f);
    pl*=std::clamp(1+42.f*tune.spread*fillL,.35f,1.65f);
    pr*=std::clamp(1+42.f*tune.spread*fillR,.35f,1.65f);
    float pulse=pl+pr;
    float induction=m.intake.process(pulse+.33f*n*p.throttle,tune.intake,-.32f);
    float l=m.exhaustL.process(pl+tune.crossover*pr+.6f*m.transients*n,tune.left,tune.reflection);
    float r=m.exhaustR.process(pr+tune.crossover*pl+.6f*m.transients*n2,tune.right,tune.reflection-.03f);
    float body=m.body.filter(l+r,tune.body,.59f);
    float intake=m.formant.filter(induction,tune.induction*(1.f+.13f*p.throttle),.40f);
    float throat=m.throat.filter(pulse,tune.throat,.59f);
    float tail=m.tail.filter(l+r,tune.tail,.52f);
    float valves=m.valve.filter(pulse+.10f*running*n,tune.cam,.56f);
    float order=load*std::sin(m.phase*design.cylinders);
    // The pressure difference between banks shakes the mounting structure.
    // Turbulent flow excites a wider band as the manifold fills under load.
    float rocking=m.rocker.filter(pl-pr,.016f,.58f)*tune.rocking;
    float open=running*(.14f+.40f*spin+.36f*p.throttle)*(.25f+.75f*p.ignition);
    float airL=m.grainL.filter(n*open*(.50f+.85f*pl),tune.grain,.72f);
    float airR=m.grainR.filter(n2*open*(.50f+.85f*pr),tune.grain,.72f);
    float growl=m.growl.filter((n+n2)*open*(.54f+.45f*pulse),.038f,.69f);
    // Intake flow excites a low plenum resonance and a higher one around
    // the throttle blade. Both respond to the current pressure envelope.
    float inlet=m.plenum.filter((n+n2)*(.32f+.97f*std::abs(pulse)),
                                tune.induction*(.25f+.11f*spin),.55f);
    float edge=m.blade.filter(n*(.24f+std::abs(pl))-n2*(.26f+std::abs(pr)),
                              tune.throat*(.6f+.4f*p.throttle),.48f);
    float rush=running*(.32f+.78f*spin)*(.18f+.92f*p.throttle)*(.55f+.45f*p.ignition)*
               tune.spread*(7.1f*inlet+2.5f*edge);

    // The wheel side keeps turning as engine speed falls. Blend into
    // reverse even at a slow crawl instead of stepping the mesh tone.
    m.reverse+=.00155f*((p.gear<0?1.f:0.f)-m.reverse);
    m.gearbox+=step*std::abs(p.speed)*(14.8f+7.2f*m.reverse);
    if(m.gearbox>=tau) m.gearbox-=tau;
    float mesh=std::sin(m.gearbox)*unit(std::abs(p.speed)*.05f)*(.034f+.086f*m.reverse);
    // The casing responds again when torque returns before the pressure
    // has recovered. Closing the throttle suppresses this second knock.
    float engage=1.65f*m.pumping*p.throttle*std::max(0.f,p.ignition-m.flow);
    float shift=m.clutch.filter((m.shift+engage)*(.76f+n)+.47f*m.transients*(.9f+n2),.019f,.38f);
    m.selector+=.009f*(m.shift-m.selector);
    shift+=m.selector*(.16f*n2+.35f*m.downshift*order);
    m.shift*=.9986f;
    float common=.43f*pulse+.45f*body+.64f*throat+.49f*tail+.26f*valves+.57f*p.throttle*intake+
                 .023f*order+.24f*m.transients*n+mesh+.67f*shift+rocking+.89f*growl+.62f*rush;
    internal=.31f*intake*p.throttle+.11f*valves+.49f*shift+.73f*mesh+.52f*growl+.85f*rush;
    return {tune.level*(common+.59f*l+.16f*r+.93f*airL),tune.level*(common+.59f*r+.16f*l+.93f*airR)};
}

Synth::Pair Synth::electric(const Sound& p,float noise,float noise2,float& internal) noexcept {
    // Four pole pairs. All orders lock to the shaft, including during
    // regenerative braking. At 20,000 RPM the 17th order is below 5.7 kHz.
    constexpr auto& ev=spec(Car::arco);
    constexpr float maxPower=ev.peakKW();
    auto& angle=motor_.phase;
    angle+=step*(p.rpm/60.f);
    if(angle>=tau) angle-=tau;
    float drive=unit(std::max(.72f*p.throttle,p.powerKW/maxPower))*p.ignition;
    float regen=unit(-p.powerKW/ev.regenKW);
    // Estimate generator torque from recovered electrical power. As in
    // integrateBattery, 80% of shaft work reaches the pack. Bound the
    // estimate near rest and let the existing shaft gain reach zero.
    float torque=p.powerKW<0?unit((-1000.f*p.powerKW)/
        (.8f*ev.peakTorque()*(tau/60.f)*std::max(760.f,p.rpm))):0.f;
    float gain=unit(p.rpm/760.f)*(1-.67f*p.driveDamage);
    float eccentricity=std::sin(angle);
    float field=std::sin(4*angle+.05f*eccentricity);
    float recovery=std::sin(8*angle-.08f*eccentricity);
    float mesh=std::sin(17*angle+.12f*eccentricity);
    float body=std::sin(2*angle+.085f*recovery);
    float bearing=motor_.formant.filter(noise,.134f,.71f);
    float motor=gain*((.010f+.055f*drive+.023f*regen)*field+
                      (.008f+.023f*drive+.052f*regen)*recovery+
                      (.017f+.041f*drive+.021f*regen+.028f*torque)*body+(.18f*drive+.13f*torque)*bearing);
    float gears=gain*(.007f+.015f*drive+.012f*regen)*(mesh+.30f*noise);
    // Broadband air and bearing noise follow shaft speed and load. The
    // two paths have slightly different resonances on each side.
    float spin=unit(p.rpm/12500.f);
    float flow=gain*(.22f+.78f*spin)*(.10f+.135f*drive+.09f*regen+.13f*torque);
    float a=flow*motor_.grainL.filter(noise*(1+.18f*field),.060f+.070f*spin,.71f);
    float b=flow*motor_.grainR.filter(noise2*(1-.14f*field),.065f+.082f*spin,.65f);
    float mass=gain*unit(std::abs(p.speed)/18.f)*(.14f+.25f*drive+.15f*regen+.31f*torque);
    float chassis=mass*motor_.body.filter((noise+noise2)*(.76f+.24f*body),.010f+.034f*spin,.58f);
    internal=.45f*motor+.27f*gears+.16f*(a+b)+.62f*chassis;
    return {motor+gears+a+.8f*chassis,motor+.72f*gears+b+.8f*chassis};
}

Synth::Pair Synth::synthesize(const Sound& p) noexcept {
    float n=random(),n2=random();
    float internal=0;
    Pair motor=spec(p.car).electric()?electric(p,n,n2,internal):combustion(p,n,n2,internal);
    Pair reflected=echoes_.run(.5f*(motor.left+motor.right),p.reflections);

    float airflow=unit(std::abs(p.speed)*.016f);
    windL_+=.095f*(n-windL_);
    windR_+=.095f*(n2-windR_);
    buffet_+=.00047f*(n-buffet_);
    float wind=airflow*(.51f+.20f*airflow+2.3f*buffet_);
    wander_+=.0036f*(n2-wander_);
    float pitch=704.f+132.f*p.slip+301.f*airflow+540.f*wander_-78.f*p.wet;
    tyrePhase_+=step*(pitch+98.f*n);
    if(tyrePhase_>=tau) tyrePhase_-=tau;
    float squeal=.13f*std::sin(tyrePhase_)+.043f*std::sin(2*tyrePhase_)+
                 .97f*rubber_.filter(n2,step*pitch,.26f);
    float scrape=scrape_.filter(n,.215f,.61f);
    float lateral=unit(.55f*(p.tires[0].front+p.tires[1].front+p.tires[0].rear+p.tires[1].rear));
    float scrub=((1.f-.62f*p.wet)*squeal+.44f*scrape)*p.slip*p.slip*(1-.39f*lateral);
    float brake=.12f*p.brake*airflow*scrape;
    float noiseL=random(),noiseR=random();
    float roadL=contactL_.process(p,0,noiseL,n,random());
    float roadR=contactR_.process(p,1,noiseR,n2,random());
    float a=motor.left+reflected.left+wind*windL_*(1-p.windPan)+roadL+.23f*roadR+scrub*(1-p.slipPan)+brake;
    float b=motor.right+reflected.right+wind*windR_*(1+p.windPan)+roadR+.23f*roadL+scrub*(1+p.slipPan)+brake;
    // Keep the source envelopes on the car when cutting to the rear-facing
    // lens. Reflections and opponents are already in listener coordinates.
    if(p.reverseView>.0001f) {
        float cross=p.reverseView*((b-reflected.right)-(a-reflected.left));
        a+=cross;
        b-=cross;
    }
    cabinL_+=.119f*(a-cabinL_);
    cabinR_+=.119f*(b-cabinR_);
    auto interior=echoes_.cockpit(p.cabin);
    float left=std::lerp(a,cabinL_*.75f+internal+interior.left,p.cabin);
    float right=std::lerp(b,cabinR_*.75f+internal+interior.right,p.cabin);
    left+=p.cabin*(contactL_.body+.29f*contactR_.body);
    right+=p.cabin*(contactR_.body+.29f*contactL_.body);
    auto blades=wipers_.run(noiseL,noiseR);
    float sweep=p.cabin*(.53f+.52f*p.wet);
    left+=blades.left*sweep;
    right+=blades.right*sweep;
    far_+=p.air*(.5f*(a+b)-far_);
    return {std::lerp(left,far_*p.left,p.trackside),std::lerp(right,far_*p.right,p.trackside)};
}

Synth::Pair Synth::PassBy::run(const EngineVoice& target,float noise,unsigned id,float seconds,bool advancing) noexcept {
    bool present=target.hz>0 || target.road>0;
    if(!present && signal.left+signal.right<.00001f) {
        signal.hz=0;
        return {};
    }
    if(present && (signal.left+signal.right<.00001f || signal.car!=target.car)) {
        signal.hz=target.hz;
        signal.car=target.car;
        signal.delay=target.delay;
        cycle=.19f*id;
        brakes={};
        signal.brakes={};
    }
    if(present) {
        signal.hz+=.0021f*(target.hz-signal.hz);
        signal.delay+=.0013f*(target.delay-signal.delay);
        signal.air+=.0013f*(target.air-signal.air);
    }
    signal.load+=.0024f*(target.load-signal.load);
    signal.road+=.0013f*(target.road-signal.road);
    signal.regen+=.0013f*(target.regen-signal.regen);
    signal.left+=.0013f*((present?target.left:0)-signal.left);
    signal.right+=.0013f*((present?target.right:0)-signal.right);
    cycle+=signal.hz/sampleRate;
    bool firing=cycle>=1.f;
    if(firing) cycle-=1.f;
    float source=0;
    if(signal.car==Car::arco) {
        source=unit(signal.hz/48.f)*((.016f+.107f*signal.load)*std::sin(tau*cycle)+
                                      (.011f+.068f*signal.regen)*std::sin(2*tau*cycle));
    } else {
        if(firing) {
            constexpr float strength[]{1.f,.91f,1.06f,.95f,.92f,1.04f,1.07f,.93f};
            header.energy+=signal.load*strength[(pulse++ + id)%spec(signal.car).cylinders];
        }
        auto pressure=header.pulse(noise);
        const auto& tune=tuning[unsigned(signal.car)];
        source=.51f*pressure+.79f*pipe.filter(pressure,tune.body,.57f)+
               .55f*tail.filter(pressure,tune.throat,.62f);
    }
    if(target.brakes.valve || target.brakes.rotor || signal.brakes.rotor>.00001f ||
       brakes.nextPulse || brakes.stroke>.00001f) {
        approach(signal.brakes,target.brakes,advancing);
        // Share the car's filtered point source. Reuse its noise without
        // changing any of the other voices' random sequences.
        float shot=2*std::abs(noise)-1;
        source+=.61f*brakes.process(signal.brakes,seconds,0,noise,shot,2*std::abs(shot)-1);
    }
    // Fractional interaural delay and high-frequency head shadow complement
    // equal-power gains. A stable opponent ID owns this history through passes.
    filtered+=signal.air*(source+noise*signal.road-filtered);
    head[cursor]=filtered;
    float delay=std::abs(signal.delay);
    unsigned lag=unsigned(delay);
    float far=std::lerp(head[(cursor-lag)&31],head[(cursor-lag-1)&31],delay-lag);
    cursor=(cursor+1)&31;
    shadow+=.31f*(far-shadow);
    far=std::lerp(far,shadow,.027f*delay);
    return {signal.left*(signal.delay>0?far:filtered),signal.right*(signal.delay<0?far:filtered)};
}
// Air tools accelerate freely until the nut seats. The hammer then
// ratchets against a resonant socket and the loaded suspension. Each side
// has independent noise and a slightly different time and tool speed.
float Synth::Bay::sample(float t,float duration,float spread) noexcept {
    t-=.056f*spread;
    auto gate=[&](float start,float end,float attack,float release) {
        return unit((t-start)/attack)*unit((end-t)/release);
    };
    float noise=nextNoise(seed);
    float lift=gate(.27f,1.38f,.073f,.19f)+gate(duration-2.05f,duration-1.05f,.042f,.33f);
    float turn=gate(1.60f,2.59f,.095f,.123f)+gate(8.55f,9.56f,.064f,.108f);
    float tight=unit((t-8.65f)*2.24f)+1.f-unit((t-1.59f)*2.26f);
    float rate=turn*(1.f-.67f*tight);
    phase+=step*(182.f+810.f*rate+39.f*spread);
    if(phase>tau) phase-=tau;
    hammer+=(25.f+spread*3.4f+15.f*rate)/sampleRate;
    if(hammer>1) hammer-=1;
    float knock=unit(1.f-hammer*18.f)*(1.f+.3f*noise);
    float contact=gate(4.02f,4.19f,.015f,.12f)+gate(8.09f,8.25f,.012f,.135f);
    float impulse=turn*knock*(.53f+.77f*tight);
    float ring=socket.filter(impulse*noise,.317f,.123f);
    float thud=body.filter(.9f*impulse+contact*noise,.027f,.21f);
    float air=valve.filter(noise*(.18f*lift+.074f*turn),.49f,.42f);
    return .097f*lift*noise+air+.61f*ring+.29f*thud+
            turn*(.061f*std::sin(phase)+.017f*std::sin(phase*3.f)+.041f*noise);
}
// Sparse sharp claps on top of the distant audience. Resonators model
// palm, finger and mouth cavities. All agitation is stochastic and local
// to this effect. No files, locks or allocations on the render thread.
float Synth::Audience::sample(float t,unsigned side) noexcept {
    float x=nextNoise(seed),y=nextNoise(seed),scatter=nextNoise(seed);
    float cheer=unit((t-2.71f)*1.46f)*unit((8.24f-t)*.37f);
    float wave=.58f+.42f*cheer+.13f*std::sin(t*4.6f+side*1.54f);
    float attack=unit(t*5.f)*unit((10.77f-t)*1.82f);
    if(scatter>1.f-(.0023f+.0021f*cheer)) {
        claps=std::min(1.7f,claps+.28f+.79f*y*y);
        slow=.51f+.11f*x;
    }
    claps*=.9966f;
    // Nearby spectators clap at independent rates. Keep the sharp
    // initial pressure transient separate from the room decay.
    for(unsigned i=0;i<next.size();++i) {
        if(next[i]) {--next[i];continue;}
        float jitter=nextNoise(seed);
        next[i]=unsigned((.186f+.032f*i+.045f*jitter-.037f*cheer)*sampleRate);
        if(t>.002f && jitter>-.87f) {
            strike=std::min(1.54f,strike+.56f+.67f*jitter*jitter);
            claps+=.47f*strike;
        }
    }
    strike*=.9906f;
    float hands=palm.filter(x*claps,.134f+.078f*slow,.19f)*.83f+
                snap.filter(y*claps,.46f+.24f*slow,.42f)*.71f+
                cup.filter((x+.71f*y)*strike,.101f+.044f*slow,.083f)*1.96f+.33f*x*strike;
    flutter=.998f*flutter+.002f*scatter;
    breath=.9993f*breath+.0007f*x;
    float noise=.68f*x+.32f*y;
    float human=call.filter(noise,.067f+.076f*breath+.004f*cheer,.17f)*.86f+
                voices.filter(noise,.105f+.01f*cheer+.038f*flutter,.106f)*1.31f+
                chant.filter(y,.173f+.009f*cheer,.14f)*.47f;
    // A short release of compressed air at the two confetti launches.
    float jet=0;
    for(float start:{3.31f,5.89f}) {
        float elapsed=t-start-.027f*side;
        if(elapsed>0 && elapsed<.6f)
            jet+=unit(elapsed*350.f)/(1.f+elapsed*elapsed*130.f);
    }
    foil=.999f*foil+.001f*jet;
    float blast=air.filter(x,.41f,.48f)*(.071f+.65f*foil)+
                thump.filter(scatter*jet,.0164f,.14f)*3.5f;
    // Two distant whistles with independent onset and pitch drift.
    float callTime=t-(side?6.26f:3.48f);
    float whistle=0;
    if(callTime>=0 && callTime<.79f) {
        float position=unit(callTime*2.2f);
        phase+=step*(1650.f+side*370.f+375.f*std::sin(position*2.41f)+560.f*flutter);
        if(phase>tau) phase-=tau;
        whistle=std::sin(phase)*.036f*unit(callTime*11.f)*unit((.79f-callTime)*4.2f);
    }
    return attack*(wave*(.737f*hands+human*(.72f+.57f*cheer))+blast+whistle);
}

// Helmet receiver, independent of the camera's Doppler shift and engine
// clock. Short, spatial chirps distinguish traffic from the start lights.
// A separate random stream keeps engine and tyre noise bit-identical.
Synth::Pair Synth::Receiver::run() noexcept {
    float t=float(cursor++)/sampleRate;
    bool single=note.call==Call::brake || note.positive();
    float second=note.urgent()?.138f:.098f;
    float span=note.call==Call::brake?.094f:note.positive()?.115f:note.urgent()?.112f:.071f;
    float stop=span+(single?0:second);
    if(t>=stop+.02f) {
        note.call=Call::none;
        return {};
    }
    bool tail=!single && t>=second;
    float age=tail?t-second:t;
    float f=note.side()?1180:note.positive()?860:note.urgent()?1370:single?1480:970;
    float slope=note.side()?-2150:note.positive()?3340:note.urgent()?-3860:single?4700:2430;
    float phase=tau*age*(f+.5f*slope*age);
    float open=unit(age*240)*unit((span-age)*62);
    float carrier=.116f*open*(std::sin(phase)+.12f*std::sin(2*phase));
    float air=nextNoise(seed);
    band+=.34f*(air-band);
    float gate=unit(t*500)*unit(1-t*58)+unit((t-stop)*330)*unit(1-(t-stop)*50);
    float signal=carrier+band*(.065f*gate+.009f*open);
    int pan=note.pan();
    return {signal*(1-.72f*pan),signal*(1+.72f*pan)};
}

void Synth::render(float* left, float* right, unsigned count, Sound target) noexcept {
    if(!count) return;
    // Keep an idle garage inexpensive. After the fade reaches silence the
    // source clock can stop, independent of the host's current block size.
    auto silence=[&](unsigned first) {
        std::fill(left+first,left+count,0.f);
        std::fill(right+first,right+count,0.f);
        last_={};
        smooth_.gain=0;
        smooth_.brakeTime=-1;
        serviceClock_=salute_=-1;
        smooth_.ceremony=-1;
        crowdMix_=0;
        receiver_.note.call=Call::none;
        motionHold_=0;
        if(!target.startCue) cueStep_=0;
        echoes_.clear();
        wipers_={};
    };
    if(target.gain==0 && smooth_.gain==0) return silence(0);
    constrain(target);
    if(!target.gain) {
        // Garage and suspend can publish a generic silent snapshot.
        // Fade the current source, never the default idling car.
        auto light=target.startCue;
        target=smooth_;
        target.startCue=light;
        target.gain=0;
    }
    const float rate=target.rate;
    auto& p = smooth_;
    if(p.precipitation<0) p.precipitation=p.wet;
    if(!started_ || target.car!=p.car) {
        if(started_) {
            held_=last_;
            transition_=0;
            motor_={};
            echoes_.clear();
            wipers_={};
            glass_={};
        }
        if(!started_) p.reverseView=target.reverseView;
        started_=true;
        p.car=target.car;
        p.gear=target.gear;
        p.rpm=target.rpm;
        p.ignition=target.ignition;
        p.powerKW=target.powerKW;
    } else if(p.gear!=target.gear) {
        const auto& design=spec(p.car);
        if(!design.electric() && p.gear>0 && target.gear>0) {
            float rotation=unit(std::min(p.speed,target.speed)*.07f);
            motor_.shift=rotation*(.52f+.48f*p.throttle);
            motor_.downshift=target.gear<p.gear?1.f:0.f;
            float loaded=rotation*design.torque(p.rpm)/design.peakTorque();
            // The short V8 cut retains enough pressure from the last
            // firing. Longer shifts expose more of the pumping sound.
            float duration=unit((design.shiftSeconds-spec(Car::filo).shiftSeconds)/.065f);
            motor_.pumping=motor_.downshift?0.f:loaded*duration;
        } else {
            motor_.shift=motor_.pumping=0;
        }
        p.gear=target.gear;
    }
    p.reflections=target.reflections;
    p.impulse=target.impulse;
    p.shear=target.shear;
    p.nose=target.nose;
    // A stalled simulation or replay cannot sustain the brakes or
    // windshield wash. Allow for briefly delayed display updates.
    if(!target.gain || !std::isfinite(target.brakeTime)) motionHold_=0;
    else if(p.brakeTime!=target.brakeTime) {
        if(!motionHold_) glass_={};
        p.brakeTime=target.brakeTime;
        motionHold_=sampleRate/8;
    }
    wipers_.update(target.wiper);
    const bool spray=target.windshield[0] || target.windshield[1];
    for(unsigned side=0;side<2;++side)
        if((!target.windshield[side] || !motionHold_) && glass_[side].level) glass_[side]={};
    // Fade an active tone with the whole mix. Re-entering the same
    // countdown light after a pause must not replay its attack.
    if(target.gain>0 && target.startCue!=cueStep_) {
        cueStep_=target.startCue;
        cueSample_=0;
    }
    if(target.gain>0 && target.radio.serial && target.radio.call!=Call::none &&
       target.radio.serial!=receiver_.note.serial) {
        receiver_.note=target.radio;
        receiver_.cursor=0;
        receiver_.band=0;
    }
    const float cueLength=cueStep_==4?.255f:.109f;
    if(target.serviceTime<0) serviceClock_=-1;
    else if(std::abs(target.serviceTime-serviceClock_)>.15) {
        serviceClock_=target.serviceTime;
        tools_[0]={};
        tools_[1]={};
        tools_[1].seed=0x7f14138bu;
    }
    if(target.gain && target.ceremony>=0 && std::abs(salute_-target.ceremony)>.15) {
        salute_=target.ceremony;
        stands_={};
        stands_[0].seed=0xab6c4951u;
        stands_[1].seed=0x57fa3c8du;
    }
    p.ceremony=target.ceremony;
    for (unsigned i=0;i<count;++i) {
        // Dezipper control changes, even if the render loop is late.
        p.rpm += .0016f*(target.rpm-p.rpm);
        p.throttle += .001f*(target.throttle-p.throttle);
        p.speed += .001f*(target.speed-p.speed);
        p.slip += .0008f*(target.slip-p.slip);
        p.gain += .001f*(target.gain-p.gain);
        if(target.gain==0 && p.gain<1.e-7f) return silence(i);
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
        p.wet+=.00065f*(target.wet-p.wet);
        p.precipitation+=.00065f*(target.precipitation-p.precipitation);
        p.powerKW+=.0018f*(target.powerKW-p.powerKW);
        p.brake+=.0014f*(target.brake-p.brake);
        p.driveDamage+=.002f*(target.driveDamage-p.driveDamage);
        p.slipPan+=.0012f*(target.slipPan-p.slipPan);
        p.windPan+=.00074f*(target.windPan-p.windPan);
        p.reverseView+=.001f*(target.reverseView-p.reverseView);
        if(motionHold_) --motionHold_;
        for(unsigned side=0;side<2;++side) {
            auto& a=p.tires[side];
            auto& b=target.tires[side];
            a.wheelHz+=.0032f*(b.wheelHz-a.wheelHz);
            a.flat+=.00048f*(b.flat-a.flat);
            a.spray+=.0017f*(b.spray-a.spray);
            a.film+=.0017f*(b.film-a.film);
            a.kerb+=.004f*(b.kerb-a.kerb);
            a.front+=.0013f*(b.front-a.front);
            a.rear+=.0013f*(b.rear-a.rear);
            a.pickup+=.002f*(b.pickup-a.pickup);
            approach(a.brakes,b.brakes,motionHold_>0);
        }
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
            auto passing=nearby_[id].run(target.traffic[id],random(),id,p.brakeTime,motionHold_>0);
            rivals.left+=passing.left;
            rivals.right+=passing.right;
        }
        // Keep spray on its own noise stream. Leaving the plume restores
        // the exact engine, traffic and ordinary rainfall signal.
        if(spray && motionHold_) {
            float a=nextNoise(spraySeed_),b=nextNoise(spraySeed_);
            float l=glass_[0].process(target.windshield[0],a,b);
            float r=glass_[1].process(target.windshield[1],b,a);
            float inside=p.cabin*unit(float(motionHold_)/300);
            rivals.left+=inside*(l+.27f*r);
            rivals.right+=inside*(r+.27f*l);
        }
        if(serviceClock_>=0 && motionHold_) {
            float t=float(serviceClock_);
            serviceClock_+=1./sampleRate;
            float a=tools_[0].sample(t,target.serviceDuration,0);
            float b=tools_[1].sample(t,target.serviceDuration,1);
            rivals.left+=a+.24f*b;
            rivals.right+=b+.24f*a;
        }
        if(receiver_.note.call!=Call::none) {
            auto signal=receiver_.run();
            rivals.left+=signal.left;
            rivals.right+=signal.right;
        }
        left[i]=p.gain*std::tanh(.91f*(std::lerp(prior_.left,next_.left,fraction_)+rivals.left));
        right[i]=p.gain*std::tanh(.91f*(std::lerp(prior_.right,next_.right,fraction_)+rivals.right));
        if(salute_>=0) {
            // Separate the applause from the drivetrain. Two independent
            // banks of hand impacts feed a diffuse stereo crowd.
            bool live=p.ceremony>=0;
            crowdMix_=std::clamp(crowdMix_+(live?1.f:-1.f)/960.f,0.f,1.f);
            float t=float(salute_);
            float a=stands_[0].sample(t,0),b=stands_[1].sample(t,1);
            left[i]=std::lerp(left[i],p.gain*std::tanh(a+.265f*b),crowdMix_);
            right[i]=std::lerp(right[i],p.gain*std::tanh(b+.265f*a),crowdMix_);
            salute_+=1./sampleRate;
            if(!live && !crowdMix_) salute_=-1;
        }
        if(transition_<1) {
            transition_+=1.f/128;
            left[i]=std::lerp(held_.left,left[i],transition_);
            right[i]=std::lerp(held_.right,right[i],transition_);
        }
        last_={left[i],right[i]};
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
