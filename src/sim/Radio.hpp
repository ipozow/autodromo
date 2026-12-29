#pragma once
#include <cstdint>

namespace autodromo {
// Value carried from the driving thread to the overlay and audio mailbox.
// Zero is silent. The serial advances once per call, not once per draw.
enum class Call : std::uint8_t {
    none,left,right,between,clear,brake,caution,green,box,flat,wear,energy,
    save,wet,drying,finalLap,penalty,release
};
struct RadioNote {
    Call call{};
    std::uint32_t serial{};
    float age{};
    int pan() const {return call==Call::left?-1:call==Call::right?1:0;}
    bool side() const {return pan() || call==Call::between;}
    bool urgent() const {return call==Call::caution || call==Call::flat || call==Call::penalty || call==Call::save;}
    bool positive() const {return call==Call::clear || call==Call::green || call==Call::release;}
    float duration() const {return side()?1.6f:positive()?1.22f:call==Call::brake?.35f:2.86f;}
    bool visible() const {return call!=Call::none && call!=Call::brake && age<duration();}
};
}
