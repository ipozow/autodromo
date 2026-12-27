#pragma once
#include "Mesh.hpp"
#include <array>

namespace autodromo {
struct IndexRange { U32 first{},count{}; };
struct RivalGeometry {
    IndexRange medium{},distant{},glazing{},deck{};
    // One contiguous island in the original exterior index range.
    IndexRange wing{};
    // The intermediate mesh keeps the driver behind transmissive windows.
    // Its index order is glass, opaque parts (including cabin), then deck.
    // Both levels address the original vertices and animated components.
    static RivalGeometry append(Mesh&);
    IndexRange windows(IndexRange level,U32 fullCount) const {
        if(!level.count) return {0,fullCount};
        return level.first==medium.first?glazing:IndexRange{};
    }
    IndexRange select(float pixelsPerMetre,bool mirror) const {
        // A full cockpit matters when looking into a nearby car. For the
        // narrow 896x256 mirror, cap the detail at the intermediate mesh.
        if(!mirror && pixelsPerMetre>108.f) return {};
        return pixelsPerMetre>32.f?medium:distant;
    }
};
}
