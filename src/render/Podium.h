#pragma once
#include "Frame.h"

#ifndef __METAL_VERSION__
namespace autodromo {
#endif
// Joint numbers live in the high half of a mesh vertex tag. The actor
// mesh is shared by all three drivers. Instance zero is the static stage.
enum PodiumJoint : unsigned {
    Boots, Jacket, Lid, LeftBicep, RightBicep, LeftSleeve, RightSleeve,
    LeftFist, RightFist, Cup, PodiumJoints
};
struct PodiumData {
    Float4x4 vp,lightVP;
    Float4x4 joint[3][PodiumJoints];
    Float4 eyeTime,focus;
    Float4 colour[3]; // linear team pigment and driver number
    Float4 badge; // sponsor indices, circuit ID
};
#ifndef __METAL_VERSION__
static_assert(sizeof(PodiumData)==16*(4*(2+3*PodiumJoints)+6));
}
#endif
