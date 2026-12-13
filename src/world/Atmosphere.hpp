#pragma once
#include "core/Math.hpp"
#include <vector>
#include <cstdint>
namespace autodromo {
enum class Light { day,afternoon,sunset };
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
}
