#include "Foliage.hpp"
#include "core/Math.hpp"
#include <dispatch/dispatch.h>
#include <cstdint>

namespace autodromo {
namespace {
using Pixel=simd_uchar4;
constexpr int side=Foliage::tile;
V2 point(V2 a,V2 control,V2 b,float t) {
    return a*square(1-t)+control*(2*t*(1-t))+b*square(t);
}
V4 material(float light,float normal,float wood=0) {
    return 255.f*V4{saturate(light),saturate(.5f+.5f*normal),saturate(wood),1.f};
}
struct Plant {
    Pixel* pixels;
    int width;
    std::uint32_t rng;
    float noise() {
        rng^=rng<<13; rng^=rng>>17; rng^=rng<<5;
        return float(rng>>8)/16777216.f;
    }
    float jitter() {return 2*noise()-1;}

    // A tapered, round-ended stroke with a one-texel coverage transition.
    // Keep a transparent gutter on every tile, including narrow sprays.
    void stroke(V2 a,V2 b,float start,float end,V4 paint) {
        float pad=std::max(start,end)+1;
        int x0=std::max(4,int(std::min(a.x,b.x)-pad)),x1=std::min(width-5,int(std::max(a.x,b.x)+pad));
        int y0=std::max(4,int(std::min(a.y,b.y)-pad)),y1=std::min(side-5,int(std::max(a.y,b.y)+pad));
        V2 axis=b-a;
        float inv=1/std::max(.001f,simd_length_squared(axis));
        for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x) {
            auto from=V2{x+.5f,y+.5f}-a;
            float t=saturate(simd_dot(from,axis)*inv);
            float coverage=saturate(.5f+std::lerp(start,end,t)-simd_length(from-axis*t));
            if(!coverage) continue;
            auto& p=pixels[y*Foliage::width+x];
            V4 layer=__builtin_convertvector(p,V4);
            p=__builtin_convertvector(layer+(paint-layer)*coverage+.5f,Pixel);
        }
    }
    void curve(V2 a,V2 bow,V2 b,float r0,float r1,V4 color) {
        int count=2+int((simd_distance(a,bow)+simd_distance(bow,b))*.072f);
        V2 last=a;
        float radius=r0;
        for(int i=1;i<=count;++i) {
            float t=float(i)/count;
            V2 next=point(a,bow,b,t);
            float r=std::lerp(r0,r1,t);
            stroke(last,next,radius,r,color);
            last=next;
            radius=r;
        }
    }
    void limb(V2 a,V2 bow,V2 b,float r0,float r1) {
        curve(a,bow,b,r0,r1,material(.22f,.18f,.98f));
        if(r0>2.5f) {
            // Exposed bark on the lit shoulder, with an uneven cambium edge.
            V2 offset{-.44f*r0,0};
            curve(a+offset,bow+offset,b,r0*.48f,r1*.36f,material(.49f,-.58f,.82f));
        }
    }

    // Layer a small woody core, paired branchlets and tapered needle groups.
    void frond(V2 a,V2 b,float spread,float light,float tilt) {
        V2 axis=b-a;
        float len=std::max(1.f,simd_length(axis));
        auto d=axis/len;
        auto n=rightOf(d);
        stroke(a,b,1.23f,.28f,material(light*.71f,tilt,.16f));
        int count=3+int(len*.47f);
        for(int i=0;i<count;++i) {
            float t=(i+noise())/count;
            float wing=(i%2?-1:1)*spread*(.49f+.65f*noise())*(1-.63f*t);
            auto root=a+axis*t;
            auto tip=root+n*wing+d*(spread*(.25f+.72f*noise()));
            auto color=material(light*(.71f+.49f*noise()-.16f*n.y*std::copysign(1.f,wing)),
                                tilt+.37f*jitter());
            stroke(root,tip,1.02f,.14f,color);
        }
    }
    void evergreen(int kind) {
        const float lean=jitter()*23;
        const float base=kind==1?121.f:kind==7?159.f:kind==2?70.f:105.f;
        const float radius=kind==1?154.f:kind==7?176.f:kind==2?121.f:142.f;
        const float bend=jitter()*8;
        auto trunk=[&](float y) {
            float t=y/485.f;
            return V2{256+lean*t*t+bend*t*std::sin(9.f*t),508-y};
        };
        for(int k=0;k<24;++k)
            stroke(trunk(20*k),trunk(20*(k+1)),6-k*.21f,6-(k+1)*.21f,material(.31f,0,.98f));
        // Offset the whorls in height and projection. The outer twigs hang
        // below each bough while the youngest growth reaches for the sky.
        int levels=kind==7?13:kind==2?20:17;
        for(int j=0;j<levels;++j) {
            float t=(j+.39f*noise())/levels;
            float reach=(.105f+.94f*std::pow(1-t,.72f))*radius;
            if(kind==7) reach*=.73f+.33f*std::sin(t*pi);
            float h=std::lerp(base,453.f,t);
            for(int k=0;k<3;++k) {
                float sign=k==2?jitter():(k==0?-1.f:1.f);
                float length=reach*(.60f+.48f*noise());
                V2 start=trunk(h+jitter()*8);
                float droop=kind==7?-.23f:kind==2?-.061f:.14f;
                V2 end=start+V2{sign*length,(droop-.20f*t+(k==2?.19f:0))*length+jitter()*9-4};
                V2 bow=(start+end)*.5f+V2{jitter()*8,6+length*.18f};
                limb(start,bow,end,1.75f-t,.25f);
                int twigs=7+int(length*.19f);
                for(int i=0;i<twigs;++i) {
                    float f=(i+noise())/twigs;
                    V2 root=point(start,bow,end,f);
                    float size=(9+length*.097f)*(1-.22f*f);
                    float down=(i%4==0?-1.f:1.f)*(size+6*noise());
                    float light=(.24f+.35f*t+.15f*f)*(down<0?1.16f:.79f);
                    V2 tip=root+V2{sign*(5+12*noise())+jitter()*6,down-7*t};
                    frond(root,tip,size*.59f,light,sign*f*.58f);
                }
            }
        }
        frond(trunk(451),trunk(489),9,.57f,0);
    }

