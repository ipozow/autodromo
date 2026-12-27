#include "Check.hpp"
#include "world/BathurstLand.hpp"
#include "world/Foliage.hpp"
#include <cstring>

using namespace autodromo;
using namespace autodromo::landscape;

namespace {
Foliage checkAtlas() {
    auto atlas=Foliage::grow();
    CHECK(atlas.cells.size()==size_t(Foliage::width)*Foliage::height);
    // Worker scheduling must never change the texture or race across tiles.
    auto repeat=Foliage::grow();
    CHECK(std::memcmp(atlas.cells.data(),repeat.cells.data(),atlas.cells.size()*sizeof(simd_uchar4))==0);
    constexpr int side=Foliage::tile;
    for(int i=0;i<Foliage::crownCount+Foliage::sprayCount;++i) {
        bool crown=i<Foliage::crownCount;
        int n=crown?i:i-Foliage::crownCount;
        int w=crown?side:Foliage::sprayWidth;
        int u=crown?n%4*side:n*w,v=crown?n/4*side:2*side;
        if(!crown) {
            for(bool mirror:{false,true}) {
                auto uv=Foliage::spray(Spray(n),mirror);
                CHECK((uv.root.x>uv.tip.x)==mirror);
                for(V2 p:{uv.root,uv.tip}) {
                    CHECK(p.x*Foliage::width>u && p.x*Foliage::width<u+w);
                    CHECK(p.y*Foliage::height>v && p.y*Foliage::height<v+side);
                }
                // The shader's flex weight is 1 - fract(3 * uv.y).
                CHECK(3*uv.root.y>2.99f && 3*uv.tip.y<2.01f);
            }
        }
        int covered=0,soft=0,coarse=0,roots=0;
        // Compare the shadow cutout with an independently averaged 8x8 mip.
        for(int y=0;y<side;y+=8) for(int x=0;x<w;x+=8) {
            int alpha=0;
            for(int k=0;k<8;++k) for(int j=0;j<8;++j) {
                auto p=atlas.cells[(v+y+k)*Foliage::width+u+x+j];
                CHECK(p.x<=p.w && p.y<=p.w && p.z<=p.w);
                if(x+j<4 || x+j>=w-4 || y+k<4 || y+k>=side-4) CHECK(p.w==0);
                if(y+k>=side-12 && p.w>=128) ++roots;
                covered+=p.w>.30f*255;
                soft+=p.w>0 && p.w<255;
                alpha+=p.w;
            }
            if(alpha>.30f*255*64) coarse+=64;
        }
        CHECK(roots>0 && soft>side*w/80);
        CHECK(covered>side*w/10 && covered<side*w*2/3);
        CHECK(coarse>covered*.5f && coarse<covered*1.65f);
    }
    return atlas;
}

void checkBranches(const Foliage& atlas) {
    for(int kind=0;kind<8;++kind) {
        Builder m,far;
        Tree t{V3{},20,4,(kind+.5f)/31.f,0x526344};
        crown(m,t,true);
        crown(far,t,false);
        m.mesh.validate();
        auto& v=m.mesh.vertices;
        unsigned cards=0,cores=0,profiles=0;
        CHECK(far.mesh.vertices.size()==8);
        for(size_t i=0;i<v.size();++i) {
            if(v[i].tag==Leaves) {
                CHECK(cores<2 && i+3<v.size());
                const auto& other=far.mesh.vertices[4*cores++];
                CHECK(v[i].rgb==other.rgb && v[i].u==other.u);
                CHECK(simd_equal(v[i].normal(),other.normal()));
                int slot=int(4*v[i].u)+4*int(3*v[i].v);
                CHECK(slot>=0 && slot<8 && !(profiles&(1u<<slot)));
                auto conifer=[](int k){return k<3 || k==7;};
                CHECK(conifer(slot)==conifer(kind));
                profiles|=1u<<slot;
                // Only the central woody stem may meet the crop. An abrupt
                // cut through the foliage would leave a horizontal shelf.
                int row=int(v[i].v*Foliage::height),occupied=0;
                int start=row*Foliage::width+(slot%4)*Foliage::tile;
                for(int j=0;j<Foliage::tile;++j) occupied+=atlas.cells[start+j].w>.30f*255;
                CHECK(occupied>0 && occupied<24);
                i+=3;
                continue;
            }
            if(v[i].tag!=Bough) continue;
            CHECK(i+3<v.size() && v[i+3].tag==Bough);
            auto width=v[i+1].position()-v[i].position();
            auto growth=v[i+3].position()-v[i].position();
            // An acute angle here causes a long thin streak near the top.
            CHECK(simd_length(width)>.1f && simd_length(growth)>.1f);
            CHECK(simd_length(width)<=simd_length(growth)+.001f);
            CHECK(std::abs(simd_dot(unit(width),unit(growth)))<.001f);
            CHECK(v[i].v>.99f && v[i+3].v<.68f);
            ++cards;
            i+=3;
        }
        CHECK(cards>=20 && cards<=31);
        CHECK(cores==2 && (profiles&(1u<<kind)));
    }
}

void checkApproach(const Ground& field,const std::filesystem::path& assets) {
    Ground rebuilt(field.track,assets);
    const auto stations=field.track.stations();
    unsigned ties=0;
    for(size_t i=1;i<stations.size();++i) {
        const auto& a=stations[i-1];
        const auto& b=stations[i];
        V2 point=(a.point+b.point)*.5f;
        float distance=simd_distance_squared(point,a.point);
        if(distance!=simd_distance_squared(point,b.point)) continue;
        ++ties;
        float gap;
        float height=field.height(point,&gap);
        float side=simd_dot(point-a.point,rightOf(a.forward));
        CHECK(std::abs(gap-(std::sqrt(distance)-a.boundary(side)))<.0001f);
        CHECK(height==rebuilt.height(point));
        CHECK(simd_equal(field.approach(point),rebuilt.approach(point)));
    }
    CHECK(ties>10);
}

void checkGums(const Ground& field) {
    SectorBuilder m;
    bushland(m,field);
    const auto& v=m.mesh.vertices;
    unsigned count=0;
    for(size_t i=0;i<v.size();++i) {
        if(v[i].tag!=Bough || v[i].u<.5f || v[i].u>=.75f) continue;
        CHECK(i+3<v.size() && v[i+3].tag==Bough);
        auto width=v[i+1].position()-v[i].position();
        auto growth=v[i+3].position()-v[i].position();
        CHECK(std::abs(simd_dot(unit(width),unit(growth)))<.001f);
        CHECK(simd_length(width)<=simd_length(growth)+.001f);
        i+=3;
        ++count;
    }
    CHECK(count>4000);
}

// A far card can still be visible when the underlying 5 m terrain changes to
// 20 m. Check both triangles at the root of every full-height Spa crown.
void checkForest(const Ground& field,const std::filesystem::path& assets) {
    auto scene=buildScenery(field.track,assets);
    auto& vertices=scene.mesh.vertices;
    unsigned count=0;
    float gap=-1.e6f,clearance=1.e6f;
    for(size_t i=0;i<vertices.size();++i) {
        auto& v=vertices[i];
        if(v.tag!=Leaves) continue;
        CHECK(i+3<vertices.size() && vertices[i+3].tag==Leaves);
        // A cropped card in a close tree starts partway up the 3D trunk.
        float row=3*v.v;
        if(row-std::floor(row)>.98f) {
            auto root=(v.position()+vertices[i+1].position())*.5f;
            float fine=field.surface(horizontal(root)),coarse=field.surface(horizontal(root),true);
            float top=vertices[i+2].y;
            float visibleBase=std::lerp(root.y,top,.009f);
            gap=std::max(gap,visibleBase-std::min(fine,coarse));
            clearance=std::min(clearance,top-std::max(fine,coarse));
            ++count;
        }
        i+=3;
    }
    std::printf("%u forest cards | %.3f m highest base | %.3f m lowest top\n",count,gap,clearance);
    CHECK(count>120000 && gap<=0 && clearance>1);
}

void checkRails(const Ground& field) {
    SectorBuilder m;
    landmarks(m,field);
    const auto& vertices=m.mesh.vertices;
    unsigned count=0;
    for(size_t i=0;i<vertices.size();++i) {
        auto& v=vertices[i];
        if(v.tag!=Bough || v.u<.875f) continue;
        CHECK(i+3<vertices.size() && vertices[i+3].tag==Bough);
        auto root=(v.position()+vertices[i+1].position())*.5f;
        auto hit=field.track.project(horizontal(root));
        float x=std::abs(hit.offset);
        CHECK(hit.surface==Surface::grass);
        CHECK(x>hit.road.width+2.4f && x<hit.road.boundary(hit.offset)-.20f);
        float y=hit.height()+Track::elevation(x,hit.road.width);
        CHECK(root.y<y && root.y>y-.06f);
        ++count;
        i+=3;
    }
    std::printf("%u grass cards along the mountain and Conrod straight guardrails\n",count);
    CHECK(count>2500 && count<4500);
}

void checkVerges(const Track& track,const Ground* field) {
    SectorBuilder m;
    grassVerges(m,track,field);
    m.mesh.validate();
    const auto& vertices=m.mesh.vertices;
    CHECK(vertices.size()>1200 && vertices.size()<13000 && vertices.size()%4==0);
    CHECK(!m.batches.empty() && m.batches.size()<=size_t(std::ceil(track.length()/128.f)));
    for(auto& batch:m.batches) {
        CHECK(batch.minDistance==0 && batch.maxDistance<=110);
        for(U32 j=batch.first;j<batch.first+batch.count;++j) {
            auto point=vertices[m.mesh.indices[j]].position();
            CHECK(simd_distance(point,xyz(batch.sphere))+.06f<batch.sphere.w);
        }
    }
    float clearance=1.e6f;
    for(size_t i=0;i<vertices.size();i+=4) {
        auto root=(vertices[i].position()+vertices[i+1].position())*.5f;
        auto road=track.project(horizontal(root));
        float distance=std::abs(road.offset);
        clearance=std::min(clearance,distance-road.road.width);
        if(distance<road.road.boundary(road.offset)) {
            CHECK(track.outerSurface(road.road.distance)==Surface::grass);
            CHECK(root.y<road.height()+Track::elevation(distance,road.road.width));
        } else if(field) {
            CHECK(root.y<field->surface(horizontal(root)));
        }
        float height=vertices[i+3].y-vertices[i].y;
        CHECK(height>.10f && height<.70f);
        for(int k=0;k<4;++k) {
            auto& v=vertices[i+k];
            CHECK(v.tag==Bough && v.u>.875f && v.u<1 && v.v>2.f/3 && v.v<1);
        }
    }
    std::printf("%s | %zu grass cards | %.2f m minimum distance from track edge\n",
                track.name(),vertices.size()/4,clearance);
    CHECK(clearance>2.3f);
}
}

int main(int argc,char** argv) {
    CHECK(argc==2);
    checkBranches(checkAtlas());
    for(auto circuit:circuits) {
        Track track(circuit,argv[1]);
        std::unique_ptr<Ground> field;
        if(track.elevated()) {
            field=std::make_unique<Ground>(track,argv[1]);
            checkApproach(*field,argv[1]);
        }
        if(track.spa()) checkForest(*field,argv[1]);
        if(track.mountain()) {
            checkRails(*field);
            checkGums(*field);
        }
        checkVerges(track,field.get());
    }
}
