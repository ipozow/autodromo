#pragma once
#include "BathurstLand.hpp"
namespace autodromo::landscape {
// Both circuits use the same eight slots in the localised sign atlas.
enum Legend {
    Bathurst,MountainStraight,Cutting,Skyline,Esses,Conrod,Chase,PitLane,
    Francorchamps=0,EauRouge,Raidillon,Kemmel,LesCombes,Pouhon,Blanchimont
};
void sign(Builder&,V3 center,V3 right,V3 rise,V3 face,Legend,U32 color);
void carriageway(SectorBuilder&,const Track&);
void bridge(SectorBuilder&,const Station&,Legend,SurfaceStyle,bool start=false);
}
