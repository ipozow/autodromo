#pragma once
#include <Metal/Metal.hpp>
#include <string>

namespace autodromo {
struct Capabilities {
    std::string name;
    int appleFamily{};
    bool unified{}, metal4{}, rayAPI{}, rayRenderAPI{};
    bool spatial{}, temporal{}, denoise{}, interpolate{};
    [[nodiscard]] bool ready() const { return unified && metal4 && appleFamily >= 7; }
    void print() const;
};
Capabilities queryDevice(MTL::Device* device);
}
