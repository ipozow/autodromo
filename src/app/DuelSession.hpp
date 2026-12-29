#pragma once
#include "Options.hpp"
#include "online/Client.hpp"

namespace autodromo {
// The host owns the two cars. Trails, mirrors, audio, input devices and
// the moving camera stay on the local display timeline.
class DuelSession {
    online::DuelClient client_;
    std::array<TireTrail,2> tires_{};
    RubberHistory marks_;
    SprayMeter spray_;
    RaceTape tape_;
    unsigned lastTick_{};
public:
    explicit DuelSession(const Options&);
    void frame(Request&,const Track&,RivalTrails&,online::Command);
    void brake();
    const RaceTape& tape() const {return tape_;}
};
}
