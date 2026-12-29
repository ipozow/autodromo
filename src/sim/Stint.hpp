#pragma once
#include "Vehicle.hpp"

namespace autodromo {
// All distances in metres, energy in litres or usable kWh for an EV.
// The initial estimate is tuned against standing starts and flying laps
// on all three circuits. As distance builds up the actual driver's net
// consumption (including recovered energy and time spent idling) takes over.
struct Range {
    float metres{},perLap{},toLine{},target{};
    bool shortOfTarget() const {return metres<target;}
    bool critical() const {return metres<toLine;}
};
struct Stint {
    float start{},supply{},initialRate{};
    static constexpr float rate(Car car,float film,Setup setup) {
        constexpr float dry[]{.268f,.432f,.57f,1.398f};
        constexpr float saving[]{.07f,.14f,.16f,.21f};
        return dry[unsigned(car)]*(1-saving[unsigned(car)]*film)*setup.torque();
    }
    static float energy(const Vehicle& v) {
        return spec(v.model()).electric()?v.state().battery*spec(v.model()).batteryKWh:v.state().fuelL;
    }
    void reset(const Vehicle& v,float at) {
        start=at;
        supply=energy(v);
        initialRate=rate(v.model(),v.film(),v.setup());
    }
    Range estimate(const Vehicle& v,float at,float length,float line,float target) const {
        const float remaining=energy(v);
        float km=std::max(0.f,(at-start)*.001f);
        // Blend in 1.5 km of prior running. Coasting downhill or a standing
        // start alone would otherwise produce wildly optimistic/pessimistic
        // estimates in the first few corners.
        float observed=(std::max(0.f,supply-remaining)+1.5f*initialRate)/(km+1.5f);
        float use=std::clamp(observed,.45f*initialRate,2.2f*initialRate);
        return {1000.f*remaining/use,.001f*use*length,std::max(0.f,line-at),std::max(0.f,target-at)};
    }
};
}
