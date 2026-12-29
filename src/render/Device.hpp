#pragma once
#include <Metal/Metal.hpp>
#include <string>

namespace autodromo {
struct Capabilities {
    std::string name;
    int appleFamily{};
    bool unified{}, metal4{}, rayAPI{}, rayRenderAPI{};
    bool spatial{}, temporal{}, denoise{}, interpolate{};
    [[nodiscard]] bool ready() const {
#ifdef AUTODROMO_METAL3
        return unified && appleFamily>=7;
#else
        return unified && metal4 && appleFamily>=7;
#endif
    }
    void print() const;
};
Capabilities queryDevice(MTL::Device* device);
}
