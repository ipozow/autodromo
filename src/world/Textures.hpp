#pragma once
#include "Atmosphere.hpp"
#include <filesystem>
#include <array>

namespace autodromo {
struct RoadTextures {
    static constexpr unsigned side=1024;
    // Asphalt with packed roughness, macroscopic wear, gravel, grass, concrete,
    // albedo/normal for natural rock, and weathered wall plaster.
    // Coverage masks use the linear alpha of the asphalt and wear maps.
    // The blue channel of the road normal holds loose rubber.
    static constexpr unsigned count=9;
    std::array<std::vector<simd_uchar4>,count> channels;
    static RoadTextures load(const std::filesystem::path& directory);
};
Atmosphere skyFor(const std::filesystem::path& root,Light light);
Atmosphere loadDaylight(const std::filesystem::path& file,float azimuth=-42.f);
}
