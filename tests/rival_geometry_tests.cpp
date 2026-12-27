#include "Check.hpp"
#include "world/RivalGeometry.hpp"
#include "render/Coverage.hpp"
#include "sim/Vehicle.hpp"
#include <cstdio>
using namespace autodromo;

// Compare actual triangles, including their original colours, normals and
// deformation anchors. A nonempty lamp can still have lost entire strips.
static std::vector<U32> fineFeatures(const Mesh& m,IndexRange range,bool medium) {
    std::vector<U32> indices;
    for(U32 i=range.first;i<range.first+range.count;i+=3) {
        auto vertex=[&](U32 k)->const Vertex&{return m.vertices[m.indices[i+k]];};
        auto& v=vertex(0);
        auto part=v.tag>>16,mat=v.tag&65535;
        if(mat==HeadLight || mat==RearLight || mat==StopLight || mat==ReverseLight) {
            float outward=mat==HeadLight?-1.f:1.f;
            if(v.nz*outward<0 || vertex(1).nz*outward<0 || vertex(2).nz*outward<0) continue;
        } else if(!medium || (part!=WiperLeft && part!=WiperRight &&
                              !(part==Body && v.u==float(RearWing)))) continue;
        for(U32 k=0;k<3;++k) indices.push_back(m.indices[i+k]);
    }
    return indices;
}

int main(int argc,char** argv) {
    CHECK(argc==2);
    for(auto car:cars) {
        Mesh m=Mesh::load(std::filesystem::path(argv[1])/spec(car).asset);
        splitCoverage(m,m.glassCount,m.cabinFirst-m.glassCount);
        auto original=m.indices;
        auto detail=RivalGeometry::append(m);
        CHECK(detail.medium.first==original.size());
        CHECK((detail.wing.count>0)==(car==Car::bruma || car==Car::filo));
        CHECK(detail.wing.first+detail.wing.count<=m.cabinFirst);
        for(U32 j=0;j<m.cabinFirst;++j) {
            auto& v=m.vertices.at(original[j]);
            bool wing=(v.tag>>16)==Body && v.u==float(RearWing);
            CHECK(wing==(j>=detail.wing.first && j<detail.wing.first+detail.wing.count));
        }
        CHECK(detail.medium.count<m.cabinFirst*.75 && detail.distant.count<detail.medium.count*.64);
        CHECK(detail.distant.count>1000 && detail.distant.first+detail.distant.count==m.indices.size());
        CHECK(detail.glazing.first==detail.medium.first && detail.glazing.count>0);
        CHECK(detail.glazing.first+detail.glazing.count<detail.deck.first);
        CHECK(detail.deck.count>0 && detail.deck.first+detail.deck.count==detail.medium.first+detail.medium.count);
        CHECK(detail.windows({},m.glassCount).count==m.glassCount);
        CHECK(detail.windows(detail.distant,m.glassCount).count==0);
        CHECK(detail.windows(detail.medium,m.glassCount).count==detail.glazing.count);
        CHECK(std::equal(original.begin(),original.end(),m.indices.begin()));
        CHECK(!detail.select(145,false).count && detail.select(145,true).count==detail.medium.count);
        CHECK(detail.select(21,false).count==detail.distant.count);
        CHECK(!detail.select(108.01f,false).count && detail.select(108,false).count==detail.medium.count);
        for(bool mirror:{false,true}) {
            CHECK(detail.select(32.01f,mirror).count==detail.medium.count);
            CHECK(detail.select(32,mirror).count==detail.distant.count);
        }
        for(auto range:{detail.medium,detail.distant}) {
            CHECK(range.count%3==0);
            std::array<bool,PartCount> parts{};
            std::array<bool,MaterialCount> materials{};
            for(unsigned j=range.first;j<range.first+range.count;j+=3) {
                auto a=m.indices.at(j),b=m.indices.at(j+1),c=m.indices.at(j+2);
                auto tag=m.vertices.at(a).tag;
                CHECK(a!=b && b!=c && c!=a);
                CHECK(tag==m.vertices.at(b).tag && tag==m.vertices.at(c).tag);
                parts[tag>>16]=true;
                materials[tag&65535]=true;
                if(range.first==detail.medium.first) {
                    CHECK(((tag&65535)==Glass)==(j<detail.glazing.first+detail.glazing.count));
                    CHECK(((tag&65535)==Deck)==(j>=detail.deck.first));
                }
            }
            for(auto part:{Body,FrontLeft,FrontRight,RearLeft,RearRight}) CHECK(parts[part]);
            for(auto mat:{Glass,Paint,RearLight,HeadLight,StopLight,ReverseLight,Rubber}) CHECK(materials[mat]);
            bool medium=range.first==detail.medium.first;
            CHECK(parts[Helmet]==medium && parts[Steering]==medium && parts[Torso]==medium);
            if(medium) CHECK(parts[WiperLeft] && parts[WiperRight]);
            CHECK(fineFeatures(m,range,medium)==fineFeatures(m,{0,m.cabinFirst},medium));
            CHECK(!materials[Screen] && !materials[LapDisplay]);
        }
        std::printf("%s | full %zu, medium %u, distant %u triangles\n",spec(car).id,original.size()/3,
                    detail.medium.count/3,detail.distant.count/3);
    }
}
