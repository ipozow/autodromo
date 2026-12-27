#pragma once
#include "render/View.hpp"
#include <filesystem>
namespace autodromo {
struct Options {
    Request view;
    DriverID driver{};
    std::string driverName;
    bool profiles{},startInGarage{},carExplicit{},circuitExplicit{},weatherExplicit{},aidsExplicit{};
    std::filesystem::path resources,capture,csv,records;
    Circuit circuit{Circuit::panorama};
    Light light{Light::day};
    GhostMode ghost{defaultGhost};
    unsigned frames{},warmup{},samples{4},lap{};
    unsigned latency{}; // 0 lets the window react to the measured cadence.
    unsigned review{};
    double cursor{};
    bool completed{};
    SessionConfig session{};
    bool follow{};
    bool noPresent{}; // Garage and gamepad event tests only. No display callbacks or timing samples.
    bool offscreen{},smoke{},trialSmoke{},sessionSmoke{},garageSmoke{},scripted{},help{},fullscreen{},panel{},explicitSize{};
    float startDistance{-43}, leadSeconds{};
};
Options arguments(int argc,char** argv);
void usage();
int offscreen(const Options& options);
int interactive(const Options& options);
}
