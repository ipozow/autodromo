#pragma once
#include "Mesh.hpp"
#include <array>

namespace autodromo {
struct IndexRange { U32 first{},count{}; };
struct RivalGeometry {
    IndexRange medium{},distant{};
    // Append two exterior-only index lists. Both still address the original
    // animated vertices, including all four wheels and their separate hubs.
    static RivalGeometry append(Mesh&);
    IndexRange select(float pixelsPerMetre,bool mirror) const {
        // A full cockpit matters when looking into a nearby car. For the
        // narrow 896x256 mirror, cap the detail at the intermediate mesh.
        if(!mirror && pixelsPerMetre>108.f) return {};
        return pixelsPerMetre>32.f?medium:distant;
    }
};
}
