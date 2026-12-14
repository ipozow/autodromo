#include "Check.hpp"
#include "world/RivalGeometry.hpp"
#include "render/Coverage.hpp"
#include "sim/Vehicle.hpp"
#include <cstdio>
using namespace autodromo;

int main(int argc,char** argv) {
    CHECK(argc==2);
    for(auto car:cars) {
        Mesh m=Mesh::load(std::filesystem::path(argv[1])/spec(car).asset);
        splitCoverage(m,m.glassCount,m.cabinFirst-m.glassCount);
        auto original=m.indices;
        auto detail=RivalGeometry::append(m);
        CHECK(detail.medium.first==original.size());
        CHECK(detail.medium.count<m.cabinFirst*.75 && detail.distant.count<detail.medium.count*.64);
        CHECK(detail.distant.count>1000 && detail.distant.first+detail.distant.count==m.indices.size());
        CHECK(std::equal(original.begin(),original.end(),m.indices.begin()));
        CHECK(!detail.select(145,false).count && detail.select(145,true).count==detail.medium.count);
        CHECK(detail.select(21,false).count==detail.distant.count);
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
            }
            for(auto part:{Body,FrontLeft,FrontRight,RearLeft,RearRight}) CHECK(parts[part]);
            for(auto mat:{Glass,Paint,RearLight,HeadLight,Rubber}) CHECK(materials[mat]);
            CHECK(!materials[Screen] && !materials[LapDisplay]);
        }
        std::printf("%s | full %zu, medium %u, distant %u triangles\n",spec(car).id,original.size()/3,
                    detail.medium.count/3,detail.distant.count/3);
    }
}