    void leaves(V2 center,float size,float light,float tilt,bool hanging) {
        // Light varies coherently across a cluster before the final leaf
        // variation. The larger pattern remains readable in lower mips.
        for(int k=0;k<7;++k) {
            float a=noise()*tau;
            V2 outward{std::cos(a),std::sin(a)};
            V2 lobe=center+outward*size*(.28f+.61f*noise());
            float value=light*(.86f+.22f*noise()-.27f*outward.y);
            float normal=.54f*tilt+.33f*outward.x;
            stroke(center,lobe,.86f,.28f,material(value*.48f,normal,.38f));
            for(int j=0;j<18;++j) {
                float b=noise()*tau;
                V2 radial{std::cos(b),std::sin(b)};
                V2 root=lobe+radial*(size*.50f*std::sqrt(noise()));
                V2 axis=hanging?V2{radial.x*.68f,.8f+.48f*radial.y}:radial+outward*.38f;
                auto tip=root+axis*(1.5f+.21f*size)*(hanging?1.48f:1.f);
                float fill=value*(.68f+.55f*noise()-.12f*radial.y);
                stroke(root,tip,1.1f+noise()*.83f,.26f,material(fill,normal+.37f*radial.x));
            }
        }
    }

    void broadleaf(int kind) {
        bool gum=kind==4;
        float crownWidth=kind==3?132.f:kind==5?91.f:186.f;
        float mid=kind==3?206.f:gum?157.f:kind==5?238.f:201.f;
        float height=mid-(gum?64.f:56.f);
        V2 foot{256,508},shoulder{256+jitter()*25,gum?315.f:369.f};
        V2 top{256+jitter()*13,mid-66};
        V2 elbow=shoulder+V2{jitter()*51,-85};
        limb(foot,(foot+shoulder)*.5f+V2{jitter()*15,0},shoulder,8.7f,5.4f);
        limb(shoulder,elbow,top,5.9f,1.6f);
        // Primary limbs leave the trunk at different levels. Forks carry
        // secondary sprays, leaving sky visible through the crown.
        int branches=gum?14:18;
        for(int i=0;i<branches;++i) {
            float a=i*2.399963f+jitter()*.18f;
            V2 edge{std::cos(a),std::sin(a)};
            float spread=1-.32f*noise();
            V2 tip=V2{256,mid}+V2{crownWidth,height}*edge*spread;
            V2 start=point(shoulder,elbow,top,saturate(.36f-.42f*edge.y+.12f*jitter()));
            V2 bow=(start+tip)*.5f+V2{jitter()*34,20+jitter()*30};
            limb(start,bow,tip,3.1f,.55f);
            int count=gum?10:13;
            for(int j=0;j<count;++j) {
                float t=.29f+.71f*noise();
                V2 base=point(start,bow,tip,t*.73f);
                V2 end=point(start,bow,tip,t)+V2{jitter()*31,jitter()*26-15};
                limb(base,(base+end)*.5f+V2{jitter()*8,9},end,1.1f,.24f);
                float light=.29f+.27f*t-.18f*edge.y+.1f*jitter();
                leaves(end,13+13*noise(),light,edge.x,gum);
            }
        }
    }

