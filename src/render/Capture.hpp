#pragma once
#include <filesystem>
#include <Metal/Metal.hpp>
namespace autodromo {
void writePNG(MTL::Texture* source,const std::filesystem::path& path);
}
