#pragma once
#include "Track.hpp"
#include "Suspension.hpp"
#include "core/FixedClock.hpp"
#include <array>

namespace autodromo {
struct Controls {
    float throttle{}, brake{}, steer{}; // signed steer, positive is right
    bool reverse{}, handbrake{};
};
struct Wheel {
    float angle{}, speed{}, load{}, slip{}, compression{}, lift{}, sideForce{};
    float steer{}, slipRatio{}, longitudinalForce{}, lateralForce{};
    Surface surface{};
};
struct Pose {
    V2 position{};
    float heading{}, speed{}, lateral{}, yawRate{};
    float height{}, roadPitch{}, roadRoll{};
    float pitch{}, roll{}, steer{}, heave{};
    float throttle{}, brake{}, rpm{940}, slip{}, longitudinalG{}, lateralG{};
    float impact{}, impactPan{}; // short wall contact envelope and car-relative direction
    int gear{1};
    bool torqueCut{};
    std::array<Wheel,4> wheels{};
    float kmh() const { return std::abs(speed) * 3.6f; }
};
Pose interpolate(const Pose& a, const Pose& b, float f);

class Vehicle {
public:
    static constexpr float front = 1.29f, rear = 1.39f, halfAxle = .814f, radius = .344f;
    static constexpr float mass = 1325, redline = 8150, wheelInertia = 1.62f;
    static constexpr float weight=mass*9.80665f;
    static constexpr V2 wheelOffset(int i) {
        return {(i%2 == 0 ? -halfAxle : halfAxle), i<2 ? front : -rear};
    }
    explicit Vehicle(const Track& track) : track_(track) { reset(); }
    void reset(float s = -43.f, float offset = 0.f);
    void step(Controls inputs);
    const Pose& state() const { return p_; }
    const Pose& previous() const { return last_; }
    const Contact& contact() const { return contact_; }
    Pose sample(float f) const { return interpolate(last_, p_, f); }
    // Only for automated drive validation and repeatable benchmark input.
    Controls benchmarkInput(float pace=1.f,float line=0.f) const;
private:
    void groundFrame();
    const Track& track_;
    Pose p_, last_;
    Contact contact_{};
    Suspension ride_{};
    float shiftTime_{}, driveLimiter_{1.f};
};
}
