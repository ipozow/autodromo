#include "BakeOcclusion.hpp"
#include "world/Scenery.hpp"
#include <dispatch/dispatch.h>
#include <array>
#include <limits>

namespace autodromo {
namespace {

struct Face {
    V3 a,ab,ac,center;
    U32 node,material,ordinal,color;
};
struct Ray {
    V3 origin,dir,inv;
    U32 node,material;
    float closest,minimum;
    U32 hitColor{};
};
struct Bounds {
    V3 lo{1e10f,1e10f,1e10f},hi{-1e10f,-1e10f,-1e10f};
    void expand(V3 point) {
        lo=simd_min(lo,point);
        hi=simd_max(hi,point);
    }
    bool hit(const Ray& ray) const {
        auto a=(lo-ray.origin)*ray.inv,b=(hi-ray.origin)*ray.inv;
        return std::max(0.f,simd_reduce_max(simd_min(a,b)))<=
               std::min(ray.closest,simd_reduce_min(simd_max(a,b)));
    }
};
struct Node {
    Bounds bounds;
    U32 first,count,child;
};
template<bool track>
class Occluders {
    static constexpr unsigned samples=track?40u:48u;
    static constexpr float reach=track?5.4f:.43f;
    std::vector<Face> faces;
    std::vector<Node> nodes;
    U32 build(U32 first,U32 count) {
        U32 i=U32(nodes.size());
        Node node{{},first,count,0};
        Bounds centers;
        for(U32 j=first;j<first+count;++j) {
            auto& f=faces[j];
            node.bounds.expand(f.a);
            node.bounds.expand(f.a+f.ab);
            node.bounds.expand(f.a+f.ac);
            centers.expand(f.center);
        }
        nodes.push_back(node);
        if(count<=6) return i;
        auto d=centers.hi-centers.lo;
        unsigned axis=d.y>d.x?1:0;
        if(d.z>d[axis]) axis=2;
        auto start=faces.begin()+first;
        std::nth_element(start,start+count/2,start+count,[axis](const Face& a,const Face& b){
            float x=a.center[axis],y=b.center[axis];
            return x==y?a.ordinal<b.ordinal:x<y;
        });
        build(first,count/2);
        auto right=build(first+count/2,count-count/2);
        nodes[i].child=right;
        return i;
    }
    static void test(const Face& f,Ray& ray) {
        // Moving parts keep only their own local occlusion as they rotate.
        if(ray.node!=Body && f.node!=ray.node) return;
        if(ray.node==Body && f.node>=UpperLeft) return; // authored in joint space
        if(ray.material==Cockpit && f.material==Deck) return;
        auto p=simd_cross(ray.dir,f.ac);
        float det=simd_dot(f.ab,p);
        if(std::abs(det)<1e-10f) return;
        auto v=ray.origin-f.a;
        float u=simd_dot(v,p)/det;
        if(u<0 || u>1) return;
        auto q=simd_cross(v,f.ab);
        float w=simd_dot(ray.dir,q)/det;
        if(w<0 || u+w>1) return;
        float t=simd_dot(f.ac,q)/det;
        if(t>ray.minimum && t<ray.closest) {
            ray.closest=t;
            if constexpr(track) ray.hitColor=f.color;
        }
    }
    void cast(U32 index,Ray& ray) const {
        const Node& node=nodes[index];
        if(!node.bounds.hit(ray)) return;
        if(node.child) {
            cast(index+1,ray);
            cast(node.child,ray);
        } else {
            for(U32 j=node.first;j<node.first+node.count;++j) test(faces[j],ray);
        }
    }
public:
    std::array<V3,samples> directions;
    explicit Occluders(const Mesh& mesh,const Scenery* course=nullptr) {
        faces.reserve(mesh.indices.size()/3);
        size_t batch=0;
        for(U32 i=0;i<mesh.indices.size();i+=3) {
            if constexpr(track) {
                // Do not include the remote DEM or overlap two versions of the
                // same piece of terrain. Transparent cards cannot occlude a ray
                // as if their entire rectangular support were opaque.
                while(i>=course->batches[batch].first+course->batches[batch].count) ++batch;
                if((i>=course->firstRidge && i<course->firstRidge+course->ridgeIndices) ||
                   course->batches[batch].minDistance>0) continue;
            }
            const auto& v=mesh.vertices[mesh.indices[i]];
            U32 mat=v.tag&65535;
            if(mat==Glass) continue;
            if constexpr(track) {
                if(mat==Leaves || mat==Bough || mat==Flag || mat==Wire || mat==Water ||
                   mat==Sign || mat==Stripe || mat==TrackClock || mat==PitNumber) continue;
            }
            auto a=v.position(),b=mesh.vertices[mesh.indices[i+1]].position();
            auto c=mesh.vertices[mesh.indices[i+2]].position();
            // The asphalt colour bytes carry tyre-line data, not a pigment.
            U32 reflectance=mat==Road?0x474648u:mat==BuildingGlass?0x243442u:v.rgb;
            faces.push_back({a,b-a,c-a,(a+b+c)/3,v.tag>>16,mat,i,reflectance});
        }
        if(!faces.empty()) build(0,U32(faces.size()));
        for(unsigned i=0;i<samples;++i) {
            float r=(i+.5f)/samples,theta=2.39996323f*i;
            directions[i]={std::sqrt(r)*std::cos(theta),std::sqrt(r)*std::sin(theta),std::sqrt(1-r)};
        }
    }
    U32 occlusion(const Vertex& v,V3* bounce=nullptr) const {
        U32 mat=v.tag&65535;
        if(nodes.empty() || mat==Glass || mat==Screen || mat==LapDisplay || mat==Mirror || mat==HeadLight || mat==RearLight ||
           mat==StopLight || mat==ReverseLight) return 0;
        if constexpr(track) {
            if(mat==Leaves || mat==Bough || mat==Flag || mat==Wire || mat==Water ||
               mat==Trunk || mat==Luminaire || mat==MarshalBoard || mat==TrackClock || mat==PitNumber || mat==Lamp ||
               mat==Banner || mat==DistanceBoard || mat==Sign ||
               mat==Pasture || (v.rgb>>24)>200) return 0;
        }
        auto n=v.normal();
        auto x=unit(simd_cross(n,std::abs(n.y)>.97f?V3{1,0,0}:V3{0,1,0}));
        auto y=simd_cross(n,x);
        auto node=v.tag>>16;
        // The bodywork bias would skip the small gap under a stitch.
        // Keep it on the wheel's broad switches and their printed symbols.
        bool fabric=node==Steering && (mat==Suede || mat==Nappa || mat==Braid);
        bool fine=!track && ((node>=ForeLeft && node<=ThumbRight) || fabric);
        float bias=fine?.00012f:(track?.028f:.002f);
        float cutoff=fine?.00004f:.0005f;
        float total=0;
        for(V3 d:directions) {
            V3 dir=x*d.x+y*d.y+n*d.z;
            V3 inv;
            for(int k=0;k<3;++k) inv[k]=1.f/(std::abs(dir[k])<1.e-9f?std::copysign(1.e-9f,dir[k]):dir[k]);
            Ray ray{v.position()+n*bias,dir,inv,node,mat,reach,cutoff};
            cast(0,ray);
            float attenuation=1-ray.closest/reach;
            if constexpr(track) {
                // Cosine-distributed rays already account for projected area.
                // Weight a single diffuse exchange by distance and estimate
                // incident colour in linear light. Runtime sky and sun energy
                // remain separate so the result follows rain and sunset.
                if(attenuation>0 && ray.hitColor) {
                    U32 c=ray.hitColor;
                    V3 albedo=V3{float((c>>16)&255),float((c>>8)&255),float(c&255)}/255.f;
                    V3 linear=albedo*(albedo*(albedo*.305306f+.682171f)+.012523f);
                    *bounce+=linear*(attenuation/samples);
                }
                attenuation*=attenuation;
            }
            // Soften the nearest contacts between the overlapping fabric layers.
            else if(fine) attenuation*=.65f+.35f*saturate(ray.closest/.002f);
            total+=attenuation;
        }
        // Windows and long structural panels have vertices at their frames.
        // Interpolating full contact darkness through the entire span would
        // erase reflected sky and bounced light in the middle of the panel.
        if constexpr(track) {
            if(mat==BuildingGlass) total*=.17f;
            else if(mat==Matte) total*=.58f;
            else if(mat==WallPaint || mat==Barrier || mat==LetteredBarrier || mat==Concrete || mat==Rail) total*=.78f;
        }
        return U32(std::round(255.f*saturate(total/samples)));
    }
};
}
void bakeOcclusion(Mesh& mesh) {
    mesh.validate();
    Occluders<false> scene(mesh);
    auto* occluders=&scene;
    auto* out=mesh.vertices.data();
    dispatch_apply(mesh.vertices.size(),dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t i){
        auto& v=out[i];
        v.rgb=(v.rgb&0xffffffu)|(occluders->occlusion(v)<<24);
    });
}

std::vector<simd_uchar4> bakeTrack(const Scenery& scene) {
    const auto& mesh=scene.mesh;
    Occluders<true> bvh(mesh,&scene);
    auto* light=&bvh;
    std::vector<simd_uchar4> result(mesh.vertices.size());
    auto* out=result.data();
    auto* vertices=mesh.vertices.data();
    size_t count=mesh.vertices.size();
    // Neighbouring rays hit similar parts of the static BVH.
    constexpr size_t block=256;
    dispatch_apply((count+block-1)/block,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t tile){
        for(size_t i=tile*block;i<std::min((tile+1)*block,count);++i) {
            V3 bounce{};
            auto shade=light->occlusion(vertices[i],&bounce);
            auto channel=[](float x) {return static_cast<unsigned char>(.5f+255.f*std::sqrt(saturate(x)));};
            out[i]={channel(bounce.x),channel(bounce.y),channel(bounce.z),static_cast<unsigned char>(shade)};
        }
    });
    return result;
}
}
