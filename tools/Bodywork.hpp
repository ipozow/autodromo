#pragma once
#include "world/Mesh.hpp"
#include "sim/Cars.hpp"
#include <span>
#include <utility>

namespace autodromo {
constexpr U32 paintColor(Car car) {
    return car==Car::cala?0x1889DFu:car==Car::filo?0xFFCA15u:car==Car::arco?0x48DBC8u:0xFC3D15u;
}
// Sample curves in the offline builder. Each pair of adjacent lengths
// shares one station, avoiding joints in the middle of a highlight.
inline std::vector<V3> tracePoints(auto path,int count) {
    std::vector<V3> p;
    p.reserve(count+1);
    for(int i=0;i<=count;++i) p.push_back(path(float(i)/count));
    return p;
}
void moulding(Builder& m,std::span<const V3> samples,float radius,SurfaceStyle style,int sides);
void lensSection(Builder& m,std::span<const V3> samples,float radius,SurfaceStyle source,V3 normal);
void coachEdge(Builder& m,auto path,int count,float radius,SurfaceStyle style,int sides=6) {
    moulding(m,tracePoints(path,count),radius,style,sides);
}
void lightGuide(Builder& m,auto path,int steps,float radius,SurfaceStyle source,V3 normal) {
    lensSection(m,tracePoints(path,steps),radius,source,normal);
}
// A rounded splitter in one piece. Place more stations on the outer
// bend and carry the leading edge trim back along both sides.
void frontLip(Builder& m,auto plate,float depth,SurfaceStyle base,SurfaceStyle accent,float bead) {
    constexpr V3 up{0,1,0},aft{0,0,1},across{1,0,0};
    auto top=[&](float u,float v) {
        float x=2*u-1;
        float bend=std::max(0.f,std::abs(x)-.83333333f)*3*pi;
        if(bend>0) {
            x=std::copysign((5+std::sin(bend))/6,x);
            v+=.281f*(1-std::cos(bend))*(1-v);
        }
        return plate((x+1)*.5f,v);
    };
    m.patch(48,3,top,up,base);
    m.patch(48,1,[&](float u,float v){return top(u,v)-up*depth;},-up,base);
    for(float edge:{0.f,1.f}) {
        float sign=2*edge-1;
        m.patch(48,1,[&](float u,float v){return top(u,edge)-up*depth*v;},sign*aft,base);
        m.patch(1,3,[&](float u,float v){return top(edge,v)-up*depth*u;},sign*across,base);
    }
    if(bead>0) {
        auto rim=[&](float u) {
            float i=56*u-4;
            float v=saturate(std::max(-i,i-48)*.25f);
            return top(saturate(i/48),v)-up*(.001f+v*v*depth*.75f);
        };
        coachEdge(m,rim,56,bead,accent);
    }
}
// A closed return under the bumper, with a distinct section for each
// car. Keep the fences attached to the ramp as the rear panel buckles.
void rearApron(Builder& m,Car model,auto bumper) {
    constexpr V3 up{0,1,0},aft{0,0,1},across{1,0,0};
    constexpr SurfaceStyle weave{Carbon,0x20252B,Body},band{Anodized,0x494F57,Body};
    bool electric=model==Car::arco,gt=model==Car::filo,tourer=model==Car::cala;
    float reach=gt?.101f:electric?.079f:.055f;
    float first=gt?.394f:electric?.29f:.088f,spacing=gt?.219f:electric?.236f:.163f;
    float span=tourer?.47f:first+2*spacing;
    auto profile=[&](float x,float v) {
        float top=gt?.213f+.106f*x*x:electric?.212f+.219f*x*x:
              tourer?.072f+.205f*std::exp(-square((std::abs(x)-.725f)*4.f)):
                     .243f+.087f*std::exp(-square((std::abs(x)-.76f)*4.8f));
        float r=1-v;
        float open=saturate((span+.012f-std::abs(x))/.135f);
        float tray=gt?.336f:electric?.286f:tourer?.447f:.44f;
        float centre=saturate((tray-std::abs(x))/.132f);
        centre=centre*centre*(3-2*centre);
        float rise=tourer?.009f:gt?.033f:electric?.028f:.008f;
        // A low return, the recessed mouth and the beam across its top.
        constexpr float depth[]={1,.992f,.41f,.117f,.082f,.081f,.36f,.258f,0};
        int i=std::min(int(8*v),7);
        float layer=std::lerp(depth[i],depth[i+1],8*v-i);
        float lip=std::lerp(r*r,layer,open);
        // Set the return almost horizontal under the top edge.
        float height=v+.112f*open*saturate(1-std::abs(8*v-5));
        V3 p=bumper(.962f*x,height*top,.019f+(1-.45f*x*x)*reach*lip);
        p.y-=(1-height)*(tourer?.027f:gt?.018f:.031f);
        p.y+=(1-height)*rise*open*(.22f+.78f*centre);
        return p;
    };
    auto panel=[&](float u,float v){return profile(2*u-1,v);};
    m.patch(48,2,[&](float u,float v){return panel(u,.75f+.25f*v);},aft,weave);
    // The corners retain their exposed carbon, while the recessed ramp
    // receives a low-gloss finish between the two outer fences.
    int width=int(std::round(span*24));
    auto reveal=[&](int begin,int end,SurfaceStyle style) {
        auto section=[&](float u,float v) {
            return panel(std::lerp(float(begin),float(end),u)/48,v);
        };
        m.patch(end-begin,1,[&](float u,float v){return section(u,.125f*v);},aft,style);
        m.patch(end-begin,5,[&](float u,float v){return section(u,.125f+.625f*v);},aft,style);
    };
    reveal(0,24-width,weave);
    reveal(24-width,24+width,{Matte,0x171B1E,Body});
    reveal(24+width,48,weave);
    auto returnEdge=[&](float x,float u) {
        return profile(x,0)-aft*(.267f*u)-across*(.036f*x*u)+up*(.054f*u*u);
    };
    m.patch(48,3,[&](float u,float v){return returnEdge(2*u-1,v);},-up,{Matte,0x101113,Body});
    m.patch(48,1,[&](float u,float v){return panel(u,1)-aft*(v*.037f);},up,weave);
    coachEdge(m,[&](float u){return panel(u,1);},40,tourer?.005f:.0075f,
              tourer?SurfaceStyle{Polished,0xB7BCC0,Body}:band);
    for(float sign:{-1.f,1.f}) {
        m.patch(3,8,[&](float u,float v){
            V3 sweep=returnEdge(sign,u)-profile(sign,0);
            return profile(sign,v)+sweep*(1-v)-aft*(v*u*.037f);
        },sign*across,weave);
        if(electric) {
            // Two passive red reflectors on the outer returns. The lens
            // rolls into its dark gasket, which seats inside the panel.
            auto lens=[&](float a,float b,float w,float h,float lift) {
                float u=(2*a-1)*w,v=(2*b-1)*h;
                float x=.889f+.079f*u*(1-.055f*v*v)+.009f*v;
                float y=.751f+.043f*u+(.064f-.012f*u)*v*(1-.168f*u*u);
                float edge=square(square(std::max(std::abs(2*a-1),std::abs(2*b-1))));
                return profile(sign*x,y)+aft*(lift-.009f*edge);
            };
            m.patch(10,4,[&](float u,float v){return lens(u,v,1,1,.0055f);},aft,{Matte,0x101215,Body});
            m.patch(8,4,[&](float u,float v){return lens(u,v,.93f,.813f,.0082f);},aft,{Rim,0x9A1912,Body});
        }
        if(tourer) continue;
        for(int i=0;i<3;++i) {
            float x=sign*(first+spacing*i);
            V3 foot=profile(x,0),root=profile(x,.715f);
            float height=gt?.036f:.025f;
            V3 edge[]={foot-aft*.228f-up*.009f,foot-aft*.031f-up*height,
                foot+aft*.017f-up*height,foot+aft*.032f,root+aft*.012f,root-aft*.029f};
            V3 half=across*(gt?.007f:.005f);
            constexpr int count=std::size(edge);
            for(int j=0;j<count;++j) {
                auto a=edge[j],b=edge[(j+1)%count];
                m.quad(a-half,b-half,b+half,a+half,j==3?band:weave);
            }
            for(float s:{-1.f,1.f}) {
                auto c=m.vertex(foot+s*half,s*across,weave);
                for(auto p:edge) m.vertex(p+s*half,s*across,weave);
                for(int j=0;j<count;++j) m.tri(c,c+1+j,c+1+(j+1)%count);
            }
        }
    }
}
// The EV has a narrow flush release. The combustion cars use a
// recessed pocket and an arched pull, polished only on the Cala.
void doorTrim(Builder& m,Car model,float side,auto flank) {
    constexpr SurfaceStyle gasket{Matte,0x0A0E13,Body},satin{Anodized,0x444B51,Body};
    constexpr SurfaceStyle bright{Polished,0xC0C2C8,Body};
    V3 out{side,0,0};
    bool ev=model==Car::arco,race=model==Car::filo;
    float centre=ev?.347f:.302f;
    auto pocket=[&](float u,float v) {
        float a=tau*u;
        return flank(centre+.098f*std::cos(a)*v,.157f+(ev?.026f:.044f)*std::sin(a)*v)+out*.003f;
    };
    m.patch(20,2,pocket,out,gasket);
    auto pull=[&](float u) {
        float lift=std::sin(u*pi)*(ev?.004f:race?.013f:.022f);
        return flank(centre+(2*u-1)*(ev?.072f:.096f),.151f+.004f*u)+out*(.006f+lift);
    };
    auto metal=model==Car::cala?bright:satin;
    coachEdge(m,pull,12,ev?.0058f:.0094f,metal,8);
    if(side>0) return;
    // A service flap on the left rear haunch, clear of the intake.
    auto port=[&](float u,float r) {
        float x=std::cos(tau*u)*r,y=std::sin(tau*u)*r;
        return flank(.736f+(ev?.091f:.066f)*x,(race?.121f:.202f)+(ev?.116f:race?.084f:.104f)*y);
    };
    m.patch(36,1,[&](float u,float v){return port(u,.972f+.058f*v)+out*.0022f;},out,gasket);
    if(ev) coachEdge(m,[&](float u){return port(0,.409f*u-.205f)+out*.003f;},4,.004f,bright);
    if(race) {
        m.patch(28,3,[&](float u,float v){return port(u,.934f*v)+out*.004f;},out,satin);
        coachEdge(m,[&](float u){return port(u,.66f)+out*.005f;},20,.004f,gasket);
        coachEdge(m,[&](float u){return port(0,.682f*u-.341f)+out*.008f;},4,.006f,bright);
    }
}
void coachBadge(Builder& m,V3 p,V3 normal,float size);
void tailpipe(Builder& m,Car model,V3 tip,float radius,float projection);
void coachPin(Builder& m,V3 p,V3 normal,float radius);
void wingFence(Builder& m,float side,bool high,SurfaceStyle accent);
inline void markIsland(Builder& m,std::size_t first,ShellIsland id) {
    for(auto i=first;i<m.mesh.vertices.size();++i) {
        auto& v=m.mesh.vertices[i];
        // A mirror lens has polar UVs and follows its pod by material.
        if((v.tag&65535)!=Mirror && v.u>=0 && v.u<=1) v.u=float(id);
    }
}
// The corner of the front cover can open away from the fender. Close
// the inner wheel housing and carry the reinforcement and its upper
// brackets on the frame, with a narrow return on the moving plastic.
void noseCarrier(Builder& m,auto face) {
    constexpr V3 up{0,1,0},aft{0,0,1},across{1,0,0};
    constexpr SurfaceStyle liner{Matte,0x0B0F13,Body},steel{Rim,0x747D88,Body},
        bolt{Polished,0xB8BBC3,Body},hem{Matte,0x181B20,Body};
    for(float side:{-1.f,1.f}) {
        auto frame=[&](float u,float v) {
            return face(side*(.248f+.699f*u),.103f+.799f*v)+aft*.068f;
        };
        m.patch(12,4,frame,-aft,{Grille,0x394048,Body});
        m.patch(12,1,[&](float u,float v){
            auto p=frame(u,1);
            return p+v*(face(side*(.248f+.699f*u),.986f)+aft*.018f-p);
        },-aft,liner);
        m.patch(1,10,[&](float u,float v) {
            auto p=frame(1,v);
            return p+u*(face(side*.989f,.103f+.856f*v)+aft*.018f-p);
        },across*side,liner);
        auto rail=[&](float u,float v) {
            return frame(.08f+.916f*u,.606f+.139f*v)-aft*.029f;
        };
        m.patch(12,1,rail,-aft,steel);
        for(float t:{0.f,1.f}) m.patch(12,1,[&](float u,float v){
            return rail(u,t)+aft*.03f*v;
        },up*(2*t-1),liner);
        for(float t:{.479f,.862f}) {
            auto a=rail(t,0),b=frame(.08f+.916f*t,.96f)-aft*.016f;
            m.beam(a,b,.018f,.036f,steel,across);
            auto seat=a+up*.021f;
            m.tube(seat,seat-aft*.019f,.009f,bolt,6);
        }
        auto first=m.mesh.vertices.size();
        m.patch(22,1,[&](float u,float v){
            return face(side*(.25f+.75f*u),1)+aft*.001f-up*.002f+v*(aft*.015f-up*.004f);
        },up,hem);
        m.patch(1,14,[&](float u,float v){
            return face(side,v)+u*(aft*.021f-across*side*.006f);
        },across*side,hem);
        m.patch(11,6,[&](float u,float v){
            return face(side*(.487f+.507f*u),.031f+.954f*v)+aft*.014f;
        },aft,hem);
        markIsland(m,first,BumperCover);
        // The lower liner stays connected to the fender even when the
        // top clips pull free. Its leading row rides with the torn edge.
        first=m.mesh.vertices.size();
        m.patch(1,8,[&](float u,float v) {
            auto p=face(side,v*(8.f/14.f));
            auto a=p+aft*.021f-across*side*.006f;
            auto b=frame(1,.8f*v);
            return a+u*(b-a);
        },across*side,liner);
        for(auto i=first;i<m.mesh.vertices.size();++i)
            if(m.mesh.vertices[i].u==0.f) m.mesh.vertices[i].u=float(BumperCover);
    }
}
void buildSkin(Builder& m,Car model);
float waistHeight(Car model,float x,float z);
int separateBonnet(Builder& m,int cols,int rows,int inset,SurfaceStyle paint);
struct SkinEdges {
    static constexpr float depth=.056f;
    int columns,rows,steps;
    std::size_t deck{},nose{},tail{},left{},right{};
    void fair(Builder& m) const;
};
// The bonnet, fender and bumper remain separate parts. Ease each
// pair of adjoining skin patches around the same quadratic corner.
// At the shared edge the Bezier midpoint is (A + 2B + C) / 4,
// where B is the original sharp corner and A,C sample the adjacent panels.
template<class Roof,class Side,class Face>
struct PanelCorners {
    float nose,tail,sill;
    Roof upper;
    Side flank;
    Face face;
    V3 round(V3 p,float x,float t,float z) const {
        bool rear=z>0;
        float end=rear?tail:nose;
        float side=x<0?-1.f:1.f;
        float d=std::abs(z-end);
        // Tuck the underside of the quarter into the rear apron.
        if(rear && t>.605f && d<.298f && std::abs(x)>.653f) {
            float q=saturate((std::abs(x)-.653f)/.347f);
            float drop=square((t-.605f)/.395f)*square(1-d/.298f)*q*q*(3-2*q);
            p+=V3{-.027f*side,.056f,-.021f}*drop;
        }
        constexpr float depth=SkinEdges::depth;
        if(d>=depth) return p;
        float ahead=rear?-depth:depth;
        auto top=upper(x,end);
        float h=top.y-sill;
        constexpr float down=.039f,inset=.061f;
        float under=square(saturate(1-h*t/down));
        float across=upper(1,end).x;
        float outer=square(saturate(1-(1-std::abs(x))*across/inset));
        V3 roll{};
        if(under>0) {
            auto a=upper(x,end+ahead);
            auto b=face(x,1-down/h,rear);
            roll+=(a+b-2*top)*under;
        }
        if(outer>0) {
            auto a=flank(side,end+ahead,t);
            auto edge=flank(side,end,t);
            float step=side*(1-inset/across);
            auto b=face(step,saturate((edge.y-sill)/(upper(step,end).y-sill)),rear);
            roll+=(a+b-2*edge)*outer;
        }
        float weight=square(1-d/depth)*(.25f/(1+under*outer));
        return p+weight*roll;
    }
    // Concentrate samples at the shallow upper return. Relax this
    // spacing along the side before reaching the first wheel arch.
    static float station(float t) {return t*(1-.6f*square(1-t));}
    float sideStation(float z,float v,float t) const {
        float d=std::min(z-nose,tail-z);
        return std::lerp(station(v),t,saturate((d-SkinEdges::depth)/.122f));
    }
    V3 cap(float x,float v,bool rear=false) const {return cover(x,1-station(1-v),rear);}
    V3 deck(float x,float z) const {return round(upper(x,z),x,0,z);}
    V3 wall(float side,float z,float t) const {return round(flank(side,z,t),side,t,z);}
    V3 cover(float x,float v,bool rear=false) const {
        return round(face(x,v,rear),x,1-v,rear?tail:nose);
    }
};
// Shared stations pin the lower side panels to the wheel housings.
// The sill starts and ends on the same samples on both sides of an arch.
struct WheelPanels {
    float nose,tail;
    int rows;
    static constexpr int arc=40, opening=arc+4;
    static constexpr float end=.399f,radius=.38f;
    // Differentiate the original surface at constant height. Evaluating
    // it along the cutout would skew the normal at the ends of the arch.
    void normals(Builder& m,U32 first,float sign,auto width) const {
        constexpr float d=.001f;
        for(auto i=first;i<m.mesh.vertices.size();++i) {
            auto& p=m.mesh.vertices[i];
            // Keep the finite differences from the curved end panels.
            if(std::min(p.z-nose,tail-p.z)<SkinEdges::depth+.01f) continue;
            float dy=width(p.z,p.y-d)-width(p.z,p.y+d);
            float dz=width(p.z-d,p.y)-width(p.z+d,p.y);
            V3 n=unit(V3{sign*2*d,dy,dz});
            p.nx=n.x;p.ny=n.y;p.nz=n.z;
        }
    }
    int start(float axle) const;
    float z(float u) const;
    static float skirt(float z,float sill);
    static float sample(float z,float v,float top,float sill);
    static float roll(float z,float t,float height);
    static float shoulder(float lateral,float z);
    void side(Builder& m,float sign,U32 deck,int columns,U32 panel,SurfaceStyle paint,
              SurfaceStyle lip) const;
    void floor(Builder& m,float height) const;
    void doorLine(Builder& m,float sign,U32 deck,int columns,U32 panel,int steps) const;
};
void rockerRail(Builder& m,V3 a,V3 b,float width,float depth,SurfaceStyle style);
void plate(Builder& m,V3 p,bool narrow=false);
}
