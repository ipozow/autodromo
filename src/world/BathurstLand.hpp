#pragma once
#include "SectorBuilder.hpp"
namespace autodromo::landscape {
struct Basis {
    V3 right,forward;
    explicit Basis(const Station& s) :right(xz(rightOf(s.forward))),forward(xz(s.forward)) {}
    void box(Builder& m,V3 center,float w,float h,float d,SurfaceStyle surface) const {
        m.orientedBox(center,right*(w*.5f),up*(h*.5f),forward*(d*.5f),surface);
    }
};
// Construction-only spatial index. The simulation queries the road itself.
class Ground {
public:
    Ground(const Track& t,const std::filesystem::path& assets);
    float height(V2 point,float* clearance=nullptr,bool coarse=false) const;
    // Height of the rendered ground. Does not change road physics or the DEM.
    float surface(V2 point,bool distant=false) const;
    V3 approach(V2 point) const;
    V4 land(V2 point) const;
    const Track& track;
    std::vector<simd_uchar4> cover;
private:
    int nearest(V2 point,float& closest) const;
    static constexpr int cell=40, columns=54, rows=72;
    const V2 origin;
    std::vector<std::vector<int>> neighbours_;
};
U32 valley(SectorBuilder& m,const Ground& field,TerrainCover& terrain);
void bushland(SectorBuilder& m,const Ground& field);
void landmarks(SectorBuilder& m,const Ground& field);
void shrub(Builder& m,V3 foot,float height,float spread,Random& rng);
}
