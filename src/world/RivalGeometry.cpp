#include "RivalGeometry.hpp"
#include "render/Coverage.hpp"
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
bool emitter(U32 material) {
    return material==HeadLight || material==RearLight || material==StopLight || material==ReverseLight;
}
IndexRange reduce(Mesh& mesh,U32 exterior,float metres,bool distant) {
    // Cluster only within a material and a rigid part. A brake disc may
    // occupy the same cell as the rim and still rotate independently.
    const auto count=mesh.vertices.size();
    const auto end=distant?exterior:U32(mesh.indices.size());
    const size_t capacity=std::bit_ceil(std::max<size_t>(16,count*2));
    std::vector<Cell> table(capacity);
    std::vector<U32> slots(count,missing);
    for(U32 j=0;j<end;++j) {
        U32 i=mesh.indices[j];
        if(slots[i]!=missing) continue;
        auto& v=mesh.vertices[i];
        // A light guide can be only 9 mm wide. Quantising both edges
        // into one cell erases the strip or connects separate lamps.
        // At medium range the wiper arms and wing endplates can
        // fragment in the same way, particularly in the mirrors.
        auto part=v.tag>>16;
        bool fine=part==WiperLeft || part==WiperRight || (part==Body && v.u==float(RearWing));
        if(emitter(v.tag&65535) || (!distant && fine)) continue;
        // The helmet reads as a small bright silhouette through the glass.
        // Use coarser cells for the arms and dashboard, in rig space.
        float cellSize=j<exterior?metres:(part==Helmet?.025f:part==Body?.088f:.053f);
        auto p=v.position()/cellSize;
        V3 q{std::round(p.x),std::round(p.y),std::round(p.z)};
        // Pack the signed grid coordinates, material and rig attachment
        // into one key. Reject a future model outside the supported range.
        if(std::max({std::abs(q.x),std::abs(q.y),std::abs(q.z)})>511.f) throw std::runtime_error("Auto fuera de la escala de carrera");
        auto key=std::uint64_t(v.tag)<<30 | U32(q.x+512)<<20 | U32(q.y+512)<<10 | U32(q.z+512);
        if(j>=exterior) key|=std::uint64_t(1)<<63;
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
    auto remap=[&](U32 i) {
        auto slot=slots[i];
        return slot==missing?i:table[slot].closest;
    };
    // The covered deck has a central opening. Drop triangles completely
    // inside it and leave a margin for clipping at the actual boundary.
    auto inside=[](const Vertex& v){return std::abs(v.x)<.70f && v.z>-.60f && v.z<1.30f;};
    for(U32 j=0;j<end;j+=3) {
        auto a=remap(mesh.indices[j]),b=remap(mesh.indices[j+1]),c=remap(mesh.indices[j+2]);
        if(a==b || b==c || a==c) continue;
        auto material=mesh.vertices[a].tag&65535;
        if(material==Screen || material==LapDisplay) continue;
        if(!distant && material==Deck && inside(mesh.vertices[a]) && inside(mesh.vertices[b]) && inside(mesh.vertices[c]))
            continue;
        if(emitter(material)) {
            // Keep the original light profiles. Omit inward-facing facets
            // of the round lenses, retaining their shoulders in mirrors
            // and at medium range. The tolerance keeps grazing strips.
            float face=material==HeadLight?-1.f:1.f;
            V3 facing=face*V3{mesh.vertices[a].nz,mesh.vertices[b].nz,mesh.vertices[c].nz};
            if((distant?simd_reduce_min(facing):simd_reduce_max(facing))<-.2f) continue;
        }
        mesh.indices.push_back(a);mesh.indices.push_back(b);mesh.indices.push_back(c);
    }
    return {begin,U32(mesh.indices.size())-begin};
}
}
RivalGeometry RivalGeometry::append(Mesh& mesh) {
    auto exterior=mesh.cabinFirst?mesh.cabinFirst:U32(mesh.indices.size());
    mesh.indices.reserve(mesh.indices.size()+exterior);
    RivalGeometry result;
    // Use the same airfoil, mounts and damage as the trackside camera
    // in the interior mirror. Neither vertices nor indices are duplicated.
    for(U32 i=mesh.glassCount;i<exterior;i+=3) {
        const auto& v=mesh.vertices[mesh.indices[i]];
        if((v.tag>>16)!=Body || v.u!=float(RearWing)) {
            if(result.wing.count) break;
            continue;
        }
        if(!result.wing.count) result.wing.first=i;
        result.wing.count+=3;
    }
    auto medium=result.medium=reduce(mesh,exterior,.033f,false);
    U32 end=medium.first+medium.count;
    U32 start=medium.first;
    while(start<end && (mesh.vertices[mesh.indices[start]].tag&65535)==Glass) start+=3;
    result.glazing={medium.first,start-medium.first};
    auto deck=splitCoverage(mesh,start,end-start);
    result.deck={deck,end-deck};
    result.distant=reduce(mesh,exterior,.096f,true);
    return result;
}
}
