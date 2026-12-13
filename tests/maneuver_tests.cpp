#include "Check.hpp"
#include "sim/Vehicle.hpp"
#include <array>
#include <cstdio>

using namespace autodromo;
namespace {
constexpr double dt = FixedClock::period;
constexpr float gravity = Vehicle::weight / Vehicle::mass;
constexpr int limit = 12 * FixedClock::hz;

void checkContact(const Pose& pose, Surface expected) {
    CHECK(pose.impact == 0);
    for (const auto& wheel : pose.wheels) {
        CHECK(wheel.surface == expected);
        CHECK(wheel.load > 0);
        const float force = std::hypot(wheel.longitudinalForce, wheel.lateralForce);
        CHECK(force <= Track::grip(expected) * wheel.load + .01f);
    }
}

struct Stop {
    double accelerationTime{}, brakeTime{}, distance{};
    float measuredSpeed{}, maxDeceleration{}, maxFrontLoad{};
};

Stop straight(const Track& track, float target, Surface surface) {
    Vehicle car(track);
    car.reset(-43.f, surface == Surface::asphalt ? 0.f : 9.8f);
    Stop result;
    int ticks = 0;
    while (car.state().kmh() < target && ticks < limit) {
        car.step({1});
        checkContact(car.state(), surface);
        ++ticks;
    }
    CHECK(ticks > 0 && ticks < limit);
    const auto& now = car.state();
    const float previous = car.previous().kmh();
    result.measuredSpeed = now.kmh();
    const float fraction = (target - previous) / (result.measuredSpeed - previous);
    CHECK(fraction >= 0 && fraction <= 1);
    result.accelerationTime = (ticks - 1. + fraction) * dt;
    CHECK(now.wheels[0].load < now.wheels[2].load);
    CHECK(now.gear >= (target >= 100 ? 2 : 1));

    // Switch the brake on at the very next fixed tick. Include actuator lag
    // and the final low-speed contact regime in the measured path length.
    const V2 start = now.position;
    ticks = 0;
    while (car.state().speed > 0 && ticks < limit) {
        car.step({0, 1});
        const auto& p = car.state();
        checkContact(p, surface);
        CHECK(p.speed >= 0);
        result.distance += simd_distance(p.position, car.previous().position);
        result.maxDeceleration = std::max(result.maxDeceleration, -p.longitudinalG);
        result.maxFrontLoad = std::max(result.maxFrontLoad, p.wheels[0].load + p.wheels[1].load);
        ++ticks;
    }
    CHECK(ticks > 0 && ticks < limit);
    result.brakeTime = ticks * dt;
    CHECK(std::abs(simd_distance(start, car.state().position) - result.distance) < .01);
    CHECK(result.maxFrontLoad > 2 * Suspension::staticLoad(0));

    // Holding the same brake pressure at zero speed must not restart the car.
    const V2 stopped = car.state().position;
    for (int i = 0; i < FixedClock::hz; ++i) car.step({0, 1});
    CHECK(car.state().speed == 0 && simd_distance(stopped, car.state().position) < .0001f);
    for (const auto& wheel : car.state().wheels) CHECK(wheel.speed == 0);
    const float v = result.measuredSpeed / 3.6f;
    const double equivalentG = v * v / (2. * result.distance * gravity);
    CHECK(equivalentG > 0 && equivalentG < 1.15 * Track::grip(surface));
    std::printf("%s | 0-%.0f km/h %.4f s | %.3f-0 km/h %.4f s, %.3f m | "
                "equivalent %.3f g, peak %.3f g | front axle peak %.1f N\n",
                surface == Surface::asphalt ? "Asphalt" : "Gravel", target,
                result.accelerationTime, result.measuredSpeed, result.brakeTime, result.distance,
                equivalentG, result.maxDeceleration, result.maxFrontLoad);
    return result;
}

void steerPulse(const Track& track) {
    Vehicle left(track), right(track);
    const V2 axis = direction(left.state().heading), side = rightOf(axis);
    for (int i = 0; i < limit && left.state().kmh() < 72.f; ++i) {
        left.step({1});
        right.step({1});
    }
    const Pose start = right.state();
    CHECK(start.kmh() >= 72.f && start.kmh() < 72.2f);
    const int pulse = FixedClock::hz / 2;
    float maxRate = 0, maxLateral = 0;
    int peakTick = 0;
    for (int i = 0; i < pulse + FixedClock::hz; ++i) {
        float turn = i < pulse ? .25f : 0.f;
        left.step({0, 0, -turn});
        right.step({0, 0, turn});
        const auto& a = left.state();
        const auto& b = right.state();
        checkContact(a, Surface::asphalt);
        checkContact(b, Surface::asphalt);
        CHECK(std::abs(a.yawRate + b.yawRate) < .0001f);
        CHECK(std::abs(a.roll + b.roll) < .0001f);
        CHECK(std::abs(a.lateralG + b.lateralG) < .0001f);
        CHECK(std::abs(simd_dot(a.position - b.position, axis)) < .001f);
        CHECK(std::abs(simd_dot(a.position + b.position - 2.f * start.position, side)) < .001f);
        for (int j = 0; j < 4; ++j) CHECK(std::abs(a.wheels[j].load - b.wheels[j ^ 1].load) < .3f);
        if (b.yawRate > maxRate) {
            maxRate = b.yawRate;
            peakTick = i + 1;
        }
        maxLateral = std::max(maxLateral, b.lateralG);
    }
    const auto& end = right.state();
    const float displacement = simd_dot(end.position - start.position, side);
    CHECK(maxRate > .05f && maxLateral > .1f);
    CHECK(peakTick > 0 && peakTick < pulse + FixedClock::hz / 3);
    CHECK(displacement > .1f && displacement < Track::halfWidth);
    CHECK(std::abs(end.yawRate) < maxRate * .05f);
    std::printf("Left/right pulse at %.3f km/h | peak yaw %.3f deg/s at %.4f s | "
                "peak %.3f g | lateral %.3f m at 1.5 s\n",
                start.kmh(), maxRate * 180.f / pi, peakTick * dt, maxLateral, displacement);
}
}

int main() {
    Track track;
    auto sprint = straight(track, 100, Surface::asphalt);
    CHECK(sprint.distance > 25 && sprint.distance < 50);
    auto road = straight(track, 30, Surface::asphalt);
    auto loose = straight(track, 30, Surface::gravel);
    CHECK(loose.accelerationTime > road.accelerationTime);
    CHECK(loose.distance > 1.4 * road.distance);
    CHECK(loose.maxDeceleration < road.maxDeceleration);
    steerPulse(track);
}
