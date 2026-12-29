#pragma once
#include "Mesh.hpp"
#include <array>

namespace autodromo {
struct FrameData;
struct IndexRange { U32 first{},count{}; };
// The cockpit looks through a fixed patch of the body. Compile a
// conservative index stream, with the original order and attributes.
// A moving head or a crash can invalidate the five bounds at runtime.
struct CabinGeometry {
    static constexpr std::array<Part,5> parts{Body,RearLeft,RearRight,HubRearLeft,HubRearRight};
    struct Bounds {V3 lo,hi;};
    std::array<Bounds,parts.size()> behind{};
    IndexRange solid{},deck{},dashboard{};
    bool usable(const FrameData&) const;
};
// For the host vehicle's sliver in a convex door mirror. The mirror
// still sees following cars, guard rails and the full animated rear tyre.
struct DoorGeometry {
    static constexpr std::array<Part,10> parts{Body,Body,FrontLeft,FrontRight,RearLeft,RearRight,
                                               HubFrontLeft,HubFrontRight,HubRearLeft,HubRearRight};
    std::array<CabinGeometry::Bounds,parts.size()> outside{};
    IndexRange flank{};
    bool usable(const FrameData&) const;
};
struct RivalGeometry {
    CabinGeometry cabin;
    std::array<DoorGeometry,2> doors;
    IndexRange medium{},distant{},glazing{},deck{};
    // High detail for the front of a pursuing car or the back of the
    // next car on the grid. Keep glass and lamps at native resolution.
    IndexRange close{},closeGlass{},closeDeck{};
    // Intermediate for a car spanning 60–190 pixels inside a mirror.
    // Retain transparent glass, the aperture, driver and all light guides.
    IndexRange reflected{},reflectedGlass{},reflectedDeck{};
    // One contiguous island in the original exterior index range.
    IndexRange wing{};
    // At a few metres through glass the body still needs full detail
    // but a stitched glove or a wheel grip can be below a pixel.
    IndexRange passenger{};
    // At lower adaptive resolutions keep all visible surfaces of the
    // player's bodywork. Only the cabin behind the glass is coarser.
    IndexRange roadDriver{},roadRoof{};
    // The intermediate mesh keeps the driver behind transmissive windows.
    // Its index order is glass, opaque parts (including cabin), then deck.
    // Both levels address the original vertices and animated components.
    static RivalGeometry append(Mesh&);
    IndexRange windows(IndexRange level,U32 fullCount) const {
        if(!level.count) return {0,fullCount};
        if(level.first==close.first) return closeGlass;
        if(level.first==reflected.first) return reflectedGlass;
        return level.first==medium.first?glazing:IndexRange{};
    }
    IndexRange roof(IndexRange level) const {
        if(level.first==close.first) return closeDeck;
        return level.first==medium.first?deck:reflectedDeck;
    }
    IndexRange select(float pixelsPerMetre,bool mirror,bool replay=false) const {
        // In the main view, each transition keeps the body grid below
        // 3.6 projected pixels. A long broadcast lens gets the original
        // cockpit sooner. Mirror density includes its own oversampling.
        if(pixelsPerMetre<=32.f) return distant;
        if(mirror) return pixelsPerMetre<96.f?reflected:medium;
        if(!replay && pixelsPerMetre<61.f) return reflected;
        if(pixelsPerMetre<=108.f) return medium;
        if(!replay && pixelsPerMetre<=196.f) return close;
        return {};
    }
};
}
