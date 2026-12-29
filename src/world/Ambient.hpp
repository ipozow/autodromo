#pragma once
#include "Scenery.hpp"
#include <span>

namespace autodromo {
// Static, cosine-weighted visibility is baked by make_ambient for each build.
// Load it on the asset worker, before partitioning the world into draw calls.
inline constexpr const char* ambientAsset="Bathurst.ambient";
inline constexpr const char* coastalAmbient="Bahia.ambient";
inline constexpr const char* belgianAmbient="Spa.ambient";
void saveAmbient(const std::filesystem::path& file,const Mesh& mesh,std::span<const simd_uchar4> shadow);
// RGB stores square-root encoded colour transfer, A stores local occlusion.
std::vector<simd_uchar4> loadAmbient(const std::filesystem::path& file,Mesh& mesh);
}
