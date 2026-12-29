#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace autodromo {
// Equal-distance samples, independent of each lap's passage time. Shared by
// the replay plot and the instructor at the end of a corner exercise.
struct TurnTrace {
    static constexpr unsigned count=65;
    struct Point {
        float kmh{}, throttle{}, brake{}, lateral{};
    };
    std::array<Point,count> lap{},reference{};
    // Local delta from the first passage of the entry, in seconds. The
    // endpoint uses the interpolated 240 Hz crossing rather than a 120 Hz key.
    std::array<float,count> gap{};
    double apexGap{};
    float apexKmh{},referenceApexKmh{};
    float start{},length{},apex{};

    // Search overlapping quarter-turn windows. Using the change in the
    // gap rather than its absolute value isolates *where* the driver
    // lost time, even if the entry was quicker than the reference.
    struct Split {unsigned first,last;float change;};
    Split highlight() const {
        constexpr unsigned width=(count-1)/4;
        Split loss{0,width,gap[width]-gap.front()},gain=loss;
        for(unsigned i=1;i+width<count;++i) {
            Split window{i,i+width,gap[i+width]-gap[i]};
            if(window.change>loss.change) loss=window;
            if(window.change<gain.change) gain=window;
        }
        return loss.change>.025f || gain.change>=-.025f?loss:gain;
    }
};
struct TurnSample {
    float brakeBefore{-1}; // Positive metres to the apex, -1 if no distinct braking point.
    float apexKmh{},exitKmh{},offset{},throttleAfter{-1.f};
    double toApex{},duration{};
};
enum class Cue { observe,repeat,brakeEarlier,brakeLater,adjustLine,release,accelerate,exit };
struct Advice {
    TurnSample own{},reference{};
    Cue cue{Cue::observe};
    bool compared{};
    double delta{},entryDelta{},exitDelta{};
    float adjustment{}; // positive metres towards track right for the line, positive distance for pedals
    static Advice compare(TurnSample lap,TurnSample ref={}) {
        Advice a{lap,ref};
        if(!(ref.duration>0 && lap.duration>0)) return a;
        a.compared=true;
        a.delta=lap.duration-ref.duration;
        a.entryDelta=lap.toApex-ref.toApex;
        a.exitDelta=a.delta-a.entryDelta;
        float side=ref.offset-lap.offset;
        if(a.delta<=.025) a.cue=Cue::repeat;
        else if(lap.brakeBefore>=0 && ref.brakeBefore>=0 &&
                std::abs(lap.brakeBefore-ref.brakeBefore)>=3.f && a.entryDelta>.025) {
            a.adjustment=std::abs(lap.brakeBefore-ref.brakeBefore);
            a.cue=lap.brakeBefore>ref.brakeBefore?Cue::brakeLater:Cue::brakeEarlier;
        } else if(std::abs(side)>.52f) {
            a.adjustment=side;
            a.cue=Cue::adjustLine;
        } else if(a.exitDelta>.025 && lap.throttleAfter>=0 && ref.throttleAfter>=0 &&
                  lap.throttleAfter>ref.throttleAfter+2.f && ref.exitKmh>lap.exitKmh+2.f) {
            a.cue=Cue::accelerate;
            a.adjustment=lap.throttleAfter-ref.throttleAfter;
        } else if(a.entryDelta>a.exitDelta && lap.apexKmh<ref.apexKmh-2.f) a.cue=Cue::release;
        else a.cue=Cue::exit;
        return a;
    }
};
}
