#include "Check.hpp"
#include "core/Jobs.hpp"
#include "world/Atmosphere.hpp"
#include "world/Textures.hpp"
#include "world/Scenery.hpp"
#include "world/Lighting.hpp"
#include "world/Ambient.hpp"
#include "render/Coverage.hpp"
#include "render/DriverRig.hpp"
#include "render/Windscreen.hpp"
#include "render/BladePath.h"
#include "render/WaterDrop.h"
#include "sim/Vehicle.hpp"
#include "sim/RoadFilm.h"
#include "../shaders/Damage.h"
#include <algorithm>
#include <fstream>
#include <array>
using namespace autodromo;
// The Metal compiler drops unused material branches per mesh domain. Catch
// any new asset that would be submitted through the other specialization.
bool matchesShader(unsigned material,bool vehicle) {
    switch(Material(material)) {
        case Matte:return true;
        case Paint:case Carbon:case Rubber:case Rim:case Polished:case Glass:case RearLight:
        case HeadLight:case Cockpit:case Seat:case Brake:case Screen:case Mirror:case Deck:
        case Suede:case Nappa:case Braid:case Anodized:case HelmetShell:case Visor:
        case Plate:case StopLight:case ReverseLight:case Grille:case Rotor:case LapDisplay:return vehicle;
        case Road:case Stripe:case Kerb:case Runoff:case Gravel:case Grass:case Rock:case Concrete:
        case Guardrail:case Reflector:case Rail:case Leaves:case Trunk:case Water:case BuildingGlass:case Banner:case Wire:
        case PitCrew:case WorkshopBadge:
        case MarshalBoard:case Luminaire:case Floodlight:case Lamp:case DistanceBoard:case Flag:case Bough:case Pasture:case Sandstone:
        case WallPaint:case Barrier:case LetteredBarrier:case Sign:case TrackClock:case PitNumber:return !vehicle;
        case MaterialCount:break;
    }
    return false;
}
static void illumination(const Scenery& scene) {
    const auto& lamps=scene.lights;
    CHECK(lamps.size()>=20 && lamps.size()<=LampLimit);
    auto grid=lightingGrid(lamps);
    auto& g=*grid;
    unsigned cursor=0;
    for(auto tile:g.tiles) {
        CHECK(tile.first==cursor && tile.count<=10 && tile.first+tile.count<=LampLinks);
        unsigned previous=0;
        for(unsigned i=0;i<tile.count;++i) {
            auto source=g.links[tile.first+i];
            CHECK(source<lamps.size() && (!i || source>previous));
            previous=source;
        }
        cursor+=tile.count;
    }
    unsigned high=0;
    for(unsigned i=0;i<lamps.size();++i) {
        auto& lamp=g.lamps[i];
        CHECK(lamp.axis.y<0 && lamp.axis.w>0 && lamp.axis.w<1);
        CHECK(std::abs(simd_length(xyz(lamp.axis))-1.f)<.0001f);
        CHECK(simd_reduce_min(lamp.power)>0 && lamp.position.w>0);
        high+=lamp.position.w>400;
        // Test the footprint near the boundary. A missed link creates
        // a square cutoff in both the light pool and its wet reflection.
        for(unsigned k=0;k<36;++k) for(float r:{0.f,.47f,.999f}) {
            V2 point=lamp.position.xz+direction(tau*k/36)*r*std::sqrt(lamp.position.w);
            V2 cell=(point-g.domain.xy)*g.domain.z;
            CHECK(simd_reduce_min(cell)>=0 && simd_reduce_max(cell)<LightingSide);
            auto tile=g.tiles[unsigned(cell.y)*LightingSide+unsigned(cell.x)];
            auto* start=g.links+tile.first;
            CHECK(std::find(start,start+tile.count,i)!=start+tile.count);
        }
    }
    unsigned glass=0;
    for(auto& v:scene.mesh.vertices) glass+=v.tag==Floodlight;
    CHECK(high>=20 && glass>=high*8);
}

