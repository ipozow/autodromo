#pragma once
#include <simd/simd.h>
#include <vector>
namespace autodromo {
// Eight whole-tree silhouettes and four branches for the closest trees.
// Channels encode shading, normal variation, woody material and coverage.
struct Foliage {
    static constexpr int tile=512, width=4*tile,height=3*tile;
    std::vector<simd_uchar4> cells;
    static Foliage grow();
};
}
