#pragma once
#include "world/Scenery.hpp"
#include <bit>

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
// A cube face accepts signed depth >= |x| and |y| in face coordinates.
// Its four side planes have unnormalised length sqrt(2). Keep both faces
// at a seam and all six when the eye is inside the bound. Radius already
// includes the animation travel of flexible objects.
inline unsigned probeFaces(V3 delta,float radius) {
    // Use only transverse components in each pair of planes. When
    // a sphere extends behind the eye its centre's depth can be the
    // dominant coordinate and must not reject the opposite face.
    V3 a=simd_abs(delta);
    V3 limit=simd_max(V3{-radius,-radius,-radius},simd_max(a.yzx,a.zxy)-1.41422f*radius)-.003f;
    unsigned mask=0;
    for(unsigned i=0;i<3;++i) {
        mask|=unsigned( delta[i]>=limit[i])<<(2*i);
        mask|=unsigned(-delta[i]>=limit[i])<<(2*i+1);
    }
    return mask;
}
template<class Draw>
inline void probeRuns(unsigned faces,Draw&& emit) {
    while(faces) {
        unsigned first=std::countr_zero(faces),count=std::countr_one(faces>>first);
        emit(first,count);
        faces&=~((1u<<(first+count))-1u);
    }
}
// Reflection of the illuminated pits and gantries. Only one more index
// stream is needed. Share the world vertices, preserve LOD boundaries and
// include the local roof / wall geometry to mask lamps inside a building.
struct VenueMirror {
    std::vector<Batch> batches;
    std::vector<U32> indices;
    explicit VenueMirror(const Mesh& mesh,std::span<const Batch> ranges) {
        for(const auto& range:ranges) {
            if(range.sphere.w>310.f) continue;
            U32 start=U32(indices.size());
            bool lit=false;
            for(U32 at=range.first;at<range.first+range.count;at+=3) {
                const auto& a=mesh.vertices[mesh.indices[at]];
                switch(a.tag&65535) {
                    case Lamp:case MarshalBoard:case BuildingGlass:case Floodlight:
                    case Luminaire:case TrackClock:lit=true;break;
                    case Concrete:case Matte:case Banner:case WorkshopBadge:
                    case PitNumber:case Barrier:case WallPaint:case Guardrail:break;
                    default:continue;
                }
                indices.insert(indices.end(),mesh.indices.begin()+at,mesh.indices.begin()+at+3);
            }
            if(!lit) {indices.resize(start);continue;}
            batches.push_back({range.sphere,start,U32(indices.size())-start,range.minDistance,range.maxDistance});
        }
    }
};

// A road strip can span both sides of a camera and cover hundreds of metres.
// Keep its original distance anchor for LOD transitions and use tighter
// sub-ranges for the per-view culler. Use the same sub-ranges for the sun and local
// reflection probe. Vertex and index storage is unchanged.
struct VisibilityRange {
    Batch source;
    V4 center,extent;
};
static_assert(sizeof(VisibilityRange)==64);
// The probe and dynamic sun map move through a small part of the circuit.
// Keep the original draw order. Exact LOD tests always run at the real
// point of interest, including the frame in which a batch enters range.
template<class T>
class LightCandidates {
    static constexpr float travel=48.f;
    std::span<const T> scene_;
    std::vector<T> near_;
    static const Batch& source(const Batch& b) {return b;}
    static const Batch& source(const VisibilityRange& r) {return r.source;}
    V3 center_{};
    bool valid_{};
public:
    static constexpr float probeRadius=68.f,shadowRadius=94.f;
    // The immutable scenery owns the source ranges for the whole session.
    void bind(std::span<const T> scene) {
        scene_=scene;
        near_.reserve(scene.size());
        valid_=false;
    }
    std::span<const T> around(V3 point) {
        if(valid_ && simd_distance_squared(center_,point)<=travel*travel) return near_;
        center_=point;
        valid_=true;
        near_.clear();
        for(const T& range:scene_) {
            const Batch& batch=source(range);
            float radius=batch.sphere.w;
            if(radius>310.f) continue;
            // Allow the full travel radius and one centimetre for rounding.
            float reach=radius+std::max(probeRadius,shadowRadius)+travel+.01f;
            if(simd_distance_squared(xyz(batch.sphere),point)<=reach*reach) near_.push_back(range);
        }
        return near_;
    }
};

using LocalLightRanges=LightCandidates<Batch>;
using LightBounds=LightCandidates<VisibilityRange>;

