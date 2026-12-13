#include "Foliage.hpp"
#include "core/Math.hpp"
#include <dispatch/dispatch.h>
#include <cstdint>

namespace autodromo {
namespace {
using Pixel=simd_uchar4;
struct Tree {
    Pixel* tile;
    std::uint32_t rng;
    float noise() {
        rng^=rng<<13; rng^=rng>>17; rng^=rng<<5;
        return float(rng>>8)/16777216.f;
    }
    float jitter() {return 2*noise()-1;}
    static unsigned char unorm(float x) {return static_cast<unsigned char>(255*saturate(x));}
    void disk(V2 c,float radius,Pixel pixel) {
        c.y=507.f+(c.y-507.f)*.887f;
        int x0=std::max(3,int(c.x-radius)),x1=std::min(508,int(c.x+radius));
        int y0=std::max(3,int(c.y-radius)),y1=std::min(508,int(c.y+radius));
        for(int y=y0;y<=y1;++y) {
            float yy=square(y+.5f-c.y);
            for(int x=x0;x<=x1;++x) {
                if(square(x+.5f-c.x)+yy <= square(radius))
                    tile[y*Foliage::width+x]=pixel;
            }
        }
    }
    void stem(V2 a,V2 b,float r0,float r1) {
        int count=int(simd_distance(a,b)*1.3f)+1;
        for(int i=0;i<=count;++i) {
            float t=float(i)/count;
            disk(a+(b-a)*t,std::lerp(r0,r1,t),Pixel{89,128,245,255});
        }
    }
    void spray(V2 at,float spread,float brightness,float bias) {
        // Generate separate lobes, fine needles and gaps that survive the mip chain.
        for(int i=0;i<13;++i) {
            float a=noise()*tau;
            V2 cluster=at+V2{std::cos(a),.79f*std::sin(a)}*spread*std::sqrt(noise());
            float lobe=brightness*(.82f+.32f*noise()-.13f*std::sin(a));
            for(int j=0;j<22;++j) {
                float b=noise()*tau;
                V2 d{std::sin(b),std::cos(b)};
                V2 point=cluster+d*(spread*.54f*noise());
                float value=lobe*(.66f+.46f*noise()-.17f*d.y);
                disk(point,.67f+noise()*(1.08f+.07f*spread),
                    Pixel{unorm(value),unorm(.5f+bias*.20f+d.x*.23f),0,255});
            }
        }
    }
    void pine(int kind) {
        float base=kind==0?64.f:(kind==1?172.f:24.f);
        float width=kind==0?155.f:(kind==1?171.f:82.f);
        float bend=kind==1?jitter()*20:0;
        auto point=[&](float t){return V2{254+bend*t*t+2.f*std::sin(t*15.f),508.f-484.f*t};};
        stem(point(0),point(1),6.4f,1);
        for(int i=0;i<32;++i) {
            float t=(base+(477-base)*i/32)/484.f;
            V2 root=point(t);
            float reach=(1-.93f*t)*width*(.81f+noise()*.33f);
            if(kind==2) reach*=std::sqrt(std::max(0.f,1.f-square((t-.48f)*1.82f)))+.3f;
            for(float s:{-1.f,1.f}) {
                V2 tip=root+V2{s*reach*(.74f+.31f*noise()),reach*.17f-8+jitter()*7};
                stem(root,tip,2.2f-t,.6f);
                int groups=std::max(3,int(reach/12));
                for(int k=0;k<groups;++k) {
                    float f=(k+.5f)/groups;
                    V2 leaf=root+(tip-root)*f + V2{jitter()*4,jitter()*9};
                    spray(leaf,(14.5f-7.f*t)*(.72f+.53f*noise()),.27f+t*.29f+f*.18f,s*f);
                }
            }
            spray(root,13.f-6*t,.23f+.44f*t,jitter());
        }
    }
    void broad(int kind) {
        float slender=kind==3?.61f:(kind==5?.46f:1.f);
        float y0=kind==4?165.f:205.f;
        float half=kind==4?105.f:163.f;
        float sway=jitter()*31;
        V2 center{256+sway,y0};
        V2 root{256,508},fork{256+sway*.7f,kind==6?402.f:314.f};
        stem(root,fork,8.9f,6.f);
        for(int i=0;i<22;++i) {
            float a=tau*i/22.f;
            V2 limb=center+V2{std::sin(a)*slender*171.f,std::cos(a)*half}*(.71f+.31f*noise());
            V2 joint=fork+(limb-fork)*.57f+V2{jitter()*34,-17.f};
            stem(fork,joint,4.9f,2.3f);
            stem(joint,limb,2.3f,.79f);
            for(int k=0;k<9;++k) {
                float t=noise();
                V2 twig=limb+(joint-limb)*t+V2{jitter()*42.f*slender,-noise()*34};
                stem(joint,twig,1.27f,.57f);
                float light=.31f+.29f*(1.f-t)+noise()*.19f-.18f*std::cos(a);
                for(int j=0;j<4;++j) spray(twig+V2{jitter()*16,jitter()*14},9.f+11*noise(),light,std::sin(a));
            }
        }
    }
    void bough(int kind) {
        V2 root{256,507},fork{256+jitter()*12,415};
        stem(root,fork,5.5f,4.1f);
        for(int i=0;i<11;++i) {
            float a=(i-5)*.237f+jitter()*.1f;
            float reach=.72f+.27f*noise();
            float tall=kind<2?1.f:.76f;
            V2 tip=V2{256,326}+reach*V2{218*std::sin(a),-292*std::cos(a)*tall};
            V2 joint=fork+(tip-fork)*.51f+V2{jitter()*24,jitter()*21};
            stem(fork,joint,3.4f,1.64f);
            stem(joint,tip,1.7f,.6f);
            for(int k=0;k<12;++k) {
                float t=(k+.43f)/12.f;
                V2 leaf=joint+(tip-joint)*t+V2{jitter()*47,jitter()*31};
                stem(joint+(tip-joint)*(t*.76f),leaf,.99f,.32f);
                float factor=.27f+.42f*t+.26f*noise();
                for(int j=0;j<3;++j)
                    spray(leaf+V2{jitter()*17,jitter()*16},9.f+15*noise(),factor,std::sin(a));
            }
        }
    }
};
}
Foliage Foliage::grow() {
    Foliage forest;
    forest.cells.resize(width*height,Pixel{0,0,0,0});
    auto* ptr=forest.cells.data();
    dispatch_apply(12,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t i){
        Tree tree{ptr+i%4*tile+(i/4)*tile*width,std::uint32_t(463+317*i)};
        if(i>=8) tree.bough(int(i-8));
        else if(i<3 || i==7) tree.pine(int(i%3));
        else tree.broad(int(i));
    });
    return forest;
}
}
