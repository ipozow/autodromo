#pragma once
#include "Mesh.hpp"
#include <array>
#include "render/Frame.h"

namespace autodromo {
struct SeatingBlock {
    V4 bounds{};
    V3 front{};
    U32 first{},count{};
};

// A single articulated rig is instanced per seating block. Distant rigs keep
// the stance and head tracking, omitting smaller accessories and gestures.
struct Audience {
    std::vector<Spectator> seats;
    std::vector<SeatingBlock> blocks;
    void fill(V3 origin,V3 rise,V3 across,V3 front,int rows,int columns);
};
struct CrowdMesh {
    struct Range {U32 first{},count{};};
    Mesh mesh;
    std::array<Range,3> level{};
    CrowdMesh();
};
}
