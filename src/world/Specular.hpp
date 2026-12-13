#pragma once
#include <array>
#include <simd/simd.h>

namespace autodromo {
// Single-scattering GGX directional albedo. X is N.V and Y perceptual
// roughness. Schlick Fresnel separates as F0 * response.r + response.g.
struct SpecularTable {
    static constexpr unsigned side=96;
    std::array<simd_half2,side*side> texels{};
    static const SpecularTable& shared();
};
}
