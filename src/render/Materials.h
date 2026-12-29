#pragma once
// IDs shared by C++ and MSL. Colours on vertices are encoded in sRGB.
enum Material : unsigned {
    Matte, Paint, Carbon, Rubber, Rim, Polished, Glass, RearLight, HeadLight,
    Cockpit, Seat, Brake, Road, Stripe, Kerb, Runoff, Gravel, Grass, Rock, Concrete,
    Rail, Leaves, Trunk, Water, BuildingGlass, Banner, Wire, Lamp, Screen, Mirror, Deck, Plate,
    DistanceBoard, Flag, Bough, StopLight, ReverseLight, Grille, Rotor,
    Pasture, Sandstone, WallPaint, Sign, TrackClock, PitNumber, LapDisplay, Barrier, LetteredBarrier,
    Suede, Nappa, Braid, Anodized, Guardrail, Reflector, MarshalBoard, Luminaire, Floodlight, WorkshopBadge, PitCrew,
    HelmetShell, Visor, MaterialCount
};
// Orthographic dashboard projection for the reflection on the windscreen.
// Both the conservative CPU bounds and the depth pass use millimetres.
enum DashboardMM : int {
    DashHalfWidth=810, DashLow=610, DashHigh=1000, DashFront=-865, DashBack=175
};
// Sampling density of the perforated leather, in both material directions.
enum : unsigned { HidePeriodsPerMeter=184 };
// Geometry and vertex shading use the same progress units for stencils.
enum WallLayout : unsigned { WallLength=6213, WallSteps=4096, WallPeriod=18 };
enum WorldGroup : unsigned { OpaqueWorld, MaskedWorld, WireWorld, WorldGroups };
enum : unsigned { WireRange=78 };
inline bool brakeLampsOn(float pedal) {return pedal>=.04f;}
struct CoverageLayout {
    unsigned first[WorldGroups+1],base[WorldGroups];
};
enum Part : unsigned {
    Static, Body, FrontLeft, FrontRight, RearLeft, RearRight, Steering,
    HubFrontLeft, HubFrontRight, HubRearLeft, HubRearRight,
    Helmet, UpperLeft, UpperRight, ForeLeft, ForeRight, GloveLeft, GloveRight,
    DigitsLeft, DigitsRight, ThumbLeft, ThumbRight, Torso, WiperLeft, WiperRight, PartCount
};
// Out-of-range u values on untextured Body surfaces keep each mounting
// together through a collision without additional part matrices.
enum ShellIsland : int {
    BumperCover=2, LampCluster=3, FloorPan=4,
    WheelLiner=-1, DoorMirror=-2, RearWing=-3, SafetyCell=-4, Bonnet=-5,
    Projector=-6, TailInboard=-7, TailOutboard=-8, Tailpipe=-9
};
// Headlight V ranges. Keep the lens family constant per triangle even
// when the MSAA pixel centre falls outside of a narrow luminous strip.
enum LensProfile : int { RoundLens=-1, PlainLens=0, StripLens=3, MatrixLens=5 };
inline int lensProfile(float v) {
    return v<-.5f?RoundLens:v<1.5f?PlainLens:v<4.5f?StripLens:MatrixLens;
}
