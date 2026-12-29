#pragma once
#include "Protocol.hpp"

namespace autodromo::online {
// A single, server-owned fixed-step race. The two grid boxes share the
// same longitudinal station. Only driver controls are read from the wire.
class Duel {
    const Track& road_;
    std::array<Vehicle,2> cars_;
    struct Driver {
        SteeringInput input;
        unsigned outside{},lastReset{};
        float backtracking{};
        bool resetHeld{},missed{};
    };
    std::array<Driver,2> driver_;
    Snapshot state_;
    ContactSeries contacts_;
    unsigned distanceGate_{};
    void score(unsigned id);
    void decide();
    void fault(unsigned id,unsigned seconds,int points);
public:
    static constexpr int hz=FixedClock::hz;
    explicit Duel(const Track&,Category);
    Duel(const Duel&)=delete;
    const Snapshot& state() const {return state_;}
    const Vehicle& car(unsigned i) const {return cars_.at(i);}
    void step(const std::array<Command,2>&);
    void withdraw(unsigned i);
    void disconnect(unsigned mask);
    // Both cars must demonstrate forward progress on the host before
    // a result can move Elo. Conduct applies even at the start line.
    bool eligible() const {return state_.tick>=30*hz && distanceGate_==3;}
};
}
