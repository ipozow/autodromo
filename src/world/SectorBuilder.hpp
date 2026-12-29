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
    Audience audience;
    std::vector<TrackLamp> lights;
    void fixture(V3 p,V3 axis,V3 energy,float range,float width,float outer=.29f) {
        lights.push_back({vec4(p,square(range)),vec4(simd_normalize(axis),outer),vec4(energy,width)});
    }
    // Split a bank of LEDs into glass panels and a dark mullion. Keep
    // the radiometric centre on the underside of the support arm.
    void projector(V3 p,V3 inward,V3 along,bool warm=false) {
        auto trim=warm?0xFFDCB2u:0xD8EBFFu;
        for(float side:{-1.f,1.f})
            orientedBox(p+along*(.189f*side),inward*.525f,up*.037f,along*.164f,{Floodlight,trim});
        fixture(p-up*.046f,1.13f*inward-up,
                (warm?V3{1,.69f,.39f}:V3{.83f,.927f,1})*34.f,37.f,1.18f,.21f);
    }
    U32 first=0, vertexStart=0;
    // One panel spans four stations, with an intermediate support.
    // Keep the local origin next to the seam even at the end of the lap.
    // V is measured in metres from the crown of each steel corrugation.
    template<class A,class B>
    void guardPanel(A a,B b,V3 n,unsigned index,float side,float front,float back,float center,
                    float halfHeight,float flat) {
        float u=side*float(index%4);
        auto band=[&](float x,float y,float z,float w,U32 color) {
            quad(a(x,center+y),b(x,center+y),b(z,center+w),a(z,center+w),{Guardrail,color},
                 n*(w-y)+up*(z-x),{u,y},{u+side,w});
        };
        band(back,-halfHeight,front,-flat,0x929CA0);
        band(front,-flat,front,flat,steel.color);
        band(front,flat,back,halfHeight,steel.color);
    }
    // The returns at the top of the catch fence lean towards the track.
    // Unfold the UVs along the actual net length to keep the wire pitch
    // and phase continuous through the bend.
    template<class A,class B>
    void fenceReturn(A a,B b,V3 n,float start,float end,float x,float top,
                     float inset,float rise,U32 color) {
        float run=std::hypot(inset,rise);
        quad(a(x,top),b(x,top),b(x-inset,top+rise),a(x-inset,top+rise),
             {Wire,color},n*rise-up*inset,{start,top},{end,top+run});
        float edge=top+rise;
        x-=inset;
        quad(a(x,edge-.012f),b(x,edge-.012f),b(x,edge+.012f),a(x,edge+.012f),dark,n);
    }
    // A marker on a dark bracket. The reflective face is
    // angled into approaching traffic, so it is readable at low eye height.
    void marker(V3 p,V3 n,V3 forward,float side) {
        V3 face=unit(n*.54f-forward);
        V3 dx=simd_cross(face,up);
        orientedBox(p,.069f*dx,up*.099f,face*.019f,dark);
        auto center=p+face*.020f;
        auto w=dx*.051f,h=up*.068f;
        quad(center-w-h,center+w-h,center+w+h,center-w+h,
             {Reflector,side<0?0xF14329U:0xE2E8DFU},face);
    }
    // U stores the ignition step. Zero is the green row, red lamps
    // build from the centre outward in sync with the in-car start tones.
    void startLamp(V3 a,V3 b,float radius,unsigned step) {
        size_t firstVertex=mesh.vertices.size();
        tube(a,b,radius,{Lamp,step?0x472727u:0x42BD81u},14);
        for(size_t i=firstVertex;i<mesh.vertices.size();++i) mesh.vertices[i].u=float(step);
    }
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
            if(mat==PitCrew) margin=std::max(margin,.10f);
            if(mat==Bough) margin=std::max(margin,.07f);
            lo=simd_min(lo,p); hi=simd_max(hi,p);
        }
        batches.push_back({vec4((lo+hi)*.5f,simd_length(hi-lo)*.5f+margin),first,end-first,minDistance,maxDistance});
        first=end;
        vertexStart=U32(mesh.vertices.size());
    }
};
struct Tree { V3 base; float height, radius, seed; U32 tint; bool trackside{true}; };
class Ground;
U32 standTint(const Tree&);
V3 branchSpan(V3 width,V3 root,V3 tip,V3 sight);
void crown(Builder&,Tree,bool,const Ground* field=nullptr);
void marshalPosts(SectorBuilder&,const Track&);
void waterfront(SectorBuilder&);
void teamBay(SectorBuilder&,V3 threshold,V3 outward,float width,float lintel,unsigned index);
Scenery spa(const Track&,const std::filesystem::path& assets);
Scenery bathurst(const Track&,const std::filesystem::path& assets);
}
