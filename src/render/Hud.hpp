#pragma once
#include "Metrics.hpp"
#include "View.hpp"
#include <span>
#include <string_view>

namespace autodromo {
struct Mask {
    int width{},height{};
    std::vector<unsigned char> pixels;
};
struct Glyph {
    V2 origin, size;
    V2 uv0, uv1;
    float advance{};
};
struct Atlas {
    Mask mask;
    std::array<std::array<Glyph,256>,2> fonts{};
    static Atlas build();
    static Mask instruments();
    static Mask banner(bool mount=false,Car model=Car::bruma,bool spa=false);
};
constexpr unsigned maxHudVertices=24576;
unsigned drawGarage(std::span<OverlayVertex> vertices,const Atlas& atlas,const Request& request);
unsigned drawHUD(std::span<OverlayVertex> vertices,const Atlas& atlas,const Track& track,
                 const Request& request,const Metrics& metrics);
}
