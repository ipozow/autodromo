#pragma once
#include "render/View.hpp"
#include <filesystem>
namespace autodromo {
struct Options {
    Request view;
    std::filesystem::path resources,capture,csv,records;
    Circuit circuit{Circuit::panorama};
    Light light{Light::day};
    GhostMode ghost{GhostMode::previous};
    unsigned frames{},warmup{},samples{4},lap{};
    unsigned latency{}; // 0 lets the window react to the measured cadence.
    unsigned review{};
    double cursor{};
    bool completed{};
    bool timed{true},follow{};
    bool offscreen{},smoke{},trialSmoke{},sessionSmoke{},scripted{},help{},fullscreen{},panel{},explicitSize{};
    float startDistance{-43}, leadSeconds{};
};
Options arguments(int argc,char** argv);
void usage();
int offscreen(const Options& options);
int interactive(const Options& options);
}
