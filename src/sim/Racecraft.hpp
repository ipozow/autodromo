#pragma once
#include "core/Math.hpp"
#include <span>

namespace autodromo {
// All positions and speeds are in road coordinates. A positive gap is
// ahead and positive offsets are to the right. Decisions run at 30 Hz.
struct Rival {
    unsigned id;
    float gap,offset,speed,drift;
    float closing; // projected gain after accounting for our own braking point
    float extraWidth{}; // lateral footprint beyond a straight, centred car
    bool crosswise() const {return extraWidth>.8f;}
    float predict(float seconds) const {
        return offset+std::clamp(drift*seconds,-2.15f,2.15f);
    }
};
struct Approach {
    float offset,speed,drift;
    float line,room;        // ideal offset at the aim point and safe corridor
    float turn;             // signed severity of the approaching corner
    float aggression;
    float curvature;        // maximum absolute road curvature through the overlap
    bool canChangeLine,start,finished;
    float pitSide{}; // keep clear of an entering car unless already alongside
    bool tight() const {return curvature>.032f;}
};
class Racecraft {
public:
    enum class Action { line,attack,defend,avoid };
    struct Decision {
        float offset,limit; // target across the road and following speed cap
        Action action;
    };
    Decision decide(const Approach&,std::span<const Rival>);
private:
    Action action_{};
    int side_{};
    unsigned target_{},hold_{},cooldown_{};
};
}
