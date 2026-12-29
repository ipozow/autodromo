#include "Crowd.hpp"
#include "SectorBuilder.hpp"

namespace autodromo {
using landscape::up;
static_assert(sizeof(Spectator)==48 && alignof(Spectator)==16);

void Audience::fill(V3 origin,V3 rise,V3 across,V3 front,int rows,int columns) {
    // A deterministic pattern of late arrivals, empty seats and groups in
    // shared colours. Keep the aisles and structural supports unobstructed.
    constexpr U32 shirts[]{0x263448,0xE4EBE2,0xD62723,0xE5A431,0x30303B,0xE06F12,0xF3EFE2,
        0xBB1626,0x3B6178,0x262834,0xC4B97A,0x098F93,0x844275,0x2764A1,0x2D4741,0x42538D};
    constexpr U32 skin[]{0xBC7954,0xF3B58C,0xE5A577,0xAA6649,0x784331,0xF3B995,0xD38B5F,0x91553E};
    constexpr U32 pants[]{0x17212E,0x334364,0x393E41,0x606364,0x475364,0x252538,0x302F32,0x28313A};
    constexpr U32 hair[]{0x331B18,0x282119,0x503228,0xD4AD72,0x1D1512,0x98846D,0x493227,0xBEC2C8};
    landscape::Random rng{0x51acb39u+U32(blocks.size())*0x69f3629u};
    landscape::Random traits{rng.bits^0x76cd38b1u};
    U32 first=U32(seats.size());
    float fill=.58f+.32f*rng();
    auto section=shirts[unsigned(rng()*16)];
    V3 low=origin,high=origin;
    for(int row=0;row<rows;++row) {
        bool present=false;
        for(int j=0;j<columns;++j) {
            if(!j || rng()>.33f) present=rng()<fill;
            if(!present) continue;
            auto p=origin+rise*float(row)+across*(j-(columns-1)*.5f+.09f*(rng()-.5f));
            V3 dir=unit(front+simd_cross(up,front)*(.44f*rng()-.22f));
            float stature=.87f+.22f*rng(),phase=rng()*tau;
            auto jacket=rng()<.29f?section:shirts[unsigned(rng()*16)];
            bool capped=rng()<.49f;
            float interest=(rng()<.19f?.74f:.06f)+.21f*rng();
            U32 head=capped?(rng()<.51f?jacket:shirts[unsigned(rng()*16)]):hair[unsigned(rng()*8)];
            // Keep the random stream for the seating plan independent of clothing.
            // The top rows can rise together when the leaders approach.
            U32 build=U32(traits()*256), stance=(row==rows-1 || traits()<.084f)?2:interest>.7f?1:0;
            U32 accessories=(traits()<.38f?1u:0u) | (traits()<.28f?2u:0u);
            U32 pattern=U32(traits()*6);
            seats.push_back({vec4(p,stature),V4{dir.x,dir.z,phase,capped?interest:-interest},
                             {jacket | (build<<24),skin[unsigned(rng()*8)] | (stance<<24),
                              pants[unsigned(rng()*8)] | (accessories<<24),head | (pattern<<24)}});
            low=simd_min(low,p);
            high=simd_max(high,p);
        }
    }
    if(seats.size()>first) blocks.push_back({vec4(.5f*(low+high),simd_length(high-low)*.5f+1.92f),
                                            front,first,U32(seats.size())-first});
}
namespace {
// The local origin is the seat pan. +Z faces the circuit. Vertex RGB carries
// a palette index and V identifies the joint for the vertex shader.
enum Garment : U32 { Jacket, Skin, Denim, Hair };
struct Ring {float y,z,width,depth;};
void profile(Builder& m,Garment part,int n,std::initializer_list<Ring> rings,float weight=0) {
    auto first=U32(m.mesh.vertices.size());
    int i=0;
    for(auto r:rings) {
        float slope=i==0?-.57f:i+1==int(rings.size())?.74f:0;
        for(int j=0;j<n;++j) {
            float a=tau*j/n,c=std::cos(a),s=std::sin(a);
            m.vertex(V3{c*r.width,r.y,r.z+s*r.depth},unit(V3{c,slope,s}),{Matte,part},V2{0,weight});
            if(!i) continue;
            U32 a0=first+(i-1)*n+j,b0=first+(i-1)*n+(j+1)%n;
            m.tri(a0,a0+n,b0);
            m.tri(a0+n,b0+n,b0);
        }
        ++i;
    }
}
void limb(Builder& m,V3 a,V3 b,float radius,Garment part,FanJoint joint) {
    auto axis=unit(b-a);
    V3 right=unit(simd_cross(axis,V3{1,0,0}));
    V3 side=simd_cross(axis,right);
    auto first=U32(m.mesh.vertices.size());
    for(int j=0;j<4;++j) {
        float t=(j+.5f)*tau*.25f;
        V3 n=right*std::cos(t)+side*std::sin(t);
        m.vertex(a+n*radius,n,{Matte,part},{0,float(joint)});
        m.vertex(b+n*(.9f*radius),n,{Matte,part},{0,float(joint)});
        U32 i=first+2*j,k=first+2*((j+1)%4);
        m.tri(i,k,i+1);
        m.tri(i+1,k,k+1);
    }
    m.tri(first+1,first+3,first+5);
    m.tri(first+1,first+5,first+7);
}
}
CrowdMesh::CrowdMesh() {
    Builder b;
    for(int lod=0;lod<3;++lod) {
        auto& range=level[lod];
        range.first=U32(b.mesh.indices.size());
        if(!lod) {
            profile(b,Jacket,6,{{.008f,0,.171f,.121f},{.21f,.035f,.184f,.132f},
                {.462f,.051f,.231f,.131f},{.529f,.056f,.08f,.07f}});
            profile(b,Skin,5,{{.47f,.056f,.061f,.061f},{.602f,.087f,.067f,.063f}});
            profile(b,Skin,6,{{.561f,.096f,.066f,.069f},{.641f,.087f,.1f,.113f},
                              {.744f,.076f,.098f,.104f}},1);
            profile(b,Hair,6,{{.69f,.069f,.107f,.115f},{.763f,.072f,.097f,.101f},
                              {.803f,.064f,.005f,.005f}},1);
            // The bill folds inside the head for bareheaded spectators.
            auto accessory=[&](V3 p,V3 size,Garment color,FanJoint joint) {
                auto first=b.mesh.vertices.size();
                b.box(p,size,{Matte,color});
                for(size_t i=first;i<b.mesh.vertices.size();++i) b.mesh.vertices[i].v=float(joint);
            };
            accessory(V3{0,.716f,.196f},V3{.157f,.021f,.087f},Hair,FanCap);
            accessory(V3{0,.659f,.181f},V3{.17f,.036f,.027f},Denim,FanShades);
            accessory(V3{-.083f,.425f,.171f},V3{.056f,.051f,.014f},Jacket,FanMark);
            profile(b,Jacket,7,{{.482f,.062f,.148f,.11f},{.517f,.066f,.108f,.097f},
                               {.551f,.083f,.088f,.082f}},FanScarf);
            for(float s:{-1.f,1.f}) {
                V3 shoulder{s*.175f,.46f,.065f},elbow{s*.22f,.205f,.129f},wrist{s*.104f,.185f,.35f};
                V3 cuff=shoulder*.35f+elbow*.65f;
                limb(b,shoulder,cuff,.079f,Jacket,FanSleeve);
                limb(b,cuff,elbow,.064f,Skin,FanSleeve);
                limb(b,elbow,wrist,.058f,Skin,FanWrist);
                limb(b,wrist,V3{s*.084f,.179f,.417f},.055f,Skin,FanWrist);
                V3 knee{s*.114f,.068f,.38f};
                limb(b,V3{s*.084f,.073f,.024f},knee,.109f,Denim,FanThigh);
                limb(b,knee,V3{s*.113f,-.315f,.393f},.076f,Denim,FanLower);
                limb(b,V3{s*.113f,-.315f,.393f},V3{s*.113f,-.322f,.553f},.079f,Denim,FanLower);
            }
        } else {
            int n=lod==1?5:3;
            profile(b,Jacket,n,{{0,.059f,.195f,.129f},{.46f,.058f,.25f,.14f},
                                 {.53f,.062f,.03f,.033f}});
            profile(b,Skin,n,{{.506f,.069f,.077f,.082f},{.696f,.086f,.115f,.126f}},1);
            profile(b,Hair,n,{{.695f,.086f,.115f,.126f},{.82f,.067f,.005f,.005f}},1);
            if(lod==1) {
                profile(b,Denim,4,{{.014f,.19f,.168f,.18f},{.133f,.204f,.204f,.212f}},FanThigh);
                // Two segments of a raised sleeve cost four triangles per arm.
                for(float s:{-1.f,1.f}) {
                    auto strip=[&](V3 a,V3 d,Garment colour,FanJoint joint) {
                        V3 w{s*.056f,0,0};
                        b.quad(a-w,a+w,d+w,d-w,{Matte,colour},{0,0,1},
                               {0,float(joint)},{1,float(joint)});
                    };
                    V3 elbow{s*.22f,.205f,.129f};
                    strip(V3{s*.175f,.46f,.065f},elbow,Jacket,FanSleeve);
                    strip(elbow,V3{s*.084f,.179f,.417f},Skin,FanWrist);
                }
            }
        }
        range.count=U32(b.mesh.indices.size())-range.first;
    }
    b.mesh.validate();
    mesh=std::move(b.mesh);
}
}