static void terrainBounds(const Track& track,const Scenery& scene) {
    const auto& grid=scene.terrain;
    if(!track.elevated()) {CHECK(grid.cells.empty());return;}
    CHECK(grid.cells.size()==CellsAcross*CellsAlong);
    // Reconstruct the top of the near terrain from the actual triangles,
    // including shared borders. The skirts have lower duplicate positions.
    constexpr int stride=CellsAcross+1;
    std::vector<float> raw(stride*(CellsAlong+1),-10000.f);
    const auto& m=scene.mesh;
    for(auto& b:scene.batches) if(b.maxDistance==float(FullDetailRadius) && !b.minDistance) {
        CHECK(b.sphere.y>=grid.limits.z && b.sphere.y<=grid.limits.w);
        for(U32 j=b.first;j<b.first+b.count;++j) {
            auto& v=m.vertices[m.indices[j]];
            CHECK(v.tag==Pasture || v.tag==Grass);
            CHECK(std::hypot(v.x-b.sphere.x,v.z-b.sphere.z)<.708f*float(TileMeters));
            int x=int(v.x-grid.limits.x)/CellMeters,z=int(v.z-grid.limits.y)/CellMeters;
            CHECK(x>=0 && x<=CellsAcross && z>=0 && z<=CellsAlong);
            auto& h=raw[z*stride+x];
            h=std::max(h,v.y);
        }
    }
    CHECK(*std::min_element(raw.begin(),raw.end())>-10000.f);
    for(int z=0;z<CellsAlong;++z) for(int x=0;x<CellsAcross;++x) {
        auto cell=grid.cells[z*CellsAcross+x];
        int i=z*stride+x;
        CHECK(cell.w==std::max({raw[i],raw[i+1],raw[i+stride],raw[i+stride+1]}));
        CHECK(cell.x<=cell.w && cell.y<=cell.x && cell.z<=cell.y);
        if(x && z && x<CellsAcross-1 && z<CellsAlong-1 && (z*CellsAcross+x)%107) continue;
        int k=0;
        for(int radius:{1,4,13}) {
            float low=1.e6f;
            for(int a=std::max(0,z-radius);a<=std::min(int(CellsAlong),z+radius+1);++a)
                for(int b=std::max(0,x-radius);b<=std::min(int(CellsAcross),x+radius+1);++b)
                    low=std::min(low,raw[a*stride+b]);
            CHECK(cell[k++]==low);
        }
    }
    FrameData f{};
    auto reach=[&](V3 eye) {
        f.eyeTime=vec4(eye,0);
        f.inverseVP=translation(eye);
        return occlusionDomain(f,grid.limits,grid.cells.data()).w;
    };
    V3 p{grid.limits.x+12.5f,grid.cells[2*CellsAcross+2].w,grid.limits.y+12.5f};
    CHECK(reach(p+V3{0,2,0})==float(OcclusionRadius));
    CHECK(reach(p+V3{0,.8f,0})==0); // near plane clips the occluder
    CHECK(reach(p+V3{-13,2,0})==0);
    CHECK(reach(p+V3{0,900,0})==0); // a coarse tile could intervene
}
static float rayDistance(const Mesh& m,U32 j,V3 eye,V3 ray) {
    V3 a=m.vertices[m.indices[j]].position();
    V3 ab=m.vertices[m.indices[j+1]].position()-a;
    V3 ac=m.vertices[m.indices[j+2]].position()-a;
    V3 n=simd_cross(ray,ac);
    float det=simd_dot(ab,n);
    if(std::abs(det)<1.e-10f) return -1;
    V3 v=eye-a;
    float s=simd_dot(v,n)/det;
    if(s<0 || s>1) return -1;
    V3 w=simd_cross(v,ab);
    float t=simd_dot(ray,w)/det;
    if(t<0 || s+t>1) return -1;
    return simd_dot(ac,w)/det;
}
// The two ends of each Spa plinth face different parts of the track.
// Coplanar belt and concrete faces produced a flickering stripe at speed.
static void grandstandEnds(const Track& road,const Scenery& scene) {
    struct Stand {float station,offset; int bays;};
    constexpr Stand stands[]{{-115,-26,12},{498,-30,8},{741,-36,11},
                             {1104,-39,7},{2209,-32,8},{6556,-27,7}};
    const auto& m=scene.mesh;
    for(auto [station,offset,bays]:stands) {
        auto s=road.at(station);
        for(float side:{-1.f,1.f}) {
            V3 out=xz(s.forward)*side;
            V3 eye=s.world(offset)+V3{0,1.23f,0}-xz(rightOf(s.forward))*2.3f+out*(5.25f*bays+1);
            float belt=2,foundation=2;
            for(auto& b:scene.batches) {
                if(simd_distance(eye,xyz(b.sphere))>b.sphere.w+2) continue;
                for(U32 j=b.first;j<b.first+b.count;j+=3) {
                    auto& v=m.vertices[m.indices[j]];
                    if((v.tag!=WallPaint && v.tag!=Concrete) || simd_dot(out,v.normal())<.999f) continue;
                    float t=rayDistance(m,j,eye,-out);
                    auto& d=v.tag==WallPaint?belt:foundation;
                    if(t>0) d=std::min(d,t);
                }
            }
            CHECK(foundation>.98f && foundation<1.02f);
            CHECK(belt>.85f && belt<foundation-.02f);
        }
    }
}
// Ray-test the actual baked surfaces with the wheel at rest. The timer and
// rear-view mirror must stay clear of the dash padding and mounting hardware.
static bool clearView(const Mesh& m,V3 target) {
    V3 ray=target-pilot::eye;
    for(unsigned j=m.cabinFirst;j<m.indices.size();j+=3) {
        const auto& a=m.vertices[m.indices[j]];
        auto part=a.tag>>16;
        if(part!=Body && part!=Steering) continue;
        float distance=rayDistance(m,j,pilot::eye,ray);
        if(distance>.001f && distance<.9999f) return false;
    }
    return true;
}
static void gripFit(const Mesh& m) {
    // Compare baked glove vertices with the nominal leather envelope
    // during both handovers. Allow a few millimetres for compressed fabric.
    V3 axis=pilot::column(),across{1,0,0},rise=simd_cross(axis,across);
    for(int i=0;i<2;++i) {
        std::array<std::vector<V3>,3> points;
        for(auto& v:m.vertices) {
            unsigned part=v.tag>>16;
            if(part==GloveLeft+i) points[0].push_back(v.position());
            if(part==DigitsLeft+i) points[1].push_back(v.position());
            if(part==ThumbLeft+i) points[2].push_back(v.position());
        }
        for(float angle:{-4.55f,-3.685f,-3.005f,-2.55f,-1.955f,-1.275f,0.f,1.275f,1.955f,2.55f,3.005f,3.685f,4.55f}) {
            auto pose=pilot::solve(angle,i?1.f:-1.f);
            auto local=rotation(-angle,axis)*translation(-pilot::wheel);
            M4 joint[]{pose.hand,pose.digits,pose.thumb};
            for(unsigned j=0;j<points.size();++j) {
                float closest=1;
                M4 transform=local*joint[j];
                for(auto p:points[j]) {
                    auto v=xyz(transform*vec4(p,1));
                    float y=simd_dot(rise,v),r=std::hypot(simd_dot(across,v),y);
                    auto section=pilot::rimSection(y/r);
                    float d=std::hypot((r-section.center)/section.radial,simd_dot(axis,v)/section.axial);
                    closest=std::min(closest,(d-1)*std::min(section.radial,section.axial));
                }
                CHECK(closest>-.006f);
                if(pose.release==0) CHECK(closest<.003f);
                if(pose.release>.93f) CHECK(closest>.01f);
            }
        }
    }
}
static void cockpit(const Mesh& m,Car model) {
    gripFit(m);
    std::array<unsigned,MaterialCount> materials{};
    std::array<unsigned,PartCount> interior{};
    for(unsigned i=0;i<m.indices.size();++i) {
        auto& v=m.vertices[m.indices[i]];
        auto mat=v.tag&65535,part=v.tag>>16;
        if(part==WiperLeft || part==WiperRight) CHECK(i>=m.glassCount && i<m.cabinFirst);
        if(part==Steering || (part>=Helmet && part<WiperLeft) || mat==Screen || mat==LapDisplay)
            CHECK(i>=m.cabinFirst);
        if(i>=m.cabinFirst) {++materials[mat];++interior[part];}
    }
    for(auto mat:{Suede,Nappa,Braid,Anodized,HelmetShell,Visor}) CHECK(materials[mat]>0);
    for(auto& v:m.vertices) if((v.tag&65535)==HelmetShell || (v.tag&65535)==Visor) {
        CHECK((v.tag>>16)==Helmet);
        auto p=v.position()-pilot::helmet;
        CHECK(simd_length(p)<.211f && std::abs(p.x)<.157f);
        if((v.tag&65535)==Visor) CHECK(p.z<0 && simd_dot(p,v.normal())>0);
    }
    for(auto part:{DigitsLeft,DigitsRight,ThumbLeft,ThumbRight,Torso,Steering}) CHECK(interior[part]>0);
    for(auto mat:{Screen,LapDisplay,Mirror}) {
        CHECK(materials[mat]==6);
        std::array<V3,4> corners{};
        for(unsigned i=m.cabinFirst;i<m.indices.size();++i) {
            auto& v=m.vertices[m.indices[i]];
            if((v.tag&65535)!=mat) continue;
            corners[(v.u>.5f)+2*(v.v>.5f)]=v.position();
            CHECK((v.rgb>>24)==0);
        }
        auto point=[&](float u,float v) {
            return corners[0]+(corners[1]-corners[0])*u+(corners[2]-corners[0])*v;
        };
        CHECK(simd_distance(point(1,1),corners[3])<.0001f);
        if(mat==Screen) {
            for(float x:{.31f,.51f,.75f}) CHECK(clearView(m,point(x,.452f)));
            CHECK(clearView(m,point(.5f,.8f)));
        } else {
            CHECK(clearView(m,point(.5f,.5f)));
            for(float x:{.025f,.975f}) for(float y:{.025f,.975f}) CHECK(clearView(m,point(x,y)));
        }
    }
    for(int i=0;i<2;++i) {
        float side=i?1.f:-1.f;
        auto nearPart=[&](V3 p) {
            for(auto& v:m.vertices) if((v.tag>>16)==WiperLeft+i && simd_distance(v.position(),p)<.01f) return true;
            return false;
        };
        CHECK(nearPart(windscreen::pivot(side,model)));
        for(float t:{0.f,.5f,1.f}) CHECK(nearPart(windscreen::blade(side,t,model)));
        float worst=0;
        for(int step=0;step<=100;++step) {
            auto blade=windscreen::pose(side,model,step*.01f);
            for(int segment=0;segment<14;++segment) for(int j=0;j<=8;++j) {
                auto start=windscreen::blade(side,segment/14.f,model);
                auto end=windscreen::blade(side,(segment+1)/14.f,model);
                auto p=xyz(blade*vec4(start+(j/8.f)*(end-start),1));
                auto arc=bladePath::sweep(p,model==Car::cala);
                CHECK(arc.x>.076f && arc.x<.602f);
                worst=std::max(worst,arc.x*std::abs(arc.y-step*.01f*windscreen::sweepAngle));
            }
        }
        std::printf("Wiper clearing | %s %+.0f | peak error %.3f mm\n",spec(model).title,side,1000*worst);
        CHECK(worst<.001f);
    }
}
// Measure the metric projection used by fracture and bead shaders on
// actual baked triangles. Only the exposed part between the seals counts.
static void rearGlazing(const Mesh& m,Car model) {
    unsigned count=0;
    float worst=1.f;
    for(unsigned tri=0;tri<m.glassCount;tri+=3) for(unsigned j=0;j<3;++j) {
        const auto& a=m.vertices[m.indices[tri+j]];
        const auto& b=m.vertices[m.indices[tri+(j+1)%3]];
        if(std::min(a.v,b.v)<.66f || std::max(a.v,b.v)>.956f) continue;
        CHECK((a.tag&65535)==Glass && (b.tag&65535)==Glass);
        auto project=[&](V3 p) { return glazing::paneCoordinates(p,false,true,model==Car::cala); };
        auto len=simd_distance(a.position(),b.position());
        CHECK(len>.001f);
        float coverage=simd_distance(project(a.position()),project(b.position()))/len;
        CHECK(coverage<=1.0001f);
        worst=std::min(worst,coverage);
        ++count;
    }
    std::printf("Rear glass | %s | %u edges | shortest projection %.5f\n",spec(model).title,count,worst);
    CHECK(count>4000 && worst>.97f);
}
// The end panels and deck are separate patches. At rest their shared
// edges must agree in both position and normal.
static void panelSeams(const Mesh& m) {
    std::vector<const Vertex*> rims;
    for(auto& v:m.vertices)
        if((v.tag>>16)==Body && (v.tag&65535)==Paint && v.v==1 && std::abs(v.z)>1.8f)
            rims.push_back(&v);
    unsigned ends[2]{};
    for(auto& v:m.vertices) {
        if((v.tag>>16)!=Body || (v.tag&65535)!=Deck || (v.v!=0 && v.v!=1)) continue;
        CHECK(std::ranges::any_of(rims,[&](const Vertex* p) {
            return simd_distance(v.position(),p->position())<.00001f &&
                   simd_dot(v.normal(),p->normal())>.9999f;
        }));
        ++ends[v.z>0];
    }
    CHECK(ends[0]>40 && ends[1]>40);
}
// Check the first surface along each bore, through the actual fascia and
// grilles. A clipped or painted-over opening can still have a complete rim.
static void rearOpenings(const Mesh& m,Car model) {
    auto first=[&](const Mesh& shell,V3 p,V3 direction) {
        float depth=1.f;
        const Vertex* hit=nullptr;
        for(U32 i=m.glassCount;i<m.cabinFirst;i+=3) {
            auto& v=m.vertices[m.indices[i]];
            if((v.tag>>16)!=Body || v.z<1.61f || v.y>.72f) continue;
            float t=rayDistance(shell,i,p-direction*.04f,direction);
            if(t>0 && t<depth){depth=t;hit=&v;}
        }
        CHECK(hit);
        return std::pair{depth-.04f,hit};
    };
    constexpr V3 along{0,0,-1};
    if(spec(model).electric()) {
        for(float x:{-.729f,.729f}) {
            auto [depth,v]=first(m,V3{x,.353f,2.25f},along);
            CHECK(depth>0 && depth<.08f && (v->tag&65535)==Rim);
            CHECK(((v->rgb>>16)&255)>3*((v->rgb>>8)&255));
        }
        return;
    }
    std::vector<V3> tips;
    for(auto& v:m.vertices) if(v.u<float(Tailpipe) && (v.tag&65535)==Polished) {
        auto tip=std::ranges::find_if(tips,[&](V3 p){return p.x==v.v;});
        if(tip==tips.end()) tips.push_back(V3{v.v,float(Tailpipe)-v.u,v.z});
        else tip->z=std::max(tip->z,v.z);
    }
    CHECK(tips.size()==(model==Car::bruma?4u:2u));
    // Reuse the test copy across rear impacts from both sides.
    Mesh shell=m;
    for(V4 load:{V4{},V4{0,1,0,1},V4{0,1,1,0}}) {
        for(std::size_t i=0;i<m.vertices.size();++i) {
            auto& rest=m.vertices[i];
            if((rest.tag>>16)!=Body || rest.z<1.61f) continue;
            auto& v=shell.vertices[i];
            auto q=impact::shellPoint(rest.position(),v.tag&65535,V2{v.u,v.v},load);
            v.x=q.x;v.y=q.y;v.z=q.z;
        }
        for(auto tip:tips) for(float dx:{-.016f,.016f}) {
            V2 uv{float(Tailpipe)-tip.y,tip.x};
            V3 p=impact::shellPoint(tip,Polished,uv,load)+V3{dx,.004f,0};
            for(V3 ray:{along,V3{0,-.49f,-1}}) {
                auto [depth,v]=first(shell,p,ray);
                auto mat=v->tag&65535;
                CHECK(v->u<float(Tailpipe) && (mat==Matte || mat==Rim));
                CHECK(depth>.04f && depth<.28f);
                if(load.y==0 && ray.y==0) CHECK(depth>.16f);
            }
        }
    }
}
static void deformation(const Mesh& m,Car model) {
    // Exercise the exact Metal equations on generated vertices. Verify
    // that the pod, reflector and bracket stay together as the door dents.
    struct Island {
        unsigned count{};
        V3 rest{},moved{};
        void add(V3 p,V3 q) {
            if(count++==0) {rest=p;moved=q;}
            CHECK(std::abs(simd_distance(p,rest)-simd_distance(q,moved))<.00001f);
        }
    };
    Island mirrors[2],lamps[3][2],wing;
    V4 front{1,0,1,0},rear{0,1,0,1},all{1,1,1,.74f};
    auto move=[](const Vertex& v,V4 panels) {
        return impact::shellPoint(v.position(),v.tag&65535,V2{v.u,v.v},panels);
    };
    for(unsigned k=m.cabinFirst;k<m.indices.size();++k) {
        auto& v=m.vertices[m.indices[k]];
        if((v.tag>>16)==Body) CHECK(simd_distance(move(v,all),v.position())==0);
    }
    float nose=0,tail=0,lift=0,door=0,lipTurn[2]{};
    unsigned pipes=0,bonnet=0;
    std::array<std::vector<V3>,4> tyres;
    for(auto& v:m.vertices) {
        unsigned part=v.tag>>16,mat=v.tag&65535;
        V3 p=v.position();
        if(part>=FrontLeft && part<=RearRight && mat==Rubber) tyres[part-FrontLeft].push_back(p);
        if(part!=Body) continue;
        CHECK(simd_distance(p,move(v,V4{}))==0);
        V3 q=move(v,all),f=move(v,front),r=move(v,rear);
        CHECK(simd_distance(p,q)<.77f && simd_distance(p,f)<.77f && simd_distance(p,r)<.77f);
        if(mat==Glass || v.u==float(SafetyCell)) CHECK(simd_distance(p,q)==0);
        int side=p.x>0;
        if(v.u==float(DoorMirror) || (mat==Mirror && std::abs(p.x)>.5f)) {
            mirrors[side].add(p,q);
            CHECK(simd_distance(p,side?f:r)==0);
        }
        if(v.u==float(RearWing)) {
            wing.add(p,q);
            CHECK(simd_distance(p,f)==0);
        }
        for(int i=0;i<3;++i) if(v.u==float(int(Projector)-i)) lamps[i][side].add(p,q);
        if(v.u<float(Tailpipe)) ++pipes;
        if(v.u==float(Bonnet)) {
            ++bonnet;
            CHECK(simd_distance(p,r)==0);
            V3 mild=move(v,V4{.21f,0,.21f,0});
            CHECK(f.z>=mild.z-.0001f && mild.z>=p.z-.0001f);
            if(p.z>=-1.09f) CHECK(simd_distance(p,f)==0);
            if(p.z<-2.f) {
                V3 latch=impact::shellPoint(p,mat,V2{},front);
                CHECK(f.y-latch.y>.025f);
            }
            if(p.z<-1.98f && std::abs(p.x)>.415f) {
                // In a severe oblique impact the unsupported corner
                // turns down after the central ridge has formed.
                auto hit=side?V4{1,0,0,1}:front;
                V3 severe=impact::shellPoint(p,mat,V2{v.u,v.v},hit,V4{},55.f);
                lipTurn[side]=std::max(lipTurn[side],move(v,hit).y-severe.y);
            }
            lift=std::max(lift,f.y-p.y);
        }
        if(mat!=Deck && mat!=Paint) continue;
        nose=std::max(nose,f.z-p.z);tail=std::max(tail,p.z-r.z);
        if(p.x<-.8f && std::abs(p.z)<.8f) door=std::max(door,f.x-p.x);
        // A negative local volume change would turn a folded panel
        // inside out. Sample the Jacobian of the sheet at the mesh points.
        if(v.u==float(DoorMirror) || v.u==float(RearWing)) continue;
        for(V4 hit:{front,rear,all}) {
            auto sample=[&](V3 x){return impact::shellPoint(x,mat,V2{v.u,v.v},hit);};
            auto step=[&](V3 delta){return sample(p+delta)-sample(p-delta);};
            constexpr float h=.00025f;
            auto x=step(V3{h,0,0}),y=step(V3{0,h,0}),z=step(V3{0,0,h});
            CHECK(simd_dot(x,simd_cross(y,z))>0);
        }
    }
    CHECK(lipTurn[0]>.005f && lipTurn[1]>.005f);
    CHECK(bonnet>1000 && lift>.16f && lift<.38f && nose>.33f && tail>.18f && door>.045f);
    CHECK(mirrors[0].count>500 && mirrors[1].count>500);
    CHECK((wing.count>0)==(model==Car::filo || model==Car::bruma));
    CHECK((pipes==0)==spec(model).electric());
    for(auto& pair:lamps) for(auto& lamp:pair) CHECK((lamp.count>0)==(model==Car::cala));
    // A flattened patch stays on the road under spin, steering and bent
    // camber. Check every wheel against the simulation's rolling radius.
    for(int i=0;i<4;++i) {
        CHECK(tyres[i].size()>500);
        auto at=Vehicle::wheelOffset(i);
        V3 center{at.x,Vehicle::radius,-at.y};
        // Sweep the real 64-sided tread. Full unloading releases the
        // preload. A wheel in the air must not be projected onto the road.
        float preload=Suspension::staticLoad(i,model)/Suspension::tireRate;
        for(float loss:{0.f,.42f,1.f}) for(float load:{0.f,.15f,1.f,1.9f,4.1f,8.f}) {
            float compression=load*preload;
            float target=Vehicle::radius-Damage::flatRadiusLoss*loss+preload-compression;
            float limited=impact::flatRadius(loss,preload,compression);
            if(target>.29f) CHECK(std::abs(limited-target)<2e-7f);
            // The tilted rim must remain above the footprint at a hard stop.
            float tilt=.155f*loss;
            CHECK(limited>.264f*std::cos(tilt)+.165f*std::sin(tilt));
            for(int phase=0;phase<=4;++phase) {
                float spin=tau*phase/(64*8);
                auto wheel=rotation((i%2?1:-1)*tilt,V3{0,0,1})*rotation(spin,V3{1,0,0});
                auto up=xyz(simd_transpose(wheel)*V4{0,1,0,0});
                float deepest=0,channel=0,spread=0;
                for(auto p:tyres[i]) {
                    auto q=impact::flatTyre(p,i,up,loss,preload,compression);
                    auto relative=p-center;
                    float depth=-simd_dot(q-center,up);
                    CHECK(depth<=limited+.000002f);
                    deepest=std::max(deepest,depth);
                    float radial=simd_length(relative.yz);
                    if(std::abs(relative.x)<.095f && std::abs(radial-.339f)<.0001f)
                        channel=std::max(channel,depth);
                    if(!loss && simd_dot(relative,up)>0) CHECK(simd_distance(p,q)==0);
                    spread=std::max(spread,std::abs(q.x-p.x));
                }
                // Half a 64-sided tread facet at the free radius is 0.435 mm.
                CHECK(std::abs(deepest-limited)<.00045f);
                CHECK(channel<limited-.00498f);
                if(!loss && load>=1.f) CHECK(spread>.002f && spread<.011f);
            }
        }
        for(float weight:{0.f,.1f,.4f,.78f,1.f}) for(float spin:{0.f,.742f,2.154f,4.086f,5.675f}) {
            auto steering=rotation(i<2?.41f:0.f,V3{0,1,0});
            auto camber=rotation((i%2?.155f:-.155f)*weight,V3{0,0,1});
            auto wheel=steering*camber*rotation(spin,V3{1,0,0});
            auto up=xyz(simd_transpose(wheel)*V4{0,1,0,0});
            float lowest=1,bulge=0;
            for(auto p:tyres[i]) {
                auto q=impact::flatTyre(p,i,up,weight);
                if(!weight) CHECK(simd_distance(p,q)==0);
                lowest=std::min(lowest,simd_dot(q-center,up));
                bulge=std::max(bulge,std::abs(q.x-p.x));
            }
            if(weight>0) CHECK(std::abs(lowest+Vehicle::radius-weight*Damage::flatRadiusLoss)<.0005f);
            if(weight==1) CHECK(bulge>.015f && bulge<.043f);
        }
    }
}
// Reconstruct what a linear texture sampler sees, from the actual RGBA8
// bytes uploaded at launch. Cover negative coordinates and tile seams.
void roadWater(const Noise& map) {
    constexpr auto size=Noise::size;
    CHECK(map.data.size()==size*size);
    auto red=[&](int x,int y) {return map.data[(x&(size-1))+(y&(size-1))*size].x/255.f;};
    auto linear=[&](V2 point) {
        V2 coord=roadFilm::texel(point)*float(size)-.5f;
        int x=int(std::floor(coord.x)),y=int(std::floor(coord.y));
        auto row=[&](int j) {return std::lerp(red(x,j),red(x+1,j),coord.x-x);};
        return std::lerp(row(y),row(y+1),coord.y-y);
    };
    float sumRain=0,sumStorm=0,peak=0;
    unsigned count=0;
    for(int i=-132;i<=132;++i) for(int j=-132;j<=132;++j) {
        V2 p{16.137f*i,15.793f*j};
        float rain=ponding(p,.56f),storm=ponding(p,1);
        CHECK(ponding(p,0)==0 && rain>=0 && storm<=1 && rain<=storm);
        sumRain+=rain;sumStorm+=storm;++count;
        float a=linear(roadFilm::basin(p)),b=linear(roadFilm::detail(p));
        for(float water:{.56f,1.f})
            peak=std::max(peak,std::abs(roadFilm::coverage(a,b,water)-ponding(p,water)));
    }
    std::printf("Road film over %u points | rain %.4f storm %.4f | sampler error %.6f\n",
                count,sumRain/count,sumStorm/count,peak);
    CHECK(peak<.0006f && sumRain/count>.08f && sumRain/count<.22f);
    CHECK(sumStorm/count>.53f && sumStorm/count<.75f);
}
// The full ellipse must fit even at maximum stretch. A clipped bead
// flashes as its edge taps the adjacent cell while the driver moves.
static void waterOnGlass() {
    float closest=1.f;
    double area=0;
    auto ramp=[](float t) {t=saturate(t);return t*t*(3.f-2.f*t);};
    for(int i=0;i<1024;++i) for(int j=0;j<=64;++j) {
        float age=j/64.f;
        auto bead=droplet::bead((i+.5f)/1024,age);
        float maximum=bead.radius/bead.compression;
        CHECK(maximum>0 && maximum<.30f);
        closest=std::min(closest,.5f-simd_reduce_max(simd_abs(bead.center))-maximum);
        V2 back=droplet::surface(droplet::grid(bead.center));
        CHECK(simd_distance(back,bead.center)<.000001f);
        float radius=bead.radius*ramp(age/.19f)*ramp((1.f-age)/.27f);
        area+=pi*radius*radius/bead.compression;
    }
    area/=1024*65;
    std::printf("Water beads | minimum margin %.4f, mean area %.4f of a cell\n",closest,area);
    CHECK(closest>.014f && area>.043 && area<.049);
}
static void probeCoverage() {
    CHECK(boxFaces(V3{},V3{})==63u);
    CHECK(boxFaces(V3{1,2,3},V3{4,1,3})==23u);
    CHECK(boxFaces(V3{1,2,3},V3{.3f,.5f,.5f})==20u);
    // Every sampled point in an asymmetric box must keep all of its
    // major axes. This includes seams, creases and the camera origin.
    auto vp=ortho(54.f,54.f,1.f,317.f)*lookAt(V3{81,121,-61},V3{});
    ShadowBounds shadow(vp);
    unsigned clipped=0;
    for(int i=-5;i<=5;++i) for(int j=-5;j<=5;++j) for(int k=-5;k<=5;++k) {
        V3 d{float(i),float(j),float(k)};
        for(V3 size:{V3{0,0,0},V3{2,.05f,3},V3{.2f,4,0},V3{1,2,4},V3{.7f,1.7f,1.7f}}) {
            auto mask=boxFaces(d,size);
            VisibilityRange r{{},vec4(d*22,1),vec4(size*22,0)};
            bool visible=shadow.sees(r);
            clipped+=!visible;
            for(float x:{-1.f,0.f,1.f}) for(float y:{-1.f,0.f,1.f}) for(float z:{-1.f,0.f,1.f}) {
                V3 p=d+V3{x,y,z}*size;
                float depth=simd_reduce_max(simd_abs(p));
                for(unsigned face=0;face<6;++face)
                    if((face%2?-1:1)*p[face/2]>=depth) CHECK(mask&(1u<<face));
                V4 q=vp*vec4(p*22,1);
                if(std::max(std::abs(q.x),std::abs(q.y))<=1) CHECK(visible);
            }
        }
    }
    CHECK(clipped>1000);
    std::array<VisibilityRange,8> spans{};
    for(U32 i=0;i<spans.size();++i) {
        spans[i].source.first=3*i;
        spans[i].source.count=3;
    }
    static constexpr U32 masks[]={7,7,0,7,3,3,1,0};
    U32 cursor=0,draws=0;
    lightRuns(spans,[](const VisibilityRange& b){return masks[b.source.first/3];},
              [&](U32 first,U32 count,U32 faces){
        CHECK(first>=cursor && count && first+count<=24);
        while(cursor<first) {CHECK(!masks[cursor/3]);cursor+=3;}
        ++draws;
        for(;cursor<first+count;cursor+=3) CHECK(masks[cursor/3]==faces);
    });
    CHECK(draws==4 && cursor==21);
    CHECK(probeFaces(V3{},0)==63u);
    CHECK(probeFaces(V3{0,4,0},1)==4u);
    CHECK(probeFaces(V3{0,-2,0},2.12f)==63u);
    CHECK(probeFaces(V3{15,-15,0},.1f)==9u);
    CHECK(probeFaces(V3{-12,12,-12},.03f)==38u);
    for(unsigned mask=0;mask<64;++mask) {
        unsigned seen=0,after=0;
        probeRuns(mask,[&](unsigned first,unsigned count){
            CHECK(count && first>=after && first+count<=6);
            after=first+count+1;
            seen|=((1u<<count)-1u)<<first;
        });
        CHECK(seen==mask);
    }
    // A point from a batch can touch an edge or corner even when its
    // centre is outside the frustum. Include both signs of every axis.
    for(int i=-5;i<=5;++i) for(int j=-5;j<=5;++j) for(int k=-5;k<=5;++k) {
        V3 d{float(i),float(j),float(k)};
        for(float r:{.05f,1.f,2.48f,4.78f}) {
            unsigned mask=probeFaces(d,r);
            for(int v=-5;v<=5;++v) for(int u=0;u<24;++u) {
                float sine=v*.2f,c=std::sqrt(std::max(0.f,1.f-sine*sine));
                V3 p=d+r*V3{c*std::cos(tau*u/24),sine,c*std::sin(tau*u/24)};
                float depth=simd_reduce_max(simd_abs(p));
                for(unsigned face=0;face<6;++face)
                    if((face%2?-1:1)*p[face/2]>=depth) CHECK(mask&(1u<<face));
            }
        }
    }
}
static void lightCoverage(const Track& road,std::span<const Batch> world) {
    LocalLightRanges ranges;
    ranges.bind(world);
    size_t examined=0,points=0,included=0;
    auto compare=[&](V3 eye,bool shadow) {
        auto candidates=ranges.around(eye);
        examined+=candidates.size();
        ++points;
        auto needed=[&](const Batch& b) {
            float d=simd_distance(xyz(b.sphere),eye);
            if(b.sphere.w>310) return false;
            if(shadow) return b.minDistance==0 && d<=b.sphere.w+94;
            return d>=b.minDistance && d<b.maxDistance && d<=b.sphere.w+68;
        };
        auto next=candidates.begin();
        for(auto& b:world) if(needed(b)) {
            while(next!=candidates.end() && !needed(*next)) ++next;
            CHECK(next!=candidates.end() && next->first==b.first && next->count==b.count);
            ++next;
            ++included;
        }
        CHECK(std::none_of(next,candidates.end(),needed));
    };
    for(float s=0;s<road.length();s+=.6983f) {
        auto p=road.at(s);
        auto v=xz(p.at(std::sin(.31f*s)*4.6f),p.height);
        compare(v+V3{0,1.09f,0},false);
        compare(v+16.f*xz(p.forward),true);
    }
    CHECK(examined<points*world.size()/2 && included>points);
    std::printf("Moving lights | %zu queries, %zu ranges matched, %.2f%% examined\n",
                points,included,100.*examined/(points*world.size()));
    // A camera jump must invalidate the broad phase in either direction.
    for(float f:{.5f,.97f,.12f,0.f}) compare(road.at(road.length()*f).world(),false);
}
int main(int argc,char** argv) {
    CHECK(argc==4);
    waterOnGlass();
    auto folder=std::filesystem::path(argv[1]).parent_path();
    auto sky=assetJob([]{return buildAtmosphere();});
    auto noise=assetJob([]{return buildNoise();});
    for(auto model:cars) {
        auto name=spec(model).asset;
        Mesh car=Mesh::load(folder/name);
        CHECK(car.cabinFirst>0 && car.cabinFirst<car.indices.size() && car.cabinFirst%3==0);
        cockpit(car,model);
        rearGlazing(car,model);
        unsigned cores[2]{},rings[2]{},matrices[2]{},bevels[2]{},guides[2]{};
        for(auto& v:car.vertices) if((v.tag&65535)==HeadLight) {
            auto side=unsigned(v.x>0);
            if(lensProfile(v.v)==RoundLens) {
                CHECK(v.u==float(Projector) && v.v>=-2.f && v.v<=-1.f);
                cores[side]+=v.v>-1.25f;
                rings[side]+=v.v<-1.75f;
            } else if(lensProfile(v.v)==MatrixLens) {
                CHECK(v.u==float(LampCluster));
                float radius=v.v-float(MatrixLens);
                CHECK(radius>=0 && radius<1.19f);
                matrices[side]+=radius==0;
                bevels[side]+=radius>.9f;
            } else if(lensProfile(v.v)==StripLens) {
                CHECK(std::abs(v.v-float(StripLens))<=1.f);
                ++guides[side];
            }
        }
        for(int j:{0,1}) {
            if(model==Car::cala) CHECK(cores[j]>20 && rings[j]>20);
            else CHECK(!cores[j] && !rings[j]);
            if(model==Car::arco) CHECK(matrices[j]==3 && bevels[j]>=60);
            else CHECK(!matrices[j] && !bevels[j]);
            if(model!=Car::bruma) CHECK(guides[j]>16);
        }
        for(size_t k=0;k<car.cabinFirst;k+=3) {
            auto& a=car.vertices[car.indices[k]];
            if((a.tag&65535)!=HeadLight) continue;
            for(unsigned i=1;i<3;++i) {
                auto& b=car.vertices[car.indices[k+i]];
                CHECK(b.tag==a.tag && lensProfile(a.v)==lensProfile(b.v));
            }
        }
        // The rollover detail sits within the wheel envelopes and above
        // the road. It stays on the chassis when individual hubs move.
        unsigned underbody=0;
        bool conduit=false,exhaust=false;
        for(auto& v:car.vertices) if(v.undertray()) {
            ++underbody;
            CHECK(v.y>.05f && v.y<.225f && std::abs(v.x)<.73f);
            if(std::abs(v.z+Vehicle::front)<.34f) CHECK(std::abs(v.x)<.51f);
            if(std::abs(v.z-Vehicle::rear)<.34f) CHECK(std::abs(v.x)<.65f);
            conduit|=(v.rgb&0xffffffu)==0xe25c13u;
            exhaust|=(v.rgb&0xffffffu)==0x9c7e62u;
        }
        CHECK(underbody>1800 && conduit==spec(model).electric() && exhaust!=conduit);
        panelSeams(car);
        rearOpenings(car,model);
        deformation(car,model);
        U32 original=car.cabinFirst;
        for(U32 invalid:{original+1,U32(car.indices.size()+3)}) {
            car.cabinFirst=invalid;
            bool bad=false;
            try {car.validate();} catch(const std::runtime_error&) {bad=true;}
            CHECK(bad);
        }
        car.cabinFirst=original;
        std::array<unsigned,PartCount> parts{};
        unsigned bright=0,occluded=0;
        for(auto& v:car.vertices) {
            CHECK(matchesShader(v.tag&65535,true));
            ++parts[v.tag>>16];
            unsigned ao=v.rgb>>24;
            bright+=ao<10;
            occluded+=ao>188;
            if((v.tag&65535)==Screen || (v.tag&65535)==RearLight) CHECK(ao==0);
        }
        CHECK(bright>2000 && occluded>2000);
        for(unsigned i=Body;i<PartCount;++i) CHECK(parts[i]>100);
        auto deck=splitCoverage(car,car.glassCount,car.cabinFirst-car.glassCount);
        CHECK(deck>car.glassCount && deck<car.cabinFirst);
        for(U32 i=0;i<car.indices.size();++i)
            CHECK(needsCoverage(car.vertices[car.indices[i]].tag)==(i>=deck && i<car.cabinFirst));
        std::printf("%s | %zu triangles\n",name,car.indices.size()/3);
        car.indices[1]=U32(car.vertices.size());
        bool rejected=false;
        try { car.validate(); } catch(const std::exception&) { rejected=true; }
        CHECK(rejected);
    }
    auto tmp=folder/"truncated.test";
    std::ofstream(tmp) << "ADMESH";
    bool rejected=false;
    try { (void)Mesh::load(tmp); } catch(const std::exception&) { rejected=true; }
    std::filesystem::remove(tmp);
    CHECK(rejected);
    auto daylightSky=loadDaylight(std::filesystem::path(argv[2])/"kloofendal_38d_partly_cloudy_puresky_2k.hdr");
    std::printf("Photo sky elevation %.2f diffuse %.3f %.3f %.3f\n",std::asin(daylightSky.sun.y)*180/pi,daylightSky.diffuse.x,daylightSky.diffuse.y,daylightSky.diffuse.z);
    CHECK(daylightSky.sun.y>.50f && daylightSky.sun.y<.75f);
    auto prior=daylightSky.sun.y,exposure=daylightSky.exposure;
    for(auto time:{Light::afternoon,Light::sunset}) {
        auto a=skyFor(argv[2],time);
        CHECK(a.sun.y<prior && a.sun.y>.12f && a.direct.x>a.direct.z && a.exposure>exposure);
        CHECK(simd_reduce_min(a.diffuse)>0 && simd_reduce_max(a.diffuse)<.4f);
        for(auto pixel:a.sky) {
            for(unsigned i=0;i<3;++i) CHECK(std::isfinite(float(pixel[i])) && pixel[i]>=0);
            CHECK(pixel.w==1);
        }
        prior=a.sun.y;exposure=a.exposure;
    }
    // The density used to occupy the unused alpha channel of the sky.
    // Validate the filtered, periodic 3D field actually sampled by the shader.
    const auto& cloud=cloudField();
    constexpr unsigned cloudSide=cloudSize;
    CHECK(cloud.size()==cloudSide*cloudSide*cloudSide);
    double sum=0,variance=0;
    for(auto value:cloud) {
        double d=value/255.;
        sum+=d;
        variance+=(d-.5)*(d-.5);
    }
    std::printf("Cloud density %.3f, variance %.3f\n",sum/cloud.size(),variance/cloud.size());
    CHECK(std::abs(sum/cloud.size()-.5)<.08 && variance/cloud.size()>.012);
    for(unsigned stride:{1u,cloudSide,cloudSide*cloudSide}) {
        double slope=0,wrap=0,decorrelation=0;
        for(unsigned i=0;i<cloud.size();++i) {
            int d=cloud[i];
            if((i/stride)%cloudSide==0) wrap+=std::abs(d-cloud[i+(cloudSide-1)*stride]);
            else slope+=std::abs(d-cloud[i-stride]);
            if((i/stride)%cloudSide<cloudSide/2) decorrelation+=std::abs(d-cloud[i+cloudSide/2*stride]);
        }
        CHECK(slope>cloud.size() && decorrelation>slope*1.45);
        CHECK(wrap*(cloudSide-1)<slope*1.8 && wrap*(cloudSide-1)>slope*.32);
    }
    auto maps=RoadTextures::load(argv[2]);
    CHECK(maps.channels[0].size()==1024*1024);
    // Coverage must survive filtering without coating the whole road.
    for(unsigned i=0;i<3;++i) {
        unsigned painted=0,partial=0;
        for(auto& p:maps.channels[i]) {
            auto density=p[i==1?2:3];
            painted+=density>83;
            partial+=density>0 && density<230;
        }
        CHECK(painted>512 && painted<maps.channels[i].size()/3 && partial>1024);
    }
    CrowdMesh fans;
    fans.mesh.validate();
    U32 cursor=0;
    for(auto level:fans.level) {
        CHECK(level.first==cursor && level.count>=72 && level.count%3==0);
        cursor+=level.count;
    }
    CHECK(cursor==fans.mesh.indices.size() && fans.level[0].count>fans.level[1].count &&
          fans.level[1].count>fans.level[2].count);
    unsigned joints=0;
    for(auto& point:fans.mesh.vertices) {
        CHECK(point.rgb<4 && point.v>=0 && point.v<=FanScarf && point.v==std::floor(point.v));
        joints|=1u<<unsigned(point.v);
    }
    CHECK(joints==(2u<<FanScarf)-1);
    for(auto layout:circuits) {
        Track road(layout,argv[2]);
        auto scene=buildScenery(road,argv[2]);
        scene.mesh.validate();
        terrainBounds(road,scene);
        illumination(scene);
        unsigned panels=0,markers=0,returns=0,signals=0;
        float lastPost=-1;
        for(auto& v:scene.mesh.vertices) {
            CHECK(v.tag<MaterialCount && matchesShader(v.tag,false));
            if(v.tag==MarshalBoard) {
                float station=std::floor(v.u);
                CHECK(station>=0 && station<road.length());
                if(signals%4==0) {
                    CHECK(lastPost<station && station-lastPost<=170.f);
                    lastPost=station;
                } else CHECK(lastPost==station);
                auto post=road.at(station);
                CHECK(simd_dot(post.forward,horizontal(v.normal()))<-.84f);
                CHECK(std::abs(simd_dot(horizontal(v.position())-post.point,rightOf(post.forward)))>=post.width);
                ++signals;
            }
            if(v.tag==Guardrail) {
                CHECK(std::abs(v.u)<=4 && std::abs(v.v)<.16f && std::abs(v.ny)<.95f);
                if(std::abs(v.ny)<.001f) ++panels;
            } else if(v.tag==Reflector) ++markers;
            else if(v.tag==Wire && v.ny<-.5f) ++returns;
        }
        CHECK(panels>1500 && markers>80 && returns>200);
        CHECK(signals%4==0 && signals>=road.length()/168.f*4 && road.length()-lastPost<100.f);
        CHECK(scene.ridgeIndices>0);
        auto& crowd=scene.audience;
        CHECK(!crowd.blocks.empty());
        U32 occupied=0;
        unsigned stances=0,accessories=0,patterns=0;
        for(auto& section:crowd.blocks) {
            CHECK(section.first==occupied && section.count && occupied+section.count<=crowd.seats.size());
            for(U32 k=0;k<section.count;++k) {
                auto& fan=crowd.seats[occupied+k];
                CHECK(simd_distance(xyz(fan.seat),xyz(section.bounds))+1<section.bounds.w);
                CHECK((fan.palette[1]>>24)<=2 && (fan.palette[2]>>24)<=3 && (fan.palette[3]>>24)<=5);
                stances|=1u<<(fan.palette[1]>>24);
                accessories|=1u<<(fan.palette[2]>>24);
                patterns|=1u<<(fan.palette[3]>>24);
                CHECK(fan.seat.w>.8f && fan.seat.w<1.15f && std::abs(fan.facing.w)<1);
                CHECK(std::abs(std::hypot(fan.facing.x,fan.facing.y)-1)<.001f);
            }
            occupied+=section.count;
        }
        CHECK(occupied==crowd.seats.size() && occupied>280);
        CHECK(stances==7 && accessories==15 && patterns==63);
        unsigned badges=0,engineers=0,leaning=0,visors=0;
        for(auto& v:scene.mesh.vertices) {
            if(v.tag==WorkshopBadge) {
                CHECK(v.u>0 && v.u<3 && v.v>=0 && v.v<=1);
                badges|=1u<<unsigned(v.u);
            }
            if(v.tag==PitCrew) {
                float gain=std::hypot(v.u-std::floor(v.u)-.5f,v.v);
                CHECK(gain<.091f && v.u>0 && v.u<63);
                visors+=v.u>32;
                ++engineers;
                leaning+=gain>.043f;
            }
        }
        CHECK(badges==7 && engineers>5000 && leaning>1000 && visors>500);
        auto lighting=[&](const auto& file) {
            auto transfer=loadAmbient(file,scene.mesh);
            CHECK(transfer.size()==scene.mesh.vertices.size());
            size_t tinted=0,occluded=0,bright=0;
            for(auto c:transfer) {
                auto lo=std::min({c.x,c.y,c.z}),hi=std::max({c.x,c.y,c.z});
                tinted+=hi-lo>8;
                bright+=hi>65;
                occluded+=c.w>8;
            }
            std::printf("Colour transfer %zu tinted | %zu bright | %zu occluded\n",tinted,bright,occluded);
            CHECK(tinted>500 && bright>400 && occluded>2000);
        };
        if(!road.elevated()) lighting(folder/coastalAmbient);
        std::printf("%s | %u spectators in %zu blocks\n",road.name(),occupied,crowd.blocks.size());
        if(road.spa()) {
            CHECK(scene.reflectance.empty() && occupied>6000);
            grandstandEnds(road,scene);
            lighting(folder/belgianAmbient);
        }
        if(road.mountain()) {
            CHECK(road.stations().size()==WallSteps && road.length()==float(WallLength));
            CHECK(scene.reflectance.size()==fieldWidth*fieldHeight);
            // Never attach a stale visibility field to reordered scenery.
            std::swap(scene.mesh.indices[0],scene.mesh.indices[1]);
            bool stale=false;
            try {loadAmbient(argv[3],scene.mesh);}
            catch(const std::runtime_error&) {stale=true;}
            CHECK(stale);
            std::swap(scene.mesh.indices[0],scene.mesh.indices[1]);
            lighting(argv[3]);
            size_t shade=0,light=0,walls=0,painted=0;
            std::array<std::array<unsigned,WallSteps/WallPeriod+1>,2> stencil{};
            for(auto& v:scene.mesh.vertices) {
                if((v.tag==WallPaint || v.tag==Barrier || v.tag==LetteredBarrier) && (v.rgb>>24)>35) ++walls;
                if(v.tag==LetteredBarrier) {
                    unsigned station=unsigned(std::round(std::abs(v.u)/road.spacing()));
                    CHECK(station<=WallSteps && station%WallPeriod<=3);
                    stencil[v.u>0][station/WallPeriod]|=1u<<(station%WallPeriod);
                    ++painted;
                }
                if(v.tag==Road) {
                    shade+=(v.rgb>>24)>9;
                    light+=(v.rgb>>24)<=1;
                }
            }
            std::printf("Ambient | %zu shaded road vertices | %zu open | %zu wall contacts\n",shade,light,walls);
            CHECK(painted>1200 && painted%12==0);
            for(auto& side:stencil) for(unsigned bits:side) CHECK(bits==0 || bits==15);
            CHECK(walls>1000 && light>12000 && shade>100);
        }
        std::printf("World %zu triangles | %zu batches\n",
                     scene.mesh.indices.size()/3,scene.batches.size());
        U32 total=0;
        for(const auto& b:scene.batches) {
            CHECK(b.first==total && b.count%3==0 && b.count>0 && b.maxDistance>b.minDistance);
            for(U32 i=0;i<b.count;++i) {
                V3 v=scene.mesh.vertices[scene.mesh.indices[b.first+i]].position();
                CHECK(simd_distance(v,xyz(b.sphere))<=b.sphere.w+.1f);
            }
            total+=b.count;
        }
        CHECK(total==scene.mesh.indices.size());
        auto cutout=groupCoverage(scene);
        if(!road.elevated()) probeCoverage();
        lightCoverage(road,std::span(scene.batches).first(cutout.first[WireWorld]));
        VenueMirror mirror(scene.mesh,std::span(scene.batches).first(cutout.first[MaskedWorld]));
        U32 next=0;
        std::array<bool,MaterialCount> reflected{};
        for(auto& b:mirror.batches) {
            CHECK(b.first==next && b.count>0 && b.count%3==0);
            CHECK(b.first+b.count<=mirror.indices.size());
            for(U32 i=0;i<b.count;i+=3) {
                auto id=scene.mesh.vertices.at(mirror.indices.at(b.first+i)).tag&65535;
                CHECK(id<MaterialCount && id!=Road && id!=Leaves);
                reflected[id]=true;
            }
            next+=b.count;
        }
        CHECK(next==mirror.indices.size() && next<scene.mesh.indices.size()/4);
        CHECK(reflected[Lamp] && reflected[BuildingGlass] && reflected[TrackClock]);
        CameraBounds culler(scene,cutout);
        CHECK(culler.ranges.size()>scene.batches.size());
        CHECK(culler.layout.first[WorldGroups]==culler.ranges.size());
        for(unsigned group=0;group<WorldGroups;++group) {
            CHECK(culler.layout.base[group]==cutout.base[group]);
            U32 range=culler.layout.first[group];
            for(U32 i=cutout.first[group];i<cutout.first[group+1];++i) {
                const auto& batch=scene.batches[i];
                U32 end=batch.first+batch.count;
                for(U32 j=batch.first;j<end;) {
                    CHECK(range<culler.layout.first[group+1]);
                    auto& box=culler.ranges[range++];
                    const auto& b=box.source;
                    CHECK(b.first==j && b.count && b.count%3==0 && j+b.count<=end);
                    CHECK(b.count<=3*CameraBounds::maxTriangles);
                    CHECK(simd_equal(b.sphere,batch.sphere));
                    CHECK(b.minDistance==batch.minDistance && b.maxDistance==batch.maxDistance);
                    CHECK(box.center.w==1 && box.extent.w==0);
                    for(U32 n=j;n<j+b.count;++n) {
                        auto& v=scene.mesh.vertices[scene.mesh.indices[n]];
                        auto margin=xyz(box.extent)-simd_abs(v.position()-xyz(box.center));
                        float wind=v.tag==Flag?.35f:v.tag==Bough?.066f:0.f;
                        CHECK(simd_reduce_min(margin)>=wind);
                    }
                    j+=b.count;
                }
            }
            CHECK(range==culler.layout.first[group+1]);
        }
        auto reduced=culler;
        reduced.forMirrors(scene.mesh);
        unsigned simpler=0;
        for(std::size_t i=0;i<reduced.ranges.size();++i) {
            const auto& a=culler.ranges[i].source;
            const auto& b=reduced.ranges[i].source;
            CHECK(a.first==b.first && a.count==b.count && b.minDistance==a.minDistance);
            CHECK(b.maxDistance<=a.maxDistance);
            if(b.maxDistance>=a.maxDistance) continue;
            CHECK(!a.minDistance);
            for(U32 j=a.first;j<a.first+a.count;++j) {
                auto& v=scene.mesh.vertices[scene.mesh.indices[j]];
                float closest=b.maxDistance-simd_distance(v.position(),xyz(a.sphere));
                CHECK(closest>=CameraBounds::rearReach(v.tag)-.01f);
            }
            simpler+=b.count/3;
        }
        std::printf("Shorter optical reach for %u distant mirror triangles\n",simpler);
        CHECK(simpler>0);
        CHECK(cutout.first[MaskedWorld]>0 && cutout.first[MaskedWorld]<cutout.first[WireWorld]);
        CHECK(cutout.first[WireWorld]<scene.batches.size() && cutout.first[WorldGroups]==scene.batches.size());
        std::vector<bool> visited(total/3);
        U32 grouped=0;
        for(std::size_t j=0;j<scene.batches.size();++j) {
            auto& b=scene.batches[j];
            CHECK(b.count>0 && b.first%3==0 && b.count%3==0 && b.first+b.count<=total);
            grouped+=b.count;
            for(U32 i=b.first;i<b.first+b.count;++i) {
                if(i%3==0) {
                    CHECK(!visited[i/3]);
                    visited[i/3]=true;
                }
                auto& v=scene.mesh.vertices[scene.mesh.indices[i]];
                CHECK(needsCoverage(v.tag)==(j>=cutout.first[MaskedWorld]));
                CHECK((v.tag==Wire)==(j>=cutout.first[WireWorld]));
                CHECK(simd_distance(v.position(),xyz(b.sphere))<=b.sphere.w+.1f);
            }
        }
        CHECK(grouped==total);
    }
    auto light=sky.get();
    CHECK(simd_length(light.sun)>.999f && light.direct.z<light.direct.x);
    CHECK(light.diffuse.x>0 && light.diffuse.y>0 && light.diffuse.z>0);
    for(auto color:light.sky) CHECK(std::isfinite(float(color.x)) && float(color.y)>=0);
    roadWater(noise.get());
    std::printf("Sun %.3f %.3f %.3f sky %.3f %.3f %.3f\n",light.direct.x,light.direct.y,light.direct.z,
        light.diffuse.x,light.diffuse.y,light.diffuse.z);
    auto invalid=assetJob([]{return Mesh::load("missing-admesh.test");});
    rejected=false;
    try { (void)invalid.get(); } catch(const std::exception&) { rejected=true; }
    CHECK(rejected);
}
