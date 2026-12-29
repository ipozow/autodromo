#include "Check.hpp"
#include "world/RivalGeometry.hpp"
#include "render/Coverage.hpp"
#include "render/View.hpp"
#include "render/DriverRig.hpp"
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

static void checkCabin(const Mesh& mesh,const CabinGeometry& cabin,U32 total) {
    FrameData camera{};
    for(auto& matrix:camera.model) matrix=matrix_identity_float4x4;
    auto look=[&](V3 direction){
        camera.vp=reversePerspective(degrees(65),16.f/9.f,.047f,14500.f)*
                  lookAt(pilot::eye,pilot::eye+direction);
    };
    look(V3{0,-1.236f,-7.8f});
    CHECK(cabin.usable(camera));
    CHECK(cabin.solid.count>0 && cabin.deck.count>0);
    CHECK(cabin.solid.first+cabin.solid.count==cabin.deck.first);
    CHECK(cabin.solid.count+cabin.deck.count<(total-mesh.glassCount)*.84f);
    // Every omitted triangle is either behind the eye, a helmet or
    // entirely inside the opening. Keep the order within both passes.
    auto solid=cabin.solid.first,deck=cabin.deck.first;
    for(U32 i=mesh.glassCount;i<total;i+=3) {
        auto& first=mesh.vertices.at(mesh.indices.at(i));
        auto& cursor=needsCoverage(first.tag)?deck:solid;
        if(std::equal(mesh.indices.begin()+i,mesh.indices.begin()+i+3,mesh.indices.begin()+cursor)) {
            cursor+=3;
            continue;
        }
        bool hidden=true,opening=true;
        for(U32 k=0;k<3;++k) {
            auto& v=mesh.vertices.at(mesh.indices.at(i+k));
            hidden&=(camera.vp*vec4(v.position(),1)).w<-.1f;
            opening&=(v.tag&65535)==Deck && std::abs(v.x)<.735f && v.z>-.64f && v.z<1.345f;
        }
        CHECK(hidden || opening || (first.tag>>16)==Helmet);
    }
    CHECK(solid==cabin.deck.first && deck==cabin.deck.first+cabin.deck.count);
    camera.tyres.y=.04f;
    CHECK(!cabin.usable(camera));
    camera.tyres.y=0;
    camera.panels.x=.4f;
    CHECK(!cabin.usable(camera));
    camera.panels.x=0;
    camera.model[HubRearLeft]=translation(V3{0,0,-.98f});
    CHECK(!cabin.usable(camera));
    camera.model[HubRearLeft]=matrix_identity_float4x4;
    look(V3{0,0,1});
    CHECK(!cabin.usable(camera));
    look(V3{1,0,0});
    CHECK(!cabin.usable(camera));
}
static void checkDash(const Mesh& mesh,IndexRange dash,U32 total) {
    U32 j=dash.first;
    unsigned seen=0;
    for(U32 i=mesh.cabinFirst;i<total;i+=3) {
        auto v=[&](unsigned k)->const Vertex& {return mesh.vertices.at(mesh.indices.at(i+k));};
        unsigned part=v(0).tag>>16;
        if(j<dash.first+dash.count &&
           std::equal(mesh.indices.begin()+i,mesh.indices.begin()+i+3,mesh.indices.begin()+j)) {
            seen|=1u<<part;
            j+=3;
            continue;
        }
        if(part==Helmet) continue;
        CHECK(part==Body);
        // Require a common clip plane. Three clipped points with different
        // side codes can still cover samples in the middle of the glass.
        unsigned outside=63;
        for(int k=0;k<3;++k) {
            auto [x,y,z]=std::array{v(k).x,v(k).y,v(k).z};
            outside&=(x<-.81f) | (x>.81f)<<1 | (y<.61f)<<2 | (y>1)<<3 | (z<-.865f)<<4 | (z>.175f)<<5;
        }
        CHECK(outside);
    }
    CHECK(j==dash.first+dash.count && !(seen&(1u<<Helmet)));
    for(auto part:{Steering,GloveLeft,GloveRight,Body}) CHECK(seen&(1u<<part));
    std::printf("Windscreen reflection | %u -> %u triangles\n",(total-mesh.cabinFirst)/3,dash.count/3);
    CHECK(dash.count<(total-mesh.cabinFirst)*.94f);
}
static void checkDoors(const Mesh& mesh,const RivalGeometry& lod,Car model,const Track& road) {
    Vehicle vehicle(road,model);
    Request request{};
    request.car=model;
    request.camera=Camera::cabin;
    request.width=2700; request.height=800;
    for(unsigned side=0;side<2;++side) {
        auto& lens=lod.doors[side];
        CHECK(lens.flank.count && lens.flank.count<lod.medium.count*.46f);
        CHECK(lens.flank.first>lod.medium.first+lod.medium.count);
        for(unsigned j=0;j<9;++j) {
            vehicle.reset(j*127.31f);
            request.pose=vehicle.state();
            request.pose.pitch=.093f*std::sin(2.1f*j);
            request.pose.roll=.135f*std::cos(2.9f*j);
            for(auto& wheel:request.pose.wheels) wheel.angle=1.32f*j;
            auto frame=makeFrame(request,Atmosphere{.sun=unit(V3{1,2,1})},V3{},2700,800,road);
            auto mirror=doorMirror(frame,side==0);
            CHECK(mirror && lens.usable(*mirror));
            // Each removed primitive lies completely behind one plane.
            // Retained triangles use the exact original index sequence.
            U32 cursor=lens.flank.first;
            for(U32 i=lod.medium.first;i<lod.medium.first+lod.medium.count;i+=3) {
                if(cursor<lens.flank.first+lens.flank.count && std::equal(
                    mesh.indices.begin()+i,mesh.indices.begin()+i+3,mesh.indices.begin()+cursor)) {
                    cursor+=3;
                    continue;
                }
                auto p=[&](unsigned n) {
                    auto& v=mesh.vertices[mesh.indices[i+n]];
                    return mirror->model[v.tag>>16]*vec4(v.position(),1.f);
                };
                auto a=p(0),b=p(1),c=p(2);
                bool hidden=false;
                for(auto plane:mirror->planes)
                    hidden|=std::max({simd_dot(plane,a),simd_dot(plane,b),simd_dot(plane,c)})<-.01f;
                CHECK(hidden);
            }
            CHECK(cursor==lens.flank.first+lens.flank.count);
            mirror->panels.y=.001f;
            CHECK(!lens.usable(*mirror));
            mirror->panels={};
            mirror->tyres.w=.1f;
            CHECK(!lens.usable(*mirror));
            mirror->tyres={};
            for(auto& plane:mirror->planes) plane=V4{0,0,0,1};
            CHECK(!lens.usable(*mirror));
        }
    }
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    Track road;
    for(auto car:cars) {
        Mesh m=Mesh::load(std::filesystem::path(argv[1])/spec(car).asset);
        splitCoverage(m,m.glassCount,m.cabinFirst-m.glassCount);
        auto original=m.indices;
        auto detail=RivalGeometry::append(m);
        CHECK(detail.medium.first==original.size());
        checkCabin(m,detail.cabin,detail.medium.first);
        checkDash(m,detail.cabin.dashboard,detail.medium.first);
        checkDoors(m,detail,car,road);
        CHECK((detail.wing.count>0)==(car==Car::bruma || car==Car::filo));
        CHECK(detail.wing.first+detail.wing.count<=m.cabinFirst);
        for(U32 j=0;j<m.cabinFirst;++j) {
            auto& v=m.vertices.at(original[j]);
            bool wing=(v.tag>>16)==Body && v.u==float(RearWing);
            CHECK(wing==(j>=detail.wing.first && j<detail.wing.first+detail.wing.count));
        }
        CHECK(detail.roadDriver.count+20000*3<detail.passenger.count);
        for(auto inside:{detail.passenger,detail.roadDriver}) {
            CHECK(inside.first>=detail.medium.first+detail.medium.count);
            CHECK(inside.count%3==0 && inside.count<(original.size()-m.cabinFirst)*.52f);
            std::array<bool,PartCount> articulated{};
            for(U32 j=inside.first;j<inside.first+inside.count;j+=3) {
                auto a=m.indices.at(j),b=m.indices.at(j+1),c=m.indices.at(j+2);
                auto tag=m.vertices.at(a).tag;
                CHECK(tag==m.vertices.at(b).tag && tag==m.vertices.at(c).tag);
                CHECK(a!=b && b!=c && c!=a);
                articulated[tag>>16]=true;
            }
            for(auto joint:{Body,Steering,Helmet,GloveLeft,GloveRight,Torso}) CHECK(articulated[joint]);
        }
        auto roof=detail.roadRoof;
        CHECK(roof.count && roof.count%3==0 && roof.first>=detail.roadDriver.first+detail.roadDriver.count);
        U32 cursor=roof.first;
        for(U32 i=m.glassCount;i<m.cabinFirst;i+=3) {
            if((m.vertices[original[i]].tag&65535)!=Deck) continue;
            auto underGlass=[&](U32 j) {
                auto& v=m.vertices.at(original[i+j]);
                return std::abs(v.x)<.735f && v.z>-.64f && v.z<1.345f;
            };
            if(cursor<roof.first+roof.count && std::equal(original.begin()+i,original.begin()+i+3,m.indices.begin()+cursor))
                cursor+=3;
            else CHECK(underGlass(0) && underGlass(1) && underGlass(2));
        }
        CHECK(cursor==roof.first+roof.count);
        CHECK(detail.medium.count<m.cabinFirst*.75 && detail.distant.count<detail.medium.count*.64);
        CHECK(detail.distant.count>1000 && detail.distant.first+detail.distant.count==m.indices.size());
        CHECK(detail.glazing.first==detail.medium.first && detail.glazing.count>0);
        CHECK(detail.glazing.first+detail.glazing.count<detail.deck.first);
        CHECK(detail.deck.count>0 && detail.deck.first+detail.deck.count==detail.medium.first+detail.medium.count);
        CHECK(detail.windows({},m.glassCount).count==m.glassCount);
        CHECK(detail.windows(detail.distant,m.glassCount).count==0);
        CHECK(detail.windows(detail.medium,m.glassCount).count==detail.glazing.count);
        CHECK(std::equal(original.begin(),original.end(),m.indices.begin()));
        CHECK(detail.select(145,false).count==detail.close.count && detail.select(145,true).count==detail.medium.count);
        CHECK(detail.select(196.f,false).count==detail.close.count && !detail.select(196.01f,false).count);
        CHECK(detail.close.count>detail.medium.count && detail.close.count<original.size()*.64f);
        CHECK(detail.closeGlass.count==m.glassCount && detail.closeGlass.first==detail.close.first);
        CHECK(std::equal(original.begin(),original.begin()+m.glassCount,m.indices.begin()+detail.close.first));
        CHECK(detail.closeDeck.first+detail.closeDeck.count==detail.close.first+detail.close.count);
        CHECK(detail.select(60.99f,false).count==detail.reflected.count);
        CHECK(detail.select(61.f,false).count==detail.medium.count);
        CHECK(detail.select(33.f,false,true).count==detail.medium.count && !detail.select(109.f,false,true).count);
        CHECK(detail.select(21,false).count==detail.distant.count);
        CHECK(detail.select(108.01f,false).count==detail.close.count && detail.select(108,false).count==detail.medium.count);
        CHECK(detail.reflected.count<detail.medium.count*.78f && detail.reflected.count>detail.distant.count);
        CHECK(detail.select(95.99f,true).count==detail.reflected.count);
        CHECK(detail.select(96.f,true).count==detail.medium.count);
        CHECK(detail.windows(detail.reflected,m.glassCount).count==detail.reflectedGlass.count);
        CHECK(detail.reflectedGlass.count>0 && detail.reflectedDeck.count>0);
        for(bool mirror:{false,true}) {
            CHECK(detail.select(32.01f,mirror).count==detail.reflected.count);
            CHECK(detail.select(32,mirror).count==detail.distant.count);
        }
        for(auto range:{detail.close,detail.medium,detail.reflected,detail.distant}) {
            CHECK(range.count%3==0);
            std::array<bool,PartCount> parts{};
            std::array<bool,MaterialCount> materials{};
            for(unsigned j=range.first;j<range.first+range.count;j+=3) {
                auto a=m.indices.at(j),b=m.indices.at(j+1),c=m.indices.at(j+2);
                auto tag=m.vertices.at(a).tag;
                CHECK(a!=b && b!=c && c!=a);
                CHECK(!m.vertices.at(a).undertray() && !m.vertices.at(b).undertray() && !m.vertices.at(c).undertray());
                CHECK(tag==m.vertices.at(b).tag && tag==m.vertices.at(c).tag);
                parts[tag>>16]=true;
                materials[tag&65535]=true;
                if(range.first!=detail.distant.first) {
                    auto glass=detail.windows(range,m.glassCount);
                    auto deck=detail.roof(range);
                    CHECK(((tag&65535)==Glass)==(j<glass.first+glass.count));
                    CHECK(((tag&65535)==Deck)==(j>=deck.first));
                }
            }
            for(auto part:{Body,FrontLeft,FrontRight,RearLeft,RearRight}) CHECK(parts[part]);
            for(auto mat:{Glass,Paint,RearLight,HeadLight,StopLight,ReverseLight,Rubber}) CHECK(materials[mat]);
            bool medium=range.first!=detail.distant.first;
            CHECK(parts[Helmet]==medium && parts[Steering]==medium && parts[Torso]==medium);
            if(medium) CHECK(parts[WiperLeft] && parts[WiperRight]);
            CHECK(fineFeatures(m,range,medium)==fineFeatures(m,{0,m.cabinFirst},medium));
            CHECK(!materials[Screen] && !materials[LapDisplay]);
        }
        std::printf("%s | full %zu, medium %u, distant %u triangles\n",spec(car).id,original.size()/3,
                    detail.medium.count/3,detail.distant.count/3);
    }
}
