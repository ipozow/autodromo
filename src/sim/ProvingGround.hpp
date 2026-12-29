#pragma once
#include "Vehicle.hpp"

namespace autodromo {
// All the measurements below are taken behind the controls. No direct
// writes to velocity, wheel spin, contact conditions or tire temperature.
struct ProvingGround {
    static constexpr double mph=.44704,foot=.3048,gravity=9.80665;
    static constexpr float diameter=2*Track::skidRadius;
    struct Launch {
        double rollout{},to60{},to100{},quarter{},trap{},to100kmh{};
        std::array<float,21> kmh{}; // speed every half second up to 10 s
    };
    struct Stop {
        double metres{};
        float initial{},temperature{};
    };
    struct Corner {
        double g{},seconds{};
        float error{}; // largest axle deviation from the marked circle
    };
    struct Reading {
        Launch launch;
        Stop cold;
        Corner lateral;
        float hotC{};
        bool complete{};
    };
    Reading measure() const;
    bool operator==(const ProvingGround&) const = default;
    Car model;
    Setup setup;
    Weather weather;
    explicit ProvingGround(Car car,Setup tune={},Weather road=Weather::dry);
    Launch sprint() const;
    // Retain brake heat, tire wear and fuel state between stops. The
    // last stop follows a mile of running at the specified speed.
    std::array<Stop,6> stops(double initial) const;
    Stop stop(double initial) const;
    Corner corner(bool right) const;
private:
    Vehicle prepare(const Track&) const;
};
}
