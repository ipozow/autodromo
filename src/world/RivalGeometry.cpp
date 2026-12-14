#include "RivalGeometry.hpp"
#include <bit>
#include <limits>

namespace autodromo {
namespace {
constexpr U32 missing=std::numeric_limits<U32>::max();
struct Cell {
    std::uint64_t key;
    U32 closest{missing};
    float error;
};
IndexRange reduce(Mesh& mesh,U32 exterior,float metres) {
    // Cluster only within a material and a rigid part. A brake disc may
    // occupy the same cell as the rim and still rotate independently.
    const auto count=mesh.vertices.size();
    const size_t capacity=std::bit_ceil(std::max<size_t>(16,count*2));
    std::vector<Cell> table(capacity);
    std::vector<U32> slots(count,missing);
    for(U32 j=0;j<exterior;++j) {
        U32 i=mesh.indices[j];
        if(slots[i]!=missing) continue;
        auto& v=mesh.vertices[i];
        auto p=v.position()/metres;
        V3 q{std::round(p.x),std::round(p.y),std::round(p.z)};
        // Pack the signed grid coordinates, material and rig attachment
        // into one key. Reject a future model outside the supported range.
        if(std::max({std::abs(q.x),std::abs(q.y),std::abs(q.z)})>511.f) throw std::runtime_error("Auto fuera de la escala de carrera");
        auto key=std::uint64_t(v.tag)<<30 | U32(q.x+512)<<20 | U32(q.y+512)<<10 | U32(q.z+512);
        auto hash=(key^(key>>29))*0x9E3779B97F4A7C15ULL;
        U32 slot=U32((hash^(hash>>22))&(capacity-1));
        while(table[slot].closest!=missing && table[slot].key!=key) slot=U32((slot+1)&(capacity-1));
        slots[i]=slot;
        auto& cell=table[slot];
        float error=simd_length_squared(p-q);
        // Retain real normals, paint, UVs and baked occlusion at the
        // representative vertex. Tie breaking is deterministic.
        if(cell.closest==missing || error<cell.error || (error==cell.error && i<cell.closest))
            cell={key,i,error};
    }
    U32 begin=U32(mesh.indices.size());
    auto remap=[&](U32 i){return table[slots[mesh.indices[i]]].closest;};
    for(U32 j=0;j<exterior;j+=3) {
        auto a=remap(j),b=remap(j+1),c=remap(j+2);
        if(a==b || b==c || a==c) continue;
        mesh.indices.push_back(a);mesh.indices.push_back(b);mesh.indices.push_back(c);
    }
    return {begin,U32(mesh.indices.size())-begin};
}
}
RivalGeometry RivalGeometry::append(Mesh& mesh) {
    auto exterior=mesh.cabinFirst?mesh.cabinFirst:U32(mesh.indices.size());
    mesh.indices.reserve(mesh.indices.size()+exterior);
    return {reduce(mesh,exterior,.033f),reduce(mesh,exterior,.096f)};
}
}
