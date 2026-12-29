#pragma once
#include "Conditions.hpp"
#include <algorithm>

namespace autodromo {
// A passing weather front, indexed in simulation seconds. All processes
// start from the selected preset, including a standing-water start. Drying
// lags the last drops by over a minute. Evaluating the envelope directly
// lets telemetry, paused frames and replays agree without a GPU history.
struct Climate {
    float rain{},film{},overcast{};
    bool changing{};
    constexpr Weather road() const {
        return film>.77f?Weather::storm:film>.14f?Weather::rain:Weather::dry;
    }
    constexpr Weather wipers() const {
        // Keep a single motor speed throughout a front. Switch only at
        // rest, otherwise a crossing of the rain threshold jumps the arm.
        return rain<=0?Weather::dry:changing || rain>.9f?Weather::storm:Weather::rain;
    }
    float phase(float seconds) const {
        return wiperPhase(wipers(),seconds);
    }
};
inline float easeBetween(float a,float b,float x) {
    float u=std::clamp((x-a)/(b-a),0.f,1.f);
    return u*u*(3.f-2.f*u);
}
inline Climate climateAt(Weather start,bool changing,float seconds) {
    const float initial=wetness(start);
    if(!changing) return {initial,initial,initial,false};
    constexpr float period=228.f;
    float at=std::fmod(std::max(0.f,seconds)+(start==Weather::storm?68.f:0.f),period);
    auto front=[&](float begin,float peak,float taper,float end) {
        return easeBetween(begin,peak,at)*(1.f-easeBetween(taper,end,at));
    };
    Climate c{front(28,57,74,105),front(29,67,87,182),front(5,53,78,131),true};
    if(start==Weather::rain) {
        // A shower at the start, clearing before the next front arrives.
        c.rain=std::max(c.rain,initial*(1-easeBetween(0,17,at)));
        c.film=std::max(c.film,initial*(1-easeBetween(0,68,at)));
        c.overcast=std::max(c.overcast,initial*(1-easeBetween(0,35,at)));
        auto incoming=initial*easeBetween(190,period,at);
        c.rain=std::max(c.rain,incoming);
        c.film=std::max(c.film,incoming);
        c.overcast=std::max(c.overcast,initial*easeBetween(177,period,at));
    }
    return c;
}
}
