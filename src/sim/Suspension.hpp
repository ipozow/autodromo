#pragma once
#include "Cars.hpp"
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
    static float staticLoad(int i,Car model=Car::bruma);
    float load(int i,float road) const;
    float travel(int i) const;
    void step(const std::array<float,4>& loads,float forwardForce,float rightForce,float downforce,
              float normalCorrection=0,float frontDownforceShare=.42f);
};
}
