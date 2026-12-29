#pragma once
#include "core/Math.hpp"
#include <vector>
#include <cstdint>
namespace autodromo {
enum class Light { day,afternoon,sunset,night,cycle };
inline constexpr const char* lightName(Light value) {
    switch(value) {
        case Light::day: return "Día";
        case Light::afternoon: return "Tarde";
        case Light::sunset: return "Atardecer";
        case Light::night: return "Noche";
        case Light::cycle: return "24 horas";
    }
}
inline constexpr Light nextLight(Light value) {return Light((unsigned(value)+1)%5);}
struct Atmosphere {
    static constexpr int width=1024, height=256;
    V3 sun, direct, diffuse;
    unsigned imageWidth=width,imageHeight=height;
    float skyShift{},exposure{1};
    std::vector<simd_half4> sky;
};
struct Noise {
    static constexpr int size=512;
    std::vector<simd_uchar4> data;
};
Atmosphere buildAtmosphere(float elevation=24.f, float azimuth=-39.f);
Noise buildNoise();
inline constexpr unsigned cloudSize=128;
const std::vector<std::uint8_t>& cloudField();
}
