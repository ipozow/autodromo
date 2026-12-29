#pragma once
#include "Track.hpp"
#include "Cars.hpp"
#include "Conditions.hpp"

namespace autodromo {
// Fractions of the grip and braking budget the driver aims to use,
// maximum pedal travel, willingness to attack, and launch reaction scale.
// These influence control inputs only. Vehicle specs never depend on skill.
struct DriverSkill {
    float corner,braking,throttle,aggression,reaction;
};
inline constexpr std::array driverSkills{
    DriverSkill{.398f,.450f,.72f,.18f,1.18f}, // Inicial
    DriverSkill{.705f,.749f,1.f, .72f, .82f}, // Sport
    DriverSkill{.830f,.903f,1.f, .93f, .64f}  // Experto
};

// A closed reference path in road coordinates. Built once at race setup.
// The second speed profile is for a driver unable to use the full width.
class RacingLine {
public:
    // Offset to the right (m), signed curvature (1/m), distance to
    // the next sample (m) and vertical curvature (1/m).
    struct Point {float offset{},bend{},distance{},crest{};};
    struct Pace {float free{},traffic{};};
    struct Capacity {
        float tire{1},brakes{1},downforce{1},drag{1};
        bool operator==(const Capacity&) const = default;
    };
    explicit RacingLine(const Track&);
    std::vector<Pace> speeds(Car,const DriverSkill&,Weather weather=Weather::dry) const;
    void plan(std::vector<Pace>&,Car,const DriverSkill&,Weather,Capacity) const;
    Point at(float station) const;
    Pace at(std::span<const Pace>,float station) const;
    std::span<const Point> points() const {return path_;}
private:
    const Track& track_;
    std::vector<Point> path_;
};
}
