#include "Check.hpp"
#include "render/DriverRig.hpp"
#include "render/Windscreen.hpp"
#include "sim/Vehicle.hpp"
#include "world/Mesh.hpp"
#include "../shaders/Damage.h"
#include <algorithm>
#include <array>
using namespace autodromo;
namespace {
struct Bounds {
    V3 lo{100,100,100},hi{-100,-100,-100};
    void add(V3 p) {lo=simd_min(lo,p);hi=simd_max(hi,p);}
    bool overlaps(const Bounds& b) const {return simd_all(lo<=b.hi) && simd_all(b.lo<=hi);}
};
struct Triangle {
    V3 a,b,c;
    Bounds bounds;
    Triangle(V3 p,V3 q,V3 r):a(p),b(q),c(r) {bounds.add(a);bounds.add(b);bounds.add(c);}
    // Closed triangle and open segment. Ignore coplanar edges.
    bool cuts(V3 p,V3 q) const {
        // A sightline and its target edge are almost coplanar. Widen
        // before subtracting so the edge cannot mask its own display.
        auto wide=[](V3 v){return simd_double3{v.x,v.y,v.z};};
        auto d=wide(q)-wide(p),u=wide(b)-wide(a),v=wide(c)-wide(a),w=wide(p)-wide(a);
        auto x=simd_cross(d,v),y=simd_cross(w,u);
        double det=simd_dot(x,u);
        if(std::abs(det)<1.e-11) return false;
        double r=simd_dot(w,x)/det,s=simd_dot(d,y)/det,t=simd_dot(v,y)/det;
        return t>0 && t<1 && r>=0 && s>=0 && r+s<=1;
    }
    bool cuts(const Triangle& f) const {
        return cuts(f.a,f.b) || cuts(f.b,f.c) || cuts(f.c,f.a);
    }
};
using Faces=std::vector<Triangle>;
bool clear(const Faces& limb,M4 pose,const Faces& fixed) {
    auto point=[&](V3 p){return xyz(pose*vec4(p,1));};
    Bounds bounds;
    Faces moved;
    moved.reserve(limb.size());
    for(auto& t:limb) {
        auto& f=moved.emplace_back(point(t.a),point(t.b),point(t.c));
        bounds.add(f.bounds.lo);bounds.add(f.bounds.hi);
    }
    for(auto& t:fixed) if(bounds.overlaps(t.bounds)) {
        for(auto& f:moved) if(f.bounds.overlaps(t.bounds) && (t.cuts(f) || f.cuts(t))) return false;
    }
    return true;
}
void wheelClearance(const Mesh& m) {
    for(int i=0;i<4;++i) {
        auto offset=Vehicle::wheelOffset(i);
        V3 hub{offset.x,Vehicle::radius,-offset.y};
        Faces rim,folded,caliper;
        float radius=0,depth=0;
        auto local=[&](U32 j){return m.vertices[m.indices[j]].position()-hub;};
        auto bent=[&](U32 j) {
            auto p=m.vertices[m.indices[j]].position();
            auto q=impact::bentRim(p,i,1.f,55.f);
            CHECK(simd_distance(p,impact::bentRim(p,i,0.f,55.f))==0);
            CHECK(simd_distance(p,impact::bentRim(p,i,1.f,17.f))==0);
            auto d=p-hub;
            float r=std::hypot(d.y,d.z);
            if(r<.19f || r>.30f) CHECK(simd_distance(p,q)==0);
            depth=std::max(depth,simd_distance(p,q));
            return q-hub;
        };
        for(U32 j=0;j<m.cabinFirst;j+=3) {
            U32 tag=m.vertices[m.indices[j]].tag;
            if((tag>>16)==FrontLeft+i) {
                if((tag&65535)==Rubber) {
                    for(U32 k=0;k<3;++k) {
                        auto p=local(j+k);
                        radius=std::max(radius,std::hypot(p.y,p.z));
                        bent(j+k);
                    }
                } else {
                    rim.emplace_back(local(j),local(j+1),local(j+2));
                    folded.emplace_back(bent(j),bent(j+1),bent(j+2));
                }
            }
            if((tag>>16)==HubFrontLeft+i) caliper.emplace_back(local(j),local(j+1),local(j+2));
        }
        CHECK(!rim.empty() && !caliper.empty());
        CHECK(std::abs(radius-Vehicle::radius)<.00001f);
        CHECK(depth>.015f && depth<.025f);
        // The upright shares steering and camber with the wheel. Only
        // their relative spin can bring a spoke into the brake casting.
        constexpr int samples=37;
        for(int k=0;k<samples;++k) {
            auto spin=rotation(tau*k/samples,V3{1,0,0});
            CHECK(clear(caliper,spin,rim));
            CHECK(clear(caliper,spin,folded));
        }
    }
}
void panelAttachments(const Mesh& m) {
    constexpr V4 load{1,.2f,1,.02f},flat{1,0,0,0};
    auto move=[&](const Vertex& v,V4 panels,float peak) {
        return impact::shellPoint(v.position(),v.tag&65535,V2{v.u,v.v},panels,flat,peak);
    };
    float opening=0,light=0,lift=0;
    for(auto& v:m.vertices) if((v.tag>>16)==Body) {
        auto p=v.position(),q=move(v,load,55),base=move(v,load,0);
        // Repeated recoverable hits can saturate a panel. Peak normal
        // delta V is a separate signal, independent of the impact flash.
        CHECK(simd_distance(base,move(v,load,17))==0);
        if(p.z>=0) {
            CHECK(simd_distance(p,move(v,V4{1,0,0,0},55))==0);
            CHECK(simd_distance(base,q)==0);
        }
        if((v.tag&65535)==Glass || v.u==float(SafetyCell)) CHECK(simd_distance(p,q)==0);
        float u=v.u;
        if(u==float(BumperCover)) opening=std::max(opening,base.y-q.y);
        if(u==float(LampCluster) || u==float(Projector)) light=std::max(light,q.z-base.z);
        if(u==float(Bonnet)) lift=std::max(lift,q.y-base.y);
    }
    CHECK(opening>.05f && light>.04f && lift>.06f);
    // The small tabs joining the peeling cover to its carrier span two
    // islands. Each end must meet a second surface after deformation.
    std::vector<U32> tabs;
    for(U32 j=0;j<m.cabinFirst;j+=3) {
        auto& v=m.vertices[m.indices[j]];
        if((v.tag>>16)!=Body || (v.tag&65535)!=Matte) continue;
        int onCover=0;
        for(int k=0;k<3;++k) onCover+=m.vertices[m.indices[j+k]].u==float(BumperCover);
        if(onCover>0 && onCover<3)
            for(int k=0;k<3;++k) tabs.push_back(m.indices[j+k]);
    }
    std::sort(tabs.begin(),tabs.end());
    tabs.erase(std::unique(tabs.begin(),tabs.end()),tabs.end());
    CHECK(tabs.size()>=16);
    for(auto i:tabs) {
        auto& v=m.vertices[i];
        CHECK(std::any_of(m.vertices.begin(),m.vertices.end(),[&](const Vertex& w){
            return &v!=&w && w.tag==v.tag && simd_distance(v.position(),w.position())<.00001f &&
                   simd_distance(move(v,load,55),move(w,load,55))<.00001f;
        }));
    }
}
void tyreContact(const Mesh& m) {
    unsigned lining=0;
    for(auto& v:m.vertices) if((v.tag>>16)==Body && v.u==float(WheelLiner)) {
        unsigned mat=v.tag&65535;
        CHECK(mat==Carbon || mat==Matte);
        ++lining;
    }
    CHECK(lining>500);
    unsigned bolts=0;
    for(auto& v:m.vertices) if(v.undertray()) {
        unsigned mat=v.tag&65535;
        CHECK(mat==Carbon || mat==Rim || mat==Matte || mat==Polished);
        V4 impactLoad{1,.75f,.1f,0};
        auto move=[&](V4 wheels) {
            return impact::shellPoint(v.position(),mat,V2{v.u,v.v},impactLoad,wheels,40);
        };
        CHECK(simd_distance(move(V4{}),move(V4{1,1,1,1}))<.00001f);
        if(v.z>-.9f && v.z<1.25f) CHECK(simd_distance(move(V4{}),v.position())==0);
        bolts+=mat==Polished;
    }
    CHECK(bolts>100);
    // The return moves with the wheel at the trailing lip. At that same
    // station the safety cell stays on its original mount.
    V3 lip{-.742f,.18f,-.906f};
    V4 hit{1,0,1,0},flat{1,0,0,0};
    auto move=[&](ShellIsland tag){return impact::shellPoint(lip,Matte,V2{float(tag),0},hit,flat);};
    CHECK(move(WheelLiner).z>lip.z+.085f);
    CHECK(simd_distance(move(SafetyCell),lip)==0);

    // The upper inner shoulder can reach the base of the A-pillar
    // on rebound. Keep it outside the rim and off the contact patch.
    V3 rubber{-.814f,.652f,-1.161f},cowl{-.731f,.654f,-1.047f};
    auto q=impact::pinchedShoulder(rubber,0,cowl,.377f,1.f);
    float radius=std::hypot(q.y-Vehicle::radius,q.z+Vehicle::front);
    CHECK(radius>=.268f && radius<.323f && q.x==rubber.x);
    for(V3 clearPoint:{V3{-.731f,.08f,-1.047f},V3{-.924f,.654f,-1.047f}})
        CHECK(simd_distance(impact::pinchedShoulder(rubber,0,clearPoint,.377f,1.f),rubber)==0);
    for(int i=0;i<4;++i) {
        auto axle=Vehicle::wheelOffset(i);
        V3 mark{axle.x*1.11f,.315f,-axle.y+.404f+(i<2?.086f:-.086f)};
        for(int j=0;j<4;++j) {
            V4 state{};
            state[j]=1;
            float amount=impact::tyreResidue(mark,state,.002f);
            CHECK(i==j?amount>.1f && amount<=1:amount==0);
            CHECK(impact::tyreResidue(mark,state,.04f)==0);
        }
    }
}
void trimClearance(const Mesh& m,const Faces& cabin) {
    Faces glass;
    for(unsigned i=0;i<m.glassCount;i+=3)
        glass.emplace_back(m.vertices[m.indices[i]].position(),m.vertices[m.indices[i+1]].position(),
                           m.vertices[m.indices[i+2]].position());
    CHECK(!glass.empty());
    // A pivot or visor can mask a strip while leaving all corners clear.
    // Verify the full perimeter of each display from the eye travel limits.
    V3 mirror[4]{},timer[4]{};
    auto normal=pilot::mirrorNormal(),right=unit(simd_cross(V3{0,1,0},normal));
    auto up=simd_cross(normal,right);
    std::array<std::vector<V3>,2> sideMirrors;
    unsigned lensVertices=0;
    for(auto& v:m.vertices) {
        unsigned corner=(v.u>.5f)+2*(v.v>.5f);
        if((v.tag&65535)==Mirror) {
            if(std::abs(v.x)>.7f) sideMirrors[v.x>0].push_back(v.position());
            else {
                CHECK((v.u==0 || v.u==1) && (v.v==0 || v.v==1));
                auto expected=pilot::mirror+.113f*(2*v.u-1)*right+.029f*(2*v.v-1)*up;
                CHECK(simd_distance(v.position(),expected)<.00001f);
                CHECK(simd_distance(v.normal(),normal)<.00001f);
                mirror[corner]=v.position();
                ++lensVertices;
            }
        } else if((v.tag&65535)==LapDisplay) timer[corner]=v.position();
    }
    CHECK(lensVertices==4 && !sideMirrors[0].empty() && !sideMirrors[1].empty());
    for(auto p:mirror) CHECK(p.y>1);
    for(auto p:timer) CHECK(p.y>0);
    // The two triangles share the lower-left to upper-right diagonal.
    std::array<unsigned,4> uses{};
    for(unsigned i=m.cabinFirst;i<m.indices.size();++i) {
        auto& v=m.vertices[m.indices[i]];
        if((v.tag&65535)==Mirror) ++uses[(v.u>.5f)+2*(v.v>.5f)];
    }
    CHECK((uses==std::array<unsigned,4>{2,1,1,2}));
    // Bound headTravel on the 10 mm disc at both vertical limits.
    std::vector<V3> eyes;
    for(float dy:{0.f,-.00025f}) {
        auto centre=pilot::eye+V3{0,dy,0};
        eyes.push_back(centre);
        for(int i=0;i<8;++i) {
            float a=tau*i/8;
            eyes.push_back(centre+.010f*V3{std::cos(a),0,std::sin(a)});
        }
    }
    Bounds origins;
    Faces edges;
    for(auto eye:eyes) {
        origins.add(eye);
        auto nearEdge=[&](V3 p){return p+.0005f*(eye-p);};
        for(auto face:{mirror,timer}) {
            auto span=[&](int a,int b){edges.emplace_back(eye,nearEdge(face[a]),nearEdge(face[b]));};
            span(0,1);span(1,3);span(3,2);span(2,0);
        }
    }
    // Adjacent faces share the same small patch of trim. Bound them
    // together before checking triangle pairs against every glass pane.
    for(size_t start=0;start<cabin.size();start+=32) {
        auto end=std::min(start+32,cabin.size());
        Bounds group;
        for(auto i=start;i<end;++i) {
            group.add(cabin[i].bounds.lo);
            group.add(cabin[i].bounds.hi);
        }
        auto intersects=[&](const Triangle& t) {
            if(!group.overlaps(t.bounds)) return false;
            for(auto i=start;i<end;++i) if(t.bounds.overlaps(cabin[i].bounds))
                if(t.cuts(cabin[i]) || cabin[i].cuts(t)) return true;
            return false;
        };
        for(auto& edge:edges) CHECK(!intersects(edge));
        for(auto& pane:glass) CHECK(!intersects(pane));
        for(auto& lens:sideMirrors) for(auto p:lens) {
            Bounds rays=origins;
            rays.add(p);
            if(!group.overlaps(rays)) continue;
            for(auto i=start;i<end;++i) if(cabin[i].bounds.overlaps(rays))
                for(auto eye:eyes) CHECK(!cabin[i].cuts(eye,p));
        }
    }
}
void steeringWrap(const Mesh& m) {
    // The two grips and the rim follow their own UV charts, in metres.
    // An ordinary planar projection collapsed some edges to 1% of length.
    std::array<float,3> circumference{};
    std::array<unsigned,3> triangles{};
    for(unsigned i=m.cabinFirst;i<m.indices.size();i+=3) {
        const auto& a=m.vertices[m.indices[i]];
        auto mat=a.tag&65535;
        if((a.tag>>16)!=Steering || (mat!=Suede && mat!=Nappa)) continue;
        unsigned island=mat==Suede?0u:(a.x<pilot::wheel.x?1u:2u);
        ++triangles[island];
        for(unsigned j=0;j<3;++j) {
            const auto& b=m.vertices[m.indices[i+j]];
            const auto& c=m.vertices[m.indices[i+(j+1)%3]];
            CHECK(a.tag==b.tag && b.u>=0 && b.v>=0);
            // The tangent basis uses the radial direction about the column.
            CHECK(simd_length(simd_cross(pilot::column(),b.position()-pilot::wheel))>.117f);
            float mapping=std::hypot(b.u-c.u,b.v-c.v)/simd_distance(b.position(),c.position());
            CHECK(mapping>.65f && mapping<1.5f);
            circumference[island]=std::max(circumference[island],b.v);
        }
    }
    for(unsigned i=0;i<3;++i) {
        CHECK(triangles[i]>0);
        // An odd row count offsets the staggered holes at the seam.
        float pairs=circumference[i]*float(HidePeriodsPerMeter)*.5f;
        CHECK(pairs>=10 && std::abs(pairs-std::round(pairs))<.0001f);
    }
}
void steeringLacing(const Mesh& m) {
    Faces hide;
    for(unsigned i=m.cabinFirst;i<m.indices.size();i+=3) {
        const auto& a=m.vertices[m.indices[i]];
        auto mat=a.tag&65535;
        if((a.tag>>16)==Steering && (mat==Suede || mat==Nappa))
            hide.emplace_back(a.position(),m.vertices[m.indices[i+1]].position(),
                              m.vertices[m.indices[i+2]].position());
    }
    // Each cord has five sections with a left edge, a crown and a right
    // edge. Check against the actual tessellation, including the transition
    // from suede to the perforated leather grip. The marker has its own UVs.
    unsigned cords=0;
    V3 over{};
    for(size_t i=0;i+15<=m.vertices.size();++i) {
        auto start=m.vertices.begin()+i;
        if(!std::all_of(start,start+15,[](const Vertex& v) {
            return (v.tag>>16)==Steering && (v.tag&65535)==Braid && v.u==0 && v.v==0;
        })) continue;
        for(int j:{1,4,7,10,13}) {
            auto p=start[j].position(),n=start[j].normal();
            auto hits=[&](float a,float b) {
                auto x=p+a*n,y=p+b*n;
                Bounds ray;
                ray.add(x);ray.add(y);
                return std::any_of(hide.begin(),hide.end(),[&](const Triangle& t) {
                    return ray.overlaps(t.bounds) && t.cuts(x,y);
                });
            };
            if(j==1 || j==13) CHECK(hits(0,.002f));
            else CHECK(!hits(0,.002f) && hits(-.002f,0));
            if(j==7) {
                if(cords%2==0) over=p;
                else {
                    CHECK(simd_dot(over-p,n)>.0005f);
                    CHECK(simd_distance(over,p)<.001f);
                }
            }
        }
        ++cords;
        i+=14;
    }
    CHECK(cords==236);
}
void glovePadding(const Mesh& m) {
    // Cast short rays from the middle of each chart towards the cloth.
    // Merge nearby hits so extra samples cannot hide a flattened pad.
    for(unsigned hand:{GloveLeft,GloveRight}) {
        Faces cloth;
        for(unsigned i=m.cabinFirst;i<m.indices.size();i+=3) {
            auto& a=m.vertices[m.indices[i]];
            if((a.tag>>16)!=hand || (a.tag&65535)!=Braid) continue;
            cloth.emplace_back(a.position(),m.vertices[m.indices[i+1]].position(),
                               m.vertices[m.indices[i+2]].position());
        }
        std::vector<V3> crowns;
        for(auto& v:m.vertices) {
            if((v.tag>>16)!=hand || std::abs(v.u-.5f)>.1f || std::abs(v.v-.5f)>.1f) continue;
            auto p=v.position(),n=v.normal();
            if(std::any_of(crowns.begin(),crowns.end(),[&](V3 q){return simd_distance(q,p)<.006f;})) continue;
            // Include the inner liner. A nearer layer within 2.8 mm
            // disqualifies this sample even if a deeper layer would pass.
            auto hits=[&](float start,float end) {
                return std::any_of(cloth.begin(),cloth.end(),[&](const Triangle& t) {
                    return t.cuts(p-start*n,p-end*n);
                });
            };
            if(!hits(.0001f,.0028f) && hits(.0028f,.0045f)) crowns.push_back(p);
        }
        CHECK(crowns.size()==6);
    }
}
void cockpitClearance(const Mesh& m) {
    std::array<Faces,PartCount> faces;
    for(unsigned i=m.cabinFirst;i<m.indices.size();i+=3) {
        auto& a=m.vertices[m.indices[i]];
        unsigned part=a.tag>>16;
        // The soft wrap can compress. Keep the carbon spokes, inner
        // controls and stationary cockpit (including paddles) rigid.
        if(part==Steering && (a.tag&65535)!=Carbon) {
            // The 117 mm core clears the leather even at the flat bottom.
            auto radial=simd_cross(a.position()-pilot::wheel,pilot::column());
            if(simd_length_squared(radial)>square(.117f)) continue;
        }
        if(part!=Steering && part!=Body && (part<UpperLeft || part>ThumbRight)) continue;
        faces[part].emplace_back(a.position(),m.vertices[m.indices[i+1]].position(),
                                m.vertices[m.indices[i+2]].position());
    }
    CHECK(!faces[Steering].empty() && !faces[Body].empty());
    trimClearance(m,faces[Body]);
    for(int hand=0;hand<2;++hand) {
        float side=hand?1.f:-1.f;
        // Isolate the last few millimetres of the cuff so a contact
        // further down the sleeve cannot conceal a gap at the wrist.
        Faces opening;
        for(auto& t:faces[ForeLeft+hand]) if(t.bounds.lo.z>=pilot::foreLength-.004f)
            opening.push_back(t);
        CHECK(!opening.empty());
        // Sample the closest passes at the cluster brow, both spokes
        // and the seat bolsters, with each hand leading and following.
        for(float angle:{-4.01f,-3.72f,-1.98f,-1.67f,0.f,.99f,1.045f,1.28f,1.63f,
                         2.53f,3.02f,3.32f,4.55f}) {
            float steer=angle*side;
            auto pose=pilot::solve(steer,side);
            CHECK(!clear(faces[GloveLeft+hand],simd_inverse(pose.fore)*pose.hand,opening));
            auto undo=translation(pilot::wheel)*rotation(-steer,pilot::column())*translation(-pilot::wheel);
            M4 joints[]{pose.upper,pose.fore,pose.hand,pose.digits,pose.thumb};
            for(unsigned i=0;i<std::size(joints);++i) {
                auto part=UpperLeft+2*i+hand;
                auto& limb=faces[part];
                CHECK(!limb.empty());
                bool cabin=clear(limb,joints[i],faces[Body]);
                bool wheel=clear(limb,undo*joints[i],faces[Steering]);
                if(!cabin || !wheel)
                    std::fprintf(stderr,"Driver part %u intersects %s at %.3f rad\n",
                                 part,cabin?"steering wheel":"cabin",steer);
                CHECK(cabin && wheel);
            }
        }
    }
}
}
static void wiperClearance() {
    for(auto car:cars) for(float side:{-1.f,1.f}) for(int i=0;i<=100;++i) {
        auto pose=windscreen::pose(side,car,i*.01f);
        auto fixed=windscreen::pivot(side,car);
        CHECK(simd_distance(fixed,xyz(pose*vec4(fixed,1)))<.00001f);
        CHECK(std::abs(simd_determinant(pose)-1.f)<.0001f);
        for(int j=0;j<=28;++j) {
            auto parked=windscreen::blade(side,j/28.f,car);
            auto p=xyz(pose*vec4(parked,1));
            if(i==0) CHECK(simd_distance(parked,p)<.00001f);
            // Both arms sweep inwards. Preserve clearance between tips,
            // the glazing and the A-pillar even on the taller Cala glass.
            CHECK(p.x*side>.011f && p.z> -1.09f && p.z<-.195f);
            float x=p.x/windscreen::halfWidth(p.z);
            CHECK(std::abs(x)<.919f);
            float gap=p.y-windscreen::surface(x,p.z,car).y;
            CHECK(gap>.006f && gap<.013f);
        }
    }
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    auto mesh=Mesh::load(argv[1]);
    steeringWrap(mesh);
    steeringLacing(mesh);
    glovePadding(mesh);
    cockpitClearance(mesh);
    wheelClearance(mesh);
    panelAttachments(mesh);
    tyreContact(mesh);
    wiperClearance();
    float maxTravel=0,maxTipTravel=0;
    unsigned openHands=0;
    for(int i=-4700;i<=4700;++i) {
        float steer=i*.001f;
        auto left=pilot::solve(steer,-1),right=pilot::solve(steer,1);
        CHECK(left.release*right.release<.0001f);
        CHECK(simd_distance(left.wrist,right.wrist)>.138f);
        for(float side:{-1.f,1.f}) {
            auto& pose=side<0?left:right;
            auto root=pilot::shoulder(side);
            auto wrist=xyz(pose.hand*vec4(pilot::cuff(side),1));
            CHECK(simd_distance(wrist,pose.wrist)<.00001f);
            CHECK(simd_distance(xyz(pose.fore*V4{0,0,pilot::foreLength,1}),wrist)<.0001f);
            CHECK(simd_distance(xyz(pose.upper*V4{0,0,pilot::upperLength,1}),pose.elbow)<.0001f);
            CHECK(std::abs(simd_distance(pose.elbow,wrist)-pilot::foreLength)<.002f);
            CHECK(std::abs(simd_distance(pose.elbow,root)-pilot::upperLength)<.002f);
            CHECK(pose.elbow.x>-.723f && pose.elbow.x<.03f && pose.elbow.y>.386f);
            CHECK(std::abs(simd_determinant(pose.hand)-1)<.0001f);
            CHECK(std::abs(simd_determinant(pose.fore)-1)<.01f);
            CHECK(std::abs(simd_determinant(pose.upper)-1)<.01f);
            auto next=pilot::solve(steer+.001f,side);
            maxTravel=std::max(maxTravel,simd_distance(wrist,next.wrist));
            auto point=[](M4 transform,V3 local){return xyz(transform*vec4(local,1));};
            for(bool thumb:{false,true}) {
                auto joint=thumb?pose.thumb:pose.digits;
                V3 anchor=thumb?pilot::thumbBase(side):pilot::knuckles(side);
                CHECK(std::abs(simd_determinant(joint)-1)<.0001f);
                CHECK(simd_distance(point(joint,anchor),point(pose.hand,anchor))<.00001f);
                V3 tip=thumb?V3{-.044f*side,.057f,-.007f}:V3{-.019f*side,.002f,-.0285f};
                auto here=point(joint,tip);
                float opening=simd_distance(here,point(pose.hand,tip));
                if(pose.release==0 && (!thumb || std::abs(steer)<.94f)) CHECK(opening<.00001f);
                if(pose.release>.99f) {
                    ++openHands;
                    CHECK(opening>(thumb?.021f:.052f));
                }
                auto there=point(thumb?next.thumb:next.digits,tip);
                maxTipTravel=std::max(maxTipTravel,simd_distance(here,there));
            }
        }
    }
    std::printf("Max wrist travel per mrad %.3f mm\n",1000*maxTravel);
    CHECK(maxTravel<.001f);
    std::printf("Max fingertip travel per mrad %.3f mm\n",1000*maxTipTravel);
    CHECK(openHands>0 && maxTipTravel<.002f);
}
