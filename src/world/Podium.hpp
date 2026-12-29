#pragma once
#include "Mesh.hpp"
#include "render/Podium.h"

namespace autodromo::podium {
constexpr V3 home(unsigned place) {
    return place==0?V3{0,.685f,.095f}:place==1?V3{-1.285f,.452f,0}:V3{1.285f,.337f,0};
}
constexpr float upper=.321f,lower=.331f,grip=.185f;
constexpr V3 shoulder(float side) {return {side*.211f,1.431f,.012f};}
Mesh actor();
Mesh stage();
}
