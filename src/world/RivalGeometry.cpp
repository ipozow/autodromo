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
bool insideDeckOpening(const Vertex& v) {
    return std::abs(v.x)<.70f && v.z>-.60f && v.z<1.30f;
}
// The dashboard map is an orthographic height field. In body space it is
// fixed, even as the camera moves with the suspension. Moving joints keep
// every triangle. The helmet is already clipped by the vertex function.
IndexRange dashboard(Mesh& mesh,U32 exterior,U32 total) {
    constexpr V3 lo=V3{-DashHalfWidth,DashLow,DashFront}/1000.f-.014f;
    constexpr V3 hi=V3{DashHalfWidth,DashHigh,DashBack}/1000.f+.014f;
    U32 first=U32(mesh.indices.size());
    for(U32 i=exterior;i<total;i+=3) {
        auto vertex=[&](U32 j)->const Vertex& {return mesh.vertices[mesh.indices[i+j]];};
        auto part=vertex(0).tag>>16;
        if(part==Helmet) continue;
        if(part==Body) {
            auto a=vertex(0).position(),b=vertex(1).position(),c=vertex(2).position();
            if(simd_any(simd_max(a,simd_max(b,c))<lo) || simd_any(simd_min(a,simd_min(b,c))>hi)) continue;
        }
        mesh.indices.insert(mesh.indices.end(),{mesh.indices[i],mesh.indices[i+1],mesh.indices[i+2]});
    }
    return {first,U32(mesh.indices.size())-first};
}
CabinGeometry facingForward(Mesh& mesh,U32 exterior,U32 total) {
    CabinGeometry cabin;
    if(exterior==total) return cabin;
    for(auto& bounds:cabin.behind) bounds={{99,99,99},{-99,-99,-99}};
    cabin.solid.first=U32(mesh.indices.size());
    for(U32 i=mesh.glassCount;i<total;i+=3) {
        auto at=[&](U32 j)->const Vertex& {return mesh.vertices[mesh.indices[i+j]];};
        auto& v=at(0);
        auto part=v.tag>>16;
        if(part==Helmet) continue;  // clipped in the onboard vertex function
        if((v.tag&65535)==Deck && insideDeckOpening(v) &&
           insideDeckOpening(at(1)) && insideDeckOpening(at(2))) continue;
        if(part!=Body || std::min({v.z,at(1).z,at(2).z})>.81f) {
            auto it=std::find(cabin.parts.begin(),cabin.parts.end(),part);
            if(it!=cabin.parts.end()) {
                auto& bounds=cabin.behind[it-cabin.parts.begin()];
                for(U32 k=0;k<3;++k) {
                    auto p=at(k).position();
                    bounds.lo=simd_min(bounds.lo,p);
                    bounds.hi=simd_max(bounds.hi,p);
                }
                continue;
            }
        }
        for(U32 k=0;k<3;++k) {
            auto index=mesh.indices[i+k];
            mesh.indices.push_back(index);
        }
    }
    U32 end=U32(mesh.indices.size());
    // Keep original primitive order for overlapping faces and instrument
    // text. The cut-out roof is the last part of the source exterior.
    auto first=cabin.solid.first;
    U32 deck=first;
    while(deck<end && !needsCoverage(mesh.vertices[mesh.indices[deck]].tag)) deck+=3;
    U32 tail=deck;
    while(tail<end && needsCoverage(mesh.vertices[mesh.indices[tail]].tag)) tail+=3;
    std::rotate(mesh.indices.begin()+deck,mesh.indices.begin()+tail,mesh.indices.end());
    cabin.deck={end-(tail-deck),tail-deck};
    cabin.solid.count=cabin.deck.first-first;
    return cabin;
}
DoorGeometry rearQuarter(Mesh& mesh,IndexRange medium,float side) {
    DoorGeometry door;
    for(auto& b:door.outside) b={{99,99,99},{-99,-99,-99}};
    door.flank.first=U32(mesh.indices.size());
    for(U32 i=medium.first;i<medium.first+medium.count;i+=3) {
        auto& a=mesh.vertices[mesh.indices[i]];
        auto part=a.tag>>16;
        auto point=[&](unsigned j) {return mesh.vertices[mesh.indices[i+j]].position();};
        auto keep=[&] {
            for(unsigned j=0;j<3;++j) {
                auto index=mesh.indices[i+j];
                mesh.indices.push_back(index);
            }
        };
        unsigned slot=0;
        if(part==Body) {
            if(std::max({point(0).z,point(1).z,point(2).z})>-.73f) {
                if(std::max({side*point(0).x,side*point(1).x,side*point(2).x})>.356f) {
                    keep();
                    continue;
                }
                slot=1;
            }
        } else {
            if(part==(side<0?RearLeft:RearRight) || part==(side<0?HubRearLeft:HubRearRight)) {
                keep();
                continue;
            }
            auto it=std::find(door.parts.begin()+2,door.parts.end(),part);
            if(it==door.parts.end()) {
                keep();
                continue;
            }
            slot=unsigned(it-door.parts.begin());
        }
        auto& b=door.outside[slot];
        for(unsigned j=0;j<3;++j) {
            b.lo=simd_min(b.lo,point(j));
            b.hi=simd_max(b.hi,point(j));
        }
    }
    door.flank.count=U32(mesh.indices.size())-door.flank.first;
    return door;
}
enum class Detail { passenger, roadDriver, close, medium, reflected, distant };
IndexRange reduce(Mesh& mesh,U32 exterior,U32 total,Detail detail) {
    const bool distant=detail==Detail::distant,driver=detail==Detail::roadDriver;
    const bool passenger=detail==Detail::passenger || driver;
    const bool close=detail==Detail::close;
    const float metres=distant?.096f:detail==Detail::reflected?.057f:close?.018f:.033f;
    // Cluster only within a material and a rigid part. A brake disc may
    // occupy the same cell as the rim and still rotate independently.
    const auto count=mesh.vertices.size();
    const U32 first=passenger?exterior:0,end=distant?exterior:total;
    if(first==end) return {};
    const size_t capacity=std::bit_ceil(std::max<size_t>(16,count*2));
    std::vector<Cell> table(capacity);
    std::vector<U32> slots(count,missing);
    for(U32 j=first;j<end;++j) {
        U32 i=mesh.indices[j];
        if(slots[i]!=missing) continue;
        auto& v=mesh.vertices[i];
        if(v.undertray()) continue;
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
        if(close) {
            // Keep stamped panels and their narrow dark shut lines in
            // register. The bonnet gasket stands only 1.7 mm proud of
            // the fender, far less than the clustering grid.
            auto mat=v.tag&65535;
            if(part==Helmet || mat==Glass || mat==Paint ||
               (part==Body && mat==Matte && v.y>.52f && v.z<-.89f)) continue;
            if(j>=exterior) cellSize=part==Body?.038f:.024f;
        }
        if(passenger) {
            if(part==Helmet || (v.tag&65535)==Screen || (v.tag&65535)==LapDisplay) continue;
            cellSize=part==Body?.017f:part==Steering?.010f:.012f;
            if(driver && part!=Steering) cellSize=part==Body?.045f:.027f;
        }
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
    for(U32 j=first;j<end;j+=3) {
        if(mesh.vertices[mesh.indices[j]].undertray()) continue;
        auto a=remap(mesh.indices[j]),b=remap(mesh.indices[j+1]),c=remap(mesh.indices[j+2]);
        if(a==b || b==c || a==c) continue;
        auto material=mesh.vertices[a].tag&65535;
        if(!passenger && (material==Screen || material==LapDisplay)) continue;
        if(!distant && material==Deck && insideDeckOpening(mesh.vertices[a]) && insideDeckOpening(mesh.vertices[b]) && insideDeckOpening(mesh.vertices[c]))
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
bool CabinGeometry::usable(const FrameData& frame) const {
    if(!solid.count || simd_reduce_max(simd_max(frame.panels,frame.tyres))>0) return false;
    // w <= 0 is behind the eye in a perspective projection. Test the
    // maximum w over each box after its own steering/rotation transform.
    // Leave room for the tyre contact patch and floating-point roundoff.
    auto w=simd_transpose(frame.vp).columns[3];
    for(size_t i=0;i<parts.size();++i) {
        auto [lo,hi]=behind[i];
        if(lo.x>hi.x) continue;
        V4 row=simd_transpose(frame.model[parts[i]])*w;
        float maximum=simd_reduce_add(simd_max(lo*xyz(row),hi*xyz(row)))+row.w;
        if(!(maximum<-.10f)) return false;
    }
    return true;
}
bool DoorGeometry::usable(const FrameData& frame) const {
    if(!flank.count || simd_reduce_max(simd_max(frame.panels,frame.tyres))>0) return false;
    // A sliver can grow on head motion, especially under roll. Check all
    // omitted groups against the real reflected frustum every frame.
    for(unsigned i=0;i<parts.size();++i) {
        const auto& b=outside[i];
        if(b.lo.x>b.hi.x) continue;
        auto matrix=simd_transpose(frame.model[parts[i]]);
        bool clipped=false;
        for(unsigned plane:{5u,0u,1u}) {
            auto local=matrix*frame.planes[plane];
            float far=simd_reduce_add(simd_max(b.lo*xyz(local),b.hi*xyz(local)))+local.w;
            if(far<(i<2?-.014f:-.105f)) {clipped=true;break;}
        }
        if(!clipped) return false;
    }
    return true;
}
RivalGeometry RivalGeometry::append(Mesh& mesh) {
    auto exterior=mesh.cabinFirst?mesh.cabinFirst:U32(mesh.indices.size());
    mesh.indices.reserve(mesh.indices.size()*2+exterior);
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
    U32 total=U32(mesh.indices.size());
    auto layers=[&](Detail detail,IndexRange& glazing,IndexRange& roof) {
        auto range=reduce(mesh,exterior,total,detail);
        U32 end=range.first+range.count,start=range.first;
        while(start<end && (mesh.vertices[mesh.indices[start]].tag&65535)==Glass) start+=3;
        glazing={range.first,start-range.first};
        auto deck=splitCoverage(mesh,start,end-start);
        roof={deck,end-deck};
        return range;
    };
    auto medium=result.medium=layers(Detail::medium,result.glazing,result.deck);
    result.close=layers(Detail::close,result.closeGlass,result.closeDeck);
    result.reflected=layers(Detail::reflected,result.reflectedGlass,result.reflectedDeck);
    result.cabin=facingForward(mesh,exterior,medium.first);
    result.cabin.dashboard=dashboard(mesh,exterior,total);
    result.passenger=reduce(mesh,exterior,medium.first,Detail::passenger);
    result.roadDriver=reduce(mesh,exterior,medium.first,Detail::roadDriver);
    // The normal roof shader discards a rectangle for the glass. Cull
    // only complete triangles strictly inside it, in the original order.
    result.roadRoof.first=U32(mesh.indices.size());
    for(U32 j=mesh.glassCount;j<exterior;j+=3) {
        auto a=mesh.indices[j],b=mesh.indices[j+1],c=mesh.indices[j+2];
        if((mesh.vertices[a].tag&65535)!=Deck) continue;
        if(insideDeckOpening(mesh.vertices[a]) && insideDeckOpening(mesh.vertices[b]) && insideDeckOpening(mesh.vertices[c])) continue;
        mesh.indices.insert(mesh.indices.end(),{a,b,c});
    }
    result.roadRoof.count=U32(mesh.indices.size())-result.roadRoof.first;
    result.doors[0]=rearQuarter(mesh,medium,-1.f);
    result.doors[1]=rearQuarter(mesh,medium,1.f);
    result.distant=reduce(mesh,exterior,medium.first,Detail::distant);
    return result;
}
}
