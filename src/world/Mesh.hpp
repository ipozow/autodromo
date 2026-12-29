#pragma once
#include "core/Math.hpp"
#include "render/Materials.h"
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace autodromo {
using U32 = std::uint32_t;
struct Vertex {
    float x,y,z, nx,ny,nz, u,v;
    U32 tag, rgb; // high byte of rgb stores occlusion (0 = unoccluded)
    V3 position() const { return {x,y,z}; }
    V3 normal() const { return {nx,ny,nz}; }
    bool undertray() const {return (tag>>16)==Body && u==float(FloorPan);}
};
static_assert(sizeof(Vertex)==40 && std::is_trivially_copyable_v<Vertex>);
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<U32> indices;
    U32 glassCount{}; // prefix of the exterior with optical transmission
    U32 cabinFirst{}; // start index of the interior, zero if absent
    void validate() const;
    void save(const std::filesystem::path& file) const;
    static Mesh load(const std::filesystem::path& file);
};
struct SurfaceStyle {
    Material material;
    U32 color;
    Part part{Static};
};

class Builder {
public:
    Mesh mesh;
    U32 vertex(V3 p, V3 n, SurfaceStyle style, V2 uv = V2{0,0});
    void tri(U32 a, U32 b, U32 c) {
        mesh.indices.insert(mesh.indices.end(),{a,b,c});
    }
    void quad(V3 a, V3 b, V3 c, V3 d, SurfaceStyle style, V3 normal=V3{0,0,0},
              V2 uvStart=V2{0,0}, V2 uvEnd=V2{1,1});
    void box(V3 center,V3 size,SurfaceStyle style);
    void orientedBox(V3 center,V3 dx,V3 dy,V3 dz,SurfaceStyle style);
    void beam(V3 a, V3 b, float width, float depth, SurfaceStyle style, V3 up=V3{0,1,0});
    void tube(V3 a, V3 b, float r, SurfaceStyle style, int segments=12, bool closed=true);
    void ring(V3 center, V3 axis, float major, float minor, SurfaceStyle style, int segments=48, int sides=8);
    // Tessellate a parametric surface using analytic positions and finite-difference normals.
    template<class Eval>
    void patch(int cols, int rows, Eval position, V3 outside, SurfaceStyle style, V2 tile=V2{1,1}) {
        U32 start = U32(mesh.vertices.size());
        float du=.25f/cols, dv=.25f/rows;
        for(int j=0;j<=rows;++j) for(int i=0;i<=cols;++i) {
            float u=float(i)/cols, v=float(j)/rows;
            V3 tangent = position(saturate(u+du),v) - position(saturate(u-du),v);
            V3 bitangent = position(u,saturate(v+dv)) - position(u,saturate(v-dv));
            V3 n = unit(simd_cross(tangent,bitangent),unit(outside));
            if(simd_dot(n,outside)<0) n=-n;
            vertex(position(u,v),n,style,V2{u,v}*tile);
            if(i==cols || j==rows) continue;
            U32 a = start + j*(cols+1)+i, b = a+1, d = a+cols+1, c=d+1;
            tri(a,b,c); tri(a,c,d);
        }
    }
};
}
