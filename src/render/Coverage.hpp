#pragma once
#include "world/Scenery.hpp"

namespace autodromo {
// Every sightline starts above the rendered height field, even in a
// low door mirror. A camera that fails either bound uses frustum culling
// alone. Test the near plane as well as the eye to exclude clipped ground.
inline V4 occlusionDomain(const FrameData& f,V4 limits,const V4* cells) {
    if(!cells) return {};
    auto eye=xyz(f.eyeTime);
    float dy=std::max(std::abs(eye.y-limits.z),std::abs(eye.y-limits.w));
    // Include half the tile diagonal to bound the distance to its LOD
    // center. The whole ray must stay on the continuous 5 m grid.
    constexpr float reach=float(OcclusionRadius)+.708f*float(TileMeters);
    if(square(dy)+square(reach)>square(float(FullDetailRadius)-1.f)) return {};
    V3 lo=eye,hi=eye;
    for(float x:{-1.f,1.f}) for(float y:{-1.f,1.f}) {
        V4 p=f.inverseVP*V4{x,y,1,1};
        if(!(p.w>0)) return {};
        V3 corner=xyz(p)/p.w;
        lo=simd_min(lo,corner);
        hi=simd_max(hi,corner);
    }
    auto cell=[&](V3 p) {return V2{p.x-limits.x,p.z-limits.y}/float(CellMeters);};
    auto a=cell(lo-.05f),b=cell(hi+.05f);
    if(!(a.x>=0 && a.y>=0 && b.x<float(CellsAcross) && b.y<float(CellsAlong))) return {};
    for(int z=int(a.y);z<=int(b.y);++z) for(int x=int(a.x);x<=int(b.x);++x)
        if(cells[z*CellsAcross+x].w>=lo.y-.05f) return {};
    return {limits.x,limits.y,1.f/float(CellMeters),float(OcclusionRadius)};
}

// A discard in a fragment function restricts early hidden-surface removal
// even when most triangles never take that branch. Separate index ranges at
// load time. Same vertex data, LOD bounds and contiguous reflection ranges.
inline bool needsCoverage(U32 tag) {
    auto material=tag&65535;
    return material==Wire || material==Leaves || material==Bough || material==Deck;
}
template<class Mask>
inline U32 partitionTriangles(Mesh& mesh,U32 begin,U32 count,Mask mask) {
    U32 end=begin+count;
    auto cutout=[&](U32 i){return mask(mesh.vertices[mesh.indices[i]].tag);};
    while(begin<end) {
        if(!cutout(begin)) {begin+=3;continue;}
        end-=3;
        if(begin!=end) std::swap_ranges(mesh.indices.begin()+begin,mesh.indices.begin()+begin+3,mesh.indices.begin()+end);
    }
    return end;
}
inline U32 splitCoverage(Mesh& mesh,U32 begin,U32 count) {
    return partitionTriangles(mesh,begin,count,needsCoverage);
}
inline CoverageLayout groupCoverage(Scenery& world) {
    std::array<std::vector<Batch>,WorldGroups> batches;
    batches[OpaqueWorld].reserve(world.batches.size());
    for(auto b:world.batches) {
        U32 end=b.first+b.count;
        auto masks=splitCoverage(world.mesh,b.first,b.count);
        auto wire=partitionTriangles(world.mesh,masks,end-masks,[](U32 tag){return tag==Wire;});
        auto emit=[&](WorldGroup group,U32 first,U32 limit) {
            if(limit==first) return;
            // An unresolved net fades completely by 78 m. The visibility
            // kernel measures distance to the batch centre, hence the radius.
            float far=group==WireWorld?std::min(b.maxDistance,float(WireRange)+b.sphere.w):b.maxDistance;
            batches[group].push_back({b.sphere,first,limit-first,b.minDistance,far});
        };
        emit(OpaqueWorld,b.first,masks);
        emit(MaskedWorld,masks,wire);
        emit(WireWorld,wire,end);
    }
    world.batches.clear();
    CoverageLayout layout{};
    U32 cursor=0;
    for(U32 group=0;group<WorldGroups;++group) {
        layout.first[group]=U32(world.batches.size());
        layout.base[group]=cursor;
        for(const auto& b:batches[group]) cursor+=b.count;
        world.batches.insert(world.batches.end(),batches[group].begin(),batches[group].end());
    }
    layout.first[WorldGroups]=U32(world.batches.size());
    return layout;
}
// The probe and dynamic sun map move through a small part of the circuit.
// Keep the original draw order. Exact LOD tests always run at the real
// point of interest, including the frame in which a batch enters range.
class LocalLightRanges {
    static constexpr float travel=48.f;
    std::span<const Batch> scene_;
    std::vector<Batch> near_;
    V3 center_{};
    bool valid_{};
public:
    static constexpr float probeRadius=68.f,shadowRadius=94.f;
    // The immutable scenery owns the source ranges for the whole session.
    void bind(std::span<const Batch> scene) {
        scene_=scene;
        near_.reserve(scene.size());
        valid_=false;
    }
    std::span<const Batch> around(V3 point) {
        if(valid_ && simd_distance_squared(center_,point)<=travel*travel) return near_;
        center_=point;
        valid_=true;
        near_.clear();
        for(const Batch& batch:scene_) {
            float radius=batch.sphere.w;
            if(radius>310.f) continue;
            // Allow the full travel radius and one centimetre for rounding.
            float reach=radius+std::max(probeRadius,shadowRadius)+travel+.01f;
            if(simd_distance_squared(xyz(batch.sphere),point)<=reach*reach) near_.push_back(batch);
        }
        return near_;
    }
};

// A road strip can span both sides of a camera and cover hundreds of metres.
// Keep its original distance anchor for LOD transitions and use tighter
// sub-ranges for the per-view culler. Shadow and probe draws retain the
// original contiguous batches. Vertex and index storage is unchanged.
struct VisibilityRange {
    Batch source;
    V4 center,extent;
};
static_assert(sizeof(VisibilityRange)==64);
struct CameraBounds {
    static constexpr U32 maxTriangles=512;
    CoverageLayout layout{};
    std::vector<VisibilityRange> ranges;
    CameraBounds(const Scenery& scene,CoverageLayout groups):layout(groups) {
        ranges.reserve(scene.batches.size()+scene.mesh.indices.size()/(3*maxTriangles));
        for(unsigned group=0;group<WorldGroups;++group) {
            layout.first[group]=U32(ranges.size());
            for(U32 i=groups.first[group];i<groups.first[group+1];++i) {
                const auto& b=scene.batches[i];
                for(U32 first=b.first;first<b.first+b.count;first+=3*maxTriangles) {
                    auto end=std::min(b.first+b.count,first+3*maxTriangles);
                    V3 lo=scene.mesh.vertices[scene.mesh.indices[first]].position(),hi=lo;
                    float pad=.05f;
                    for(U32 j=first;j<end;++j) {
                        auto& v=scene.mesh.vertices[scene.mesh.indices[j]];
                        lo=simd_min(lo,v.position());
                        hi=simd_max(hi,v.position());
                        if(v.tag==Flag) pad=.36f;
                        if(v.tag==Bough) pad=std::max(pad,.07f);
                    }
                    ranges.push_back({{b.sphere,first,end-first,b.minDistance,b.maxDistance},
                                      vec4((hi+lo)*.5f,1),vec4((hi-lo)*.5f+pad,0)});
                }
            }
        }
        layout.first[WorldGroups]=U32(ranges.size());
    }
};
}
