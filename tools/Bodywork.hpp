#pragma once
#include "world/Mesh.hpp"
#include "sim/Cars.hpp"

namespace autodromo {
constexpr U32 paintColor(Car car) {
    return car==Car::cala?0x1889DFu:car==Car::filo?0xFFCA15u:0xED461Au;
}
void buildSkin(Builder& m,Car model);
}
