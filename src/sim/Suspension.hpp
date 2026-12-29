#pragma once
#include "Setup.hpp"
#include <array>

namespace autodromo {
// Vertical ride model, expressed as deviations from static equilibrium.
// Forward and right are positive. Positive pitch lifts the nose, positive
// roll lifts the right side. The four unsprung coordinates are heights above the local road plane
// relative to the nominal rolling radius, not suspension deflections.
struct Suspension {
    struct Corner {
        float height{}, speed{};
    };
    std::array<Corner,4> hubs{};
    float heave{}, pitch{}, roll{};
    float heaveRate{}, pitchRate{}, rollRate{};

    static constexpr float cgHeight=.47f;
    static constexpr float tireRate=262000.f; // radial stiffness, N/m
    Car model{Car::bruma};
    float springScale{1},compressionScale{1},reboundScale{1};
    std::array<float,2> barScale{1,1};
    void configure(const Setup& setup) {
        springScale=setup.springRate();
        compressionScale=setup.tune.compression();
        reboundScale=setup.tune.extension();
        barScale={setup.tune.antiRoll(true),setup.tune.antiRoll(false)};
    }
    // Difference from the reference (full-tank) mass, at the sprung CG.
    float payload{};
    // Effective mass and moments for the independent sprung coordinates.
    // Contact impulses use the same tensor as the ride integrator.
    static constexpr float frontHub=37, rearHub=41;
    struct Inertia {float body,pitch,roll;};
    Inertia inertia() const;
    void balance(float kilograms);
    static float staticLoad(int i,Car model=Car::bruma);
    float load(int i,float road) const;
    float travel(int i) const;
    void step(const std::array<float,4>& loads,float forwardForce,float rightForce,float downforce,
              float normalCorrection=0,float frontDownforceShare=.42f);
};
}
