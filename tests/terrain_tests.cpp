#include "Check.hpp"
#include "world/BathurstLand.hpp"
#include <array>
#include <limits>

using namespace autodromo;
using namespace autodromo::landscape;
namespace {
struct Triangles {
    V2 corner;
    int nx,nz,step;
    std::vector<std::array<U32,2>> ids{size_t(nx*nz)};
    auto& at(V2 p) {
        V2 uv=(p-corner)/float(step);
        CHECK(uv.x>=0 && uv.y>=0 && uv.x<nx && uv.y<nz);
        return ids[unsigned(uv.y)*nx+unsigned(uv.x)];
    }
};
float cross2(V2 a,V2 b) { return a.x*b.y-a.y*b.x; }
}

// Locate roots in the actual indexed surface independently of the builder's
// placement code. A bilinear DEM sample is not the height of either triangle.
int main(int argc,char** argv) {
    CHECK(argc==2);
    Track road(Circuit::panorama,argv[1]);
    Ground field(road,argv[1]);
    SectorBuilder valleyMesh,grove;
    TerrainCover terrain;
    auto start=valley(valleyMesh,field,terrain);
    CHECK(terrain.cells.size()==CellsAcross*CellsAlong);
    CHECK(terrain.limits.x==-1200 && terrain.limits.y==-480);
    bushland(grove,field);
    const auto& m=valleyMesh.mesh;
    auto pt=[&](U32 i){return m.vertices[m.indices[i]].position();};
    Triangles near{{-1200,-480},9*48,13*48,5},far{{-1200,-480},9*12,13*12,20};
    Triangles east{{960,-480},27,39,80};
    for(U32 i=0;i<m.indices.size();i+=3) {
        V2 a=horizontal(pt(i)),b=horizontal(pt(i+1)),c=horizontal(pt(i+2));
        if(std::abs(cross2(b-a,c-a))<.01f) continue; // skirts
        V2 p=(a+b+c)/3.f;
        if(p.y<-480 || p.y>=2640 || p.x<-1200 || p.x>=3120) continue;
        auto& slot=(p.x>=960?east:(i<start?far:near)).at(p);
        CHECK(slot[1]==0);
        slot[slot[0]!=0]=i+1;
    }
    for(auto s:{&near,&far,&east}) for(auto pair:s->ids) CHECK(pair[0] && pair[1]);
    auto height=[&](V2 p,Triangles& grid) {
        for(auto i:(p.x>=960?east:grid).at(p)) {
            --i;
            V3 a=pt(i),b=pt(i+1),c=pt(i+2);
            V2 e=horizontal(b-a),f=horizontal(c-a),q=p-horizontal(a);
            float u=cross2(q,f)/cross2(e,f),v=cross2(e,q)/cross2(e,f);
            if(u>=-1.e-5f && v>=-1.e-5f && u+v<=1.00001f)
                return a.y+u*(b.y-a.y)+v*(c.y-a.y);
        }
        return std::numeric_limits<float>::quiet_NaN();
    };
    unsigned count=0;
    float maxRootError=0,minimumClearance=1e6f,largestStep=0;
    const auto& crowns=grove.mesh.vertices;
    for(size_t i=0;i<crowns.size();++i) {
        if(crowns[i].tag!=Leaves) continue;
        // Each tree has two crossing sprays with their bases at the root.
        CHECK(i+7<crowns.size() && crowns[i+7].tag==Leaves);
        V3 p=(crowns[i].position()+crowns[i+1].position())*.5f;
        float fine=height(horizontal(p),near);
        float coarse=height(horizontal(p),far);
        CHECK(std::isfinite(fine) && std::isfinite(coarse));
        // One visible crown spans both LODs, also when the two draw ranges
        // have distinct bounding spheres. It must cross both triangles.
        float root=fine<coarse?fine:coarse;
        maxRootError=std::max(maxRootError,std::abs((p.y+.41f)-root));
        largestStep=std::max(largestStep,std::abs(coarse-fine));
        for(int offset:{0,4}) {
            float top=crowns[i+offset+2].y;
            auto clearance=top-std::max(fine,coarse);
            minimumClearance=std::min(minimumClearance,clearance);
        }
        CHECK(std::abs(field.surface(horizontal(p))-fine)<.001f);
        CHECK(std::abs(field.surface(horizontal(p),true)-coarse)<.001f);
        i+=7;
        ++count;
    }
    std::printf("%u trees | max root error %.6f m | min clear %.3f m | LOD range %.3f m\n",
                count,maxRootError,minimumClearance,largestStep);
    CHECK(count>7500 && maxRootError<.001f && minimumClearance>1.12f && largestStep>1);
}
