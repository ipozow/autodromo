#pragma once
#include "sim/Cars.hpp"
#include "sim/Radio.hpp"
#include <atomic>
#include <array>
#include <cstdint>

namespace autodromo {
inline constexpr unsigned trafficVoices=5;
struct BrakeVoice {
    float valve{},rotor{},rotorHz{}; // ABS actuation and sliding against a hot disc
};
// The display thread projects vehicle state into the listener's frame.
struct EngineVoice {
    float hz{},load{},left{},right{};
    Car car{Car::bruma};
    float air{1},delay{},road{},regen{};
    BrakeVoice brakes{};
};
struct TireVoice {
    float spray{},kerb{},flat{},wheelHz{},film{}; // load-weighted local water coverage
    float front{},rear{}; // lateral scrub on the loaded patches of this side
    float pickup{}; // loose material being shed on pavement
    BrakeVoice brakes{};
};
struct Reflection {
    float delay{},left{},right{},air{}; // samples, stereo gains and low-pass coefficient
};
using Reflections=std::array<Reflection,3>; // roadside left, right, garage frontage
inline constexpr unsigned reflectionSamples=8192;
struct Sound {
    float rpm{940}, throttle{}, speed{}, slip{}, gain{.65f}, cabin{}, ignition{1};
    float rollLeft{},rollRight{},gravelLeft{},gravelRight{},hitLeft{},hitRight{};
    float rate{1},trackside{},left{1},right{1},air{1};
    Car car{Car::bruma};
    std::array<EngineVoice,trafficVoices> traffic{};
    unsigned startCue{};
    RadioNote radio{};
    int gear{1};
    float wet{},powerKW{},brake{},driveDamage{},slipPan{},windPan{};
    std::array<TireVoice,2> tires{};
    Reflections reflections{};
    float wiper{-1}; // cycle phase, negative outside a wet cabin
    float impulse{},shear{},nose{}; // normal severity, tangential motion, rear (-1) to nose (+1)
    float reverseView{}; // camera ahead of the car facing the driver
    float brakeTime{}; // simulation or replay seconds at the source
    float precipitation{-1}; // negative reuses the road film for fixed weather
    float serviceTime{-1},serviceDuration{};
    float ceremony{-1};
    std::array<float,2> windshield{}; // left and right incident spray
};

// One display-thread producer, one Core Audio consumer. The third slot holds
// the latest complete snapshot. Neither side can touch the other's live slot.
class AudioControls {
public:
    void publish(const Sound& sound) noexcept;
    Sound sample() const noexcept;
private:
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    static constexpr unsigned fresh=4;
    std::array<Sound,3> slots_{Sound{.gain=0},Sound{},Sound{}};
    mutable std::atomic<unsigned> ready_{1};
    unsigned write_{2};
    mutable unsigned read_{};
};

class Synth {
public:
    static constexpr unsigned sampleRate=48000;
    void render(float* left,float* right,unsigned count,Sound target) noexcept;
private:
    struct Pair {float left{},right{};};
    struct Receiver {
        RadioNote note{};
        unsigned cursor{},seed{0xcf2d416bu};
        float band{};
        Pair run() noexcept;
    } receiver_;
    struct Pipe {
        std::array<float,512> delay{};
        unsigned cursor{};
        float previous{};
        float process(float in,unsigned length,float feedback) noexcept;
    };
    struct Bank {
        float energy{},pressure{},slow{},dc{};
        float pulse(float turbulence) noexcept;
    };
    struct Resonance {
        float low{},band{};
        float filter(float pressure,float frequency,float damping) noexcept;
    };
    struct Echoes {
        struct Tap {
            Reflection state{};
            float filtered{},bass{};
        };
        std::array<Tap,Reflections{}.size()> taps{};
        std::array<float,reflectionSamples> history{};
        unsigned cursor{},stored{};
        Pair interior{},bass{};
        Pair run(float source,const Reflections& target) noexcept;
        Pair cockpit(float blend) noexcept;
        void clear() noexcept {taps={};interior=bass={};cursor=stored=0;}
    } echoes_;
    struct Wipers {
        Resonance left,right,hinge;
        float phase{-1},desired{},speed{},turn{};
        unsigned hold{};
        void update(float next) noexcept;
        Pair run(float a,float b) noexcept;
    } wipers_;
    struct Glass {
        Resonance pane,mist;
        float level{},burst{};
        float process(float flux,float noise,float mass) noexcept;
    };
    std::array<Glass,2> glass_{};
    std::uint32_t spraySeed_{0xc3a68827u};
    struct Bay {
        Resonance socket,body,valve;
        std::uint32_t seed{0x80f328d7u};
        float phase{},hammer{};
        float sample(float t,float duration,float spread) noexcept;
    } tools_[2];
    double serviceClock_{-1};
    struct Motor {
        Pipe exhaustL,exhaustR,intake;
        std::array<Bank,2> banks{};
        std::array<float,2> filling{};
        std::array<std::array<float,128>,2> arrivals{};
        unsigned cursor{};
        Resonance body,formant,throat,tail,valve,clutch,rocker,grainL,grainR,growl;
        Resonance chargeL,chargeR,plenum,blade;
        float phase{},gearbox{},drift{},flutter{},coast{},transients{},shift{},downshift{};
        float flow{},pumping{},selector{},reverse{};
        int lastCylinder{-1};
    } motor_;
    struct Brakes {
        Resonance hydraulic,caliper,disc,pad;
        float stroke{},runout{},lastPulse{-1};
        unsigned nextPulse{};
        float process(const BrakeVoice& input,float seconds,float cabin,float noise,float shot,float rain) noexcept;
    };
    struct Contact {
        Resonance hub,arch,panel,glass,roof,carcass;
        Resonance rail,fold,splash,bulkhead,frontPatch,rearPatch,liner;
        Brakes brakes;
        float grit{},lastHit{},crush{},debris{},droplet{},mist{};
        float scuff{},buckle{},crack{},tint{},stones{};
        float jolt{},body{},grain{};
        float tread{},flat{},rumble{},sidewall{};
        float process(const Sound& p,unsigned side,float noise,float shot,float rain) noexcept;
    } contactL_,contactR_;
    struct PassBy {
        Bank header;
        Resonance pipe,tail;
        Brakes brakes;
        EngineVoice signal;
        std::array<float,32> head{};
        float cycle{},filtered{},shadow{};
        unsigned pulse{},cursor{};
        Pair run(const EngineVoice& target,float noise,unsigned id,float seconds,bool advancing) noexcept;
    };
    std::array<PassBy,trafficVoices> nearby_{};
    unsigned cueStep_{},cueSample_{};
    unsigned motionHold_{sampleRate/8};
    struct Audience {
        Resonance palm,snap,call,voices,chant,air,thump,cup;
        std::array<unsigned,6> next{};
        float strike{};
        float claps{},slow{},flutter{},breath{},foil{},phase{};
        std::uint32_t seed{};
        float sample(float t,unsigned side) noexcept;
    };
    std::array<Audience,2> stands_{};
    double salute_{-1};
    float crowdMix_{};
    Pair prior_,next_,held_,last_;
    float fraction_{1},far_{},transition_{1};
    Pair combustion(const Sound& p,float n,float n2,float& internal) noexcept;
    Pair electric(const Sound& p,float noise,float noise2,float& internal) noexcept;
    Pair synthesize(const Sound& p) noexcept;
    float random() noexcept;
    Resonance rubber_,scrape_;
    float windL_{},windR_{},buffet_{},cabinL_{},cabinR_{},tyrePhase_{},wander_{};
    std::uint32_t seed_{0xa8b75c3du};
    Sound smooth_{.gain=0};
    bool started_{};
};
}