    void coniferSpray(bool compact) {
        // Growing out from a trunk, the bough bows under its weight before
        // turning up at the tip. Positive atlas X points down in the world.
        V2 base{128,508},bow{compact?138.f:199.f,247},tip{compact?87.f:82.f,36};
        limb(base,bow,tip,4.2f,.73f);
        for(int j=0;j<34;++j) {
            float sign=j%3?1:-1;
            float t=.093f+.83f*(j+noise())/34;
            float span=(compact?77.f:99.f)*(1-.48f*t)*(.64f+.47f*noise());
            V2 start=point(base,bow,tip,t);
            auto end=start+V2{sign*span,-span*(.26f+.56f*noise())};
            end.x=std::clamp(end.x,41.f,211.f);
            end.y=std::max(64.f+9*jitter(),end.y);
            V2 mid=(start+end)*.5f+V2{jitter()*11,-11};
            limb(start,mid,end,1.72f,.45f);
            for(int i=0;i<17;++i) {
                float f=(i+noise())/17;
                V2 root=point(start,mid,end,f);
                V2 out=root+V2{sign*(7+23*noise()),-7+31*jitter()};
                float light=.24f+.28f*t+.20f*f-.085f*sign;
                frond(root,out,7+7*noise(),light,sign*f*.79f);
            }
        }
        frond(point(base,bow,tip,.89f),tip,14,.68f,0);
    }

    void hardwoodSpray(Spray type) {
        bool gum=type==Spray::gum || type==Spray::willow;
        bool dense=type==Spray::oak || type==Spray::scrub;
        bool shrub=type==Spray::scrub;
        V2 root{128,508},bend{128+jitter()*46,284},tip{128+jitter()*24,71};
        limb(root,bend,tip,4.8f,1.17f);
        int branches=dense?18:14;
        for(int j=0;j<branches;++j) {
            float sign=j%2?1:-1;
            float t=.08f+.84f*(j+noise())/branches;
            V2 fork=point(root,bend,tip,t);
            float fan=std::sqrt(1-t*t);
            V2 end{128+sign*fan*(59+noise()*36),fork.y-(49+113*noise())*fan};
            if(shrub && j<5) end.y+=81;
            V2 bow=(fork+end)*.5f+V2{jitter()*24,18.f};
            limb(fork,bow,end,2.1f,.4f);
            for(int i=0;i<7;++i) {
                float f=.32f+.68f*noise();
                V2 start=point(fork,bow,end,f*.70f);
                V2 at=point(fork,bow,end,f)+V2{jitter()*16,jitter()*32};
                at.x=std::clamp(at.x,31.f,225.f);
                limb(start,(start+at)*.5f+V2{jitter()*12,6},at,1.34f,.25f);
                float light=.18f+.36f*t+.18f*f+jitter()*.13f;
                leaves(at,12+noise()*11,light,sign*f,gum);
            }
        }
    }

    void tussock() {
        // Separate seed stalks and arching blades emerge from darker roots.
        for(int group=0;group<8;++group) {
            float origin=41.f+group*24.f+jitter()*9;
            float height=210+noise()*218;
            for(int j=0;j<49;++j) {
                float lean=jitter();
                float len=height*(.36f+.61f*noise())*(1-.28f*std::abs(lean));
                V2 root{origin+jitter()*11,506};
                V2 top{std::clamp(origin+lean*61.f,8.f,248.f),508-len};
                V2 bow{std::lerp(root.x,top.x,.29f),top.y-22*noise()};
                float light=.22f+len*.00080f+jitter()*.14f;
                V2 mid=point(root,bow,top,.45f);
                curve(root,root+(bow-root)*.45f,mid,1.36f,.78f,material(light*.70f,lean*.74f));
                curve(mid,bow+(top-bow)*.45f,top,.78f,.08f,material(light*1.14f,lean*.74f));
                if(j%17==0) {
                    V2 seed=top+V2{lean*6,-54};
                    curve(root,bow,seed,.75f,.39f,material(.73f,lean,.10f));
                    for(int i=0;i<10;++i) {
                        V2 at=seed+V2{0,2.6f*i};
                        stroke(at,at+V2{jitter()*4,-8},.87f,.14f,material(.82f,lean,.16f));
                    }
                }
            }
        }
    }
};
}
Foliage Foliage::grow() {
    Foliage forest;
    forest.cells.resize(width*height,Pixel{0,0,0,0});
    auto* ptr=forest.cells.data();
    // Every job writes a disjoint rectangle with a fixed local seed.
    dispatch_apply(crownCount+sprayCount,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t i) {
        bool crown=i<crownCount;
        int cell=crown?int(i):int(i)-crownCount;
        int stride=crown?tile:sprayWidth;
        int x=crown?cell%4*tile:cell*stride;
        int y=crown?cell/4*tile:2*tile;
        Plant tree{ptr+y*width+x,stride,std::uint32_t(463+317*i)};
        if(crown) {
            if(cell<3 || cell==7) tree.evergreen(cell);
            else tree.broadleaf(cell);
        } else if(cell<2) tree.coniferSpray(cell==1);
        else if(Spray(cell)==Spray::grass) tree.tussock();
        else tree.hardwoodSpray(Spray(cell));
    });
    return forest;
}
}
