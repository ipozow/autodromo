#pragma once
#include "Scenery.hpp"

namespace autodromo::landscape {
constexpr V3 up{0,1,0}, south{0,0,1};
constexpr SurfaceStyle concrete{Concrete,0xBAB7AA}, steel{Rail,0xA7AEAF}, dark{Matte,0x222C32};
constexpr SurfaceStyle red{Stripe,0xC52F23}, white{Stripe,0xF6F4EB}, teal{Stripe,0x147470};
constexpr SurfaceStyle canopy{Matte,0xEBEBE7}, window{BuildingGlass,0x385564};
struct Random {
    U32 bits = 17391;
    float operator()() {
        bits^=bits<<13; bits^=bits>>17; bits^=bits<<5;
        return float(bits>>8)/16777216.f;
    }
};
// All alternatives must switch on the same distance, including at grazing angles.
inline void unify(Batch& a,Batch& b) {
    V3 c=.5f*xyz(a.sphere+b.sphere);
    auto r=std::max(a.sphere.w,b.sphere.w)+.5f*simd_distance(xyz(a.sphere),xyz(b.sphere));
    a.sphere=b.sphere=vec4(c,r);
}
struct SectorBuilder : Builder {
    std::vector<Batch> batches;
    U32 first=0, vertexStart=0;
    void finish(float minDistance=0, float maxDistance=10000) {
        U32 end=U32(mesh.indices.size());
        if (first==end) return;
        V3 lo=mesh.vertices[vertexStart].position(), hi=lo;
        float margin=.05f;
        for(U32 i=vertexStart;i<mesh.vertices.size();++i) {
            auto p=mesh.vertices[i].position();
            // Include maximum wind displacement from vertexPoint in Race.metal.
            auto mat=mesh.vertices[i].tag;
            if(mat==Flag) margin=.36f;
            if(mat==Bough) margin=std::max(margin,.07f);
            lo=simd_min(lo,p); hi=simd_max(hi,p);
        }
        batches.push_back({vec4((lo+hi)*.5f,simd_length(hi-lo)*.5f+margin),first,end-first,minDistance,maxDistance});
        first=end;
        vertexStart=U32(mesh.vertices.size());
    }
};
struct Tree { V3 base; float height, radius, seed; U32 tint; bool trackside{true}; };
void crown(Builder&,Tree,bool);
Scenery bathurst(const Track&,const std::filesystem::path& assets);
}
