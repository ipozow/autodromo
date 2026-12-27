#pragma once
#include <simd/simd.h>
#include <vector>
namespace autodromo {
// Eight whole trees and eight narrower sprays share one RGBA8 texture.
// Shading, horizontal normal and wood fraction are premultiplied by coverage
// so the same mip chain serves the color, reflection and shadow passes.
enum class Spray : unsigned { spruce,fir,oak,birch,gum,willow,scrub,grass };
struct Foliage {
    static constexpr int tile=512, width=4*tile,height=3*tile;
    static constexpr int crownCount=8,sprayCount=8,sprayWidth=width/sprayCount;
    struct UV {simd_float2 root,tip;};
    static constexpr UV spray(Spray species,bool mirror=false) {
        const float x=float(unsigned(species))/sprayCount;
        const float a=x+.001f,b=x+1.f/sprayCount-.001f;
        return {{mirror?b:a,.999f},{mirror?a:b,.667f}};
    }
    std::vector<simd_uchar4> cells;
    static Foliage grow();
};
class Track;
namespace landscape {
struct SectorBuilder;
struct Tree;
class Ground;
void rootedCrown(SectorBuilder&,const Ground&,Tree);
void grassVerges(SectorBuilder&,const Track&,const Ground* field=nullptr);
}
}
