#pragma once
#include "render/View.hpp"
#include "online/Client.hpp"
#include <filesystem>
namespace autodromo {
struct SteeringWheel;
struct Options {
    Request view;
    DriverID driver{};
    std::string driverName;
    bool profiles{},startInGarage{},carExplicit{},circuitExplicit{},weatherExplicit{},aidsExplicit{};
    std::filesystem::path resources,capture,csv,records,photos,movies;
    Circuit circuit{Circuit::panorama};
    Light light{Light::day};
    GhostMode ghost{defaultGhost};
    unsigned frames{},warmup{},samples{4},lap{};
    unsigned latency{}; // 0 lets the window react to the measured cadence.
    unsigned review{};
    Playback replay;
    double cursor{};
    bool completed{};
    SessionConfig session{};
    std::shared_ptr<const SharedLap> opponent;
    bool follow{},wheel{},duel{};
    std::string server{online::localHost};
    bool serverExplicit{};
    online::Access access;
    float feedback{};
    SteeringWheel* rig{}; // borrowed from the Mac window controller
    bool noPresent{}; // Garage and gamepad event tests only. No display callbacks or timing samples.
    bool offscreen{},serial{},paced{},smoke{},trialSmoke{},sessionSmoke{},garageSmoke{},scripted{},help{},fullscreen{},panel{},explicitSize{};
    float startDistance{-43}, leadSeconds{};
};
Options arguments(int argc,char** argv);
void usage();
int offscreen(const Options& options);
int interactive(const Options& options);
}