// For a box to project onto a cube face its maximum signed depth has
// to reach the nearest absolute value on both transverse axes. Keep
// both faces at a seam, even for a zero-thickness bound.
inline unsigned boxFaces(V3 delta,V3 extent) {
    V3 nearest=simd_max(simd_abs(delta)-extent,V3{});
    V3 threshold=simd_max(nearest.yzx,nearest.zxy)-extent-.003f;
    unsigned faces=0;
    for(unsigned i=0;i<3;++i) {
        faces|=unsigned( delta[i]>=threshold[i])<<(2*i);
        faces|=unsigned(-delta[i]>=threshold[i])<<(2*i+1);
    }
    return faces;
}

// For an orthographic projection the support radius along each light
// axis is independent of depth. Retain a small overlap at the map edge.
struct ShadowBounds {
    V4 x,y,dx,dy;
    explicit ShadowBounds(const M4& light) {
        auto axes=simd_transpose(light);
        x=axes.columns[0];y=axes.columns[1];
        dx=simd_abs(x);dy=simd_abs(y);
    }
    bool sees(const VisibilityRange& b) const {
        return std::abs(simd_dot(b.center,x))<=1.001f+simd_dot(b.extent,dx) &&
               std::abs(simd_dot(b.center,y))<=1.001f+simd_dot(b.extent,dy);
    }
};

// Adjacent patches frequently hit the same subset of the cube. Joining
// only contiguous spans preserves primitive order and depth ties.
template<class Mask,class Draw>
inline void lightRuns(std::span<const VisibilityRange> ranges,Mask&& select,Draw&& draw) {
    U32 first=0,count=0,mask=0;
    for(auto& r:ranges) {
        U32 faces=select(r);
        if(!faces) continue;
        auto& b=r.source;
        if(faces!=mask || first+count!=b.first) {
            if(count) draw(first,count,mask);
            first=b.first;
            count=0;
            mask=faces;
        }
        count+=b.count;
    }
    if(count) draw(first,count,mask);
}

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
                        if(v.tag==PitCrew) pad=std::max(pad,.10f);
                        if(v.tag==Bough) pad=std::max(pad,.07f);
                    }
                    ranges.push_back({{b.sphere,first,end-first,b.minDistance,b.maxDistance},
                                      vec4((hi+lo)*.5f,1),vec4((hi-lo)*.5f+pad,0)});
                }
            }
        }
        layout.first[WorldGroups]=U32(ranges.size());
    }
    // Rear glasses fill only a fraction of the screen. Keep terrain,
    // canopy silhouettes, rival vehicles and every LOD transition. Give
    // paint lines, fences and other small fixtures a shorter optical reach.
    // The closest vertex of a range must be beyond the limit. Retain the
    // original anchor for paired levels and reuse the main index stream.
    static constexpr float nearestRearCut=251.f;
    static float rearReach(U32 material) {
        switch(material&65535) {
            case Water: case Rock: case Grass: case Pasture: case Sandstone: case Leaves:
            case Sign: case Flag: case Banner: case BuildingGlass: return 1.e8f;
            case Road: case Runoff: case Gravel: return 510.f;
            case Matte: case Concrete: return 345.f;
            case Rail: case Guardrail: case Barrier: case LetteredBarrier: case Wire:
            case Stripe: case Kerb: case Reflector: case WallPaint: return nearestRearCut;
            case Bough: case Trunk: return 420.f;
            default:return 485.f;
        }
    }
    void forMirrors(const Mesh& mesh) {
        for(auto& box:ranges) {
            auto& b=box.source;
            if(b.minDistance>0 || b.maxDistance<=nearestRearCut) continue;
            float distance=0;
            for(U32 i=b.first;i<b.first+b.count;i+=3) {
                auto& a=mesh.vertices[mesh.indices[i]];
                distance=std::max(distance,rearReach(a.tag));
                auto id=a.tag&65535;
                // Low curbs, dark fence frames and handrails share a
                // material with structural facades and pedestrian bridges.
                // Keep the long spans even on distant parts of the track.
                if(id==Matte || id==Concrete || id==WallPaint || id==Rail) {
                    auto p=a.position(),q=mesh.vertices[mesh.indices[i+1]].position();
                    auto r=mesh.vertices[mesh.indices[i+2]].position();
                    float span=std::max({simd_distance_squared(p,q),simd_distance_squared(p,r),simd_distance_squared(q,r)});
                    if(span>square(5.1f)) distance=b.maxDistance;
                }
                if(distance>=b.maxDistance) break;
            }
            // A terrain cell is continuous through the rear frustum. Its
            // depth must agree with the occlusion tests at all distances.
            if(distance>=b.maxDistance) continue;
            float radius=simd_length(simd_abs(xyz(b.sphere)-xyz(box.center))+xyz(box.extent));
            b.maxDistance=std::min(b.maxDistance,distance+std::min(radius,b.sphere.w+.4f));
        }
    }
};
}
