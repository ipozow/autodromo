#pragma once
#include "Crowd.hpp"
#include "sim/Track.hpp"

namespace autodromo {
struct Batch {
    V4 sphere;
    U32 first, count;
    float minDistance, maxDistance;
};
static_assert(sizeof(Batch)==32);
struct Scenery {
    Mesh mesh;
    std::vector<Batch> batches;
    U32 firstRidge{},ridgeIndices{};
    std::vector<simd_uchar4> reflectance;
    Audience audience;
};
inline constexpr int fieldWidth=2048,fieldHeight=1536;
Scenery buildScenery(const Track& track,const std::filesystem::path& assets={});
}
