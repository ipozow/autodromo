#pragma once
#include "world/Scenery.hpp"

namespace autodromo {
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
}
