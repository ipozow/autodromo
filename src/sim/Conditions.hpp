#pragma once
#include "Wipers.h"
#include <cmath>

namespace autodromo {
// Stable values in driver settings and lap history. Each event keeps its
// starting conditions to the finish so every driver sees the same surface.
enum class Weather : unsigned { dry, rain, storm };
inline constexpr const char* weatherTitle(Weather value) {
    return value==Weather::storm?"Tormenta":value==Weather::rain?"Lluvia":"Seco";
}
inline constexpr float wetness(Weather value) {
    return value==Weather::storm?1.f:value==Weather::rain?.56f:0.f;
}
inline constexpr float wiperHz(Weather weather) {
    return weather==Weather::dry?0:wiperClock::hz(weather==Weather::storm);
}
// One outward and return stroke per cycle. The pause at the parked
// position shortens in heavy rain. Both sound and geometry use this phase.
inline float wiperPhase(Weather weather,float seconds) {
    bool storm=weather==Weather::storm;
    return weather==Weather::dry?0:wiperClock::phase(wiperClock::cycle(storm,seconds),storm);
}

struct DrivingAids {
    bool line{},traction{},stability{},abs{};
    // Shared by profile storage and telemetry. Bit 0 never actuates the car.
    constexpr unsigned mask() const {
        return unsigned(line) | (unsigned(traction)<<1) | (unsigned(stability)<<2) | (unsigned(abs)<<3);
    }
    static constexpr DrivingAids unpack(unsigned mask) {
        return {bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8)};
    }
    bool active() const {return traction || stability || abs;}
    bool operator==(const DrivingAids&) const = default;
};
}
