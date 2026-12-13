#pragma once
#include "world/Mesh.hpp"

namespace autodromo {
// Encodes local occlusion into the spare byte of each vertex's packed colour.
// Called only by the content compilers.
void bakeOcclusion(Mesh& mesh);
struct Scenery;
std::vector<std::uint8_t> bakeTrack(const Scenery& scene);
}
