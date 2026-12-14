#pragma once
#include "sim/Cars.hpp"
#include <atomic>
#include <array>
#include <cstdint>

namespace autodromo {
inline constexpr unsigned trafficVoices=5;
// Precompute listener-space gains and firing frequency on the game thread.
struct EngineVoice {
    float hz{},load{},left{},right{};
};
struct Sound {
    float rpm{940}, throttle{}, speed{}, slip{}, gain{.65f}, cabin{}, ignition{1};
    float rollLeft{},rollRight{},gravelLeft{},gravelRight{},hitLeft{},hitRight{};
    float rate{1},trackside{},left{1},right{1},air{1};
    Car car{Car::bruma};
    std::array<EngineVoice,trafficVoices> traffic{};
    unsigned startCue{};
};
struct AudioControls {
    static_assert(std::atomic<float>::is_always_lock_free);
    std::atomic<float> rpm{940}, throttle{}, speed{}, slip{}, gain{0}, cabin{}, ignition{1};
    std::atomic<float> rollLeft{},rollRight{},gravelLeft{},gravelRight{},hitLeft{},hitRight{};
    std::atomic<float> rate{1},trackside{},left{1},right{1},air{1};
    std::atomic<Car> car{Car::bruma};
    struct Channel {std::atomic<float> hz{},load{},left{},right{};};
    std::array<Channel,trafficVoices> traffic{};
    std::atomic<unsigned> startCue{};
    void publish(Sound s) noexcept;
    Sound sample() const noexcept;
};

class Synth {
public:
    static constexpr unsigned sampleRate = 48000;
    void render(float* left, float* right, unsigned count, Sound target) noexcept;
private:
    struct Pipe {
        std::array<float, 512> delay{};
        unsigned cursor{};
        float previous{};
        float process(float in, unsigned length, float feedback) noexcept;
    } exhaustL_, exhaustR_, intake_;
    struct Bank {
        float energy{},pressure{},slow{},dc{};
        float pulse(float turbulence) noexcept;
    } banks_[2];
    struct Resonance {
        float low{},band{};
        float filter(float pressure,float frequency,float damping) noexcept;
    } body_, intakeFormant_, throat_, tail_, valve_, rubber_;
    struct Contact {
        Resonance hub,arch,panel;
        float grit{};
        float process(float noise,float shot,float rolling,float gravel,float hit) noexcept;
    } contactL_,contactR_;
    struct Pair { float left{},right{}; };
    struct PassBy {
        Bank header;
        Resonance pipe,tail;
        EngineVoice signal;
        float cycle{};
        unsigned pulse{};
        float run(EngineVoice target,float air,unsigned id) noexcept;
    };
    std::array<PassBy,trafficVoices> nearby_{};
    unsigned cueStep_{},cueSample_{};
    Pair prior_,next_;
    float fraction_{1},far_{};
    Pair synthesize(const Sound& p) noexcept;
    float random() noexcept;
    float phase_{}, gearbox_{}, windL_{}, windR_{}, cabinL_{}, cabinR_{};
    float drift_{}, tyrePhase_{}, flutter_{}, coast_{}, transients_{};
    int lastCylinder_{-1};
    std::uint32_t seed_{0xa8b75c3du};
    Sound smooth_{940,0,0,0,0,0};
};
}
