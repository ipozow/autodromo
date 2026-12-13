#pragma once
// IDs shared by C++ and MSL. Colours on vertices are encoded in sRGB.
enum Material : unsigned {
    Matte, Paint, Carbon, Rubber, Rim, Polished, Glass, RearLight, HeadLight,
    Cockpit, Seat, Brake, Road, Stripe, Kerb, Runoff, Gravel, Grass, Rock, Concrete,
    Rail, Leaves, Trunk, Water, BuildingGlass, Banner, Wire, Lamp, Screen, Mirror, Deck, Plate,
    DistanceBoard, Flag, Bough, StopLight, ReverseLight, Grille, Rotor,
    Pasture, Sandstone, WallPaint, Sign, TrackClock, PitNumber, LapDisplay, Barrier, LetteredBarrier, MaterialCount
};
// Geometry and vertex shading use the same progress units for stencils.
enum WallLayout : unsigned { WallLength=6213, WallSteps=4096, WallPeriod=18 };
enum WorldGroup : unsigned { OpaqueWorld, MaskedWorld, WireWorld, WorldGroups };
enum : unsigned { WireRange=78 };
struct CoverageLayout {
    unsigned first[WorldGroups+1],base[WorldGroups];
};
enum Part : unsigned {
    Static, Body, FrontLeft, FrontRight, RearLeft, RearRight, Steering,
    HubFrontLeft, HubFrontRight, HubRearLeft, HubRearRight,
    Helmet, UpperLeft, UpperRight, ForeLeft, ForeRight, GloveLeft, GloveRight, PartCount
};
