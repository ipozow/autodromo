#pragma once
#include "Textures.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace autodromo {
// The RGB assets supply mineral colour. Bake small-scale coverage into
// spare channels before generating mips. Extra geometry for individual
// rubber pellets would shimmer in a moving car and fill the depth pass.
namespace pavement {
class Mask {
    static constexpr int side=RoadTextures::side;
    static_assert((side&(side-1))==0);
    std::vector<simd_uchar4>& pixels;
    int channel;
    std::uint32_t bits;
    void blend(int x,int y,float value) {
        auto& pixel=pixels[(y&(side-1))*side+(x&(side-1))];
        pixel[channel]=std::max<unsigned char>(pixel[channel],static_cast<unsigned char>(saturate(value)*255+.5f));
    }
public:
    Mask(std::vector<simd_uchar4>& image,int component,std::uint32_t seed)
        :pixels(image),channel(component),bits(seed) {
        for(auto& pixel:pixels) pixel[channel]=0;
    }
    float random() {
        bits^=bits<<13;bits^=bits>>17;bits^=bits<<5;
        return float(bits>>8)*(1.f/16777216);
    }
    V2 point() {return {side*random(),side*random()};}
    // Filtered segments can cross a texture seam. Leave both endpoints
    // unwrapped until the pixel update, including on the last row.
    void stroke(V2 a,V2 b,float radius,float intensity) {
        auto lo=simd_min(a,b)-radius-1,hi=simd_max(a,b)+radius+1;
        V2 axis=b-a;
        float inv=1.f/std::max(.00001f,simd_length_squared(axis));
        for(int y=int(std::floor(lo.y));y<hi.y;++y) {
            for(int x=int(std::floor(lo.x));x<hi.x;++x) {
                V2 v=V2{float(x)+.5f,float(y)+.5f}-a;
                float t=saturate(simd_dot(v,axis)*inv);
                float distance=simd_length(v-axis*t);
                if(distance<radius+.56f) blend(x,y,intensity*saturate(radius+.56f-distance));
            }
        }
    }
    void fracture(V2 p,float angle,int count,float size) {
        float pull=angle;
        for(int i=0;i<count;++i) {
            auto q=p+direction(angle)*(1.78f+random()*4.6f);
            float width=size*(.35f+random()*.41f+.26f*float(count-i)/count);
            stroke(p,q,width,.66f+.32f*random());
            angle=std::lerp(pull,angle+.91f*(random()-.5f),.68f);
            if(size>.71f && random()<.083f) {
                float child=angle+(random()>.5f?1.f:-1.f)*(.8f+.57f*random());
                int length=2+int(random()*11);
                fracture(q,child,length,size*.43f);
            }
            p=q;
        }
    }
    void repairs() {
        // 30 m tile. Ragged transverse heat cracks and longitudinal
        // repairs with tar along the edges of the saw cut.
        for(int i=0;i<34;++i) {
            auto a=point();
            float angle=tau*random();
            int count=6+int(random()*44);
            fracture(a,angle,count,.38f+.81f*random());
        }
        for(int i=0;i<7;++i) {
            auto p=point();
            V2 size{12+random()*73,25+random()*126};
            float patch=.1f+.22f*random();
            for(int y=0;y<int(size.y);++y) {
                float edge=std::min(float(y),size.y-1-y);
                int begin=int(p.x+.74f*random()),end=int(p.x+size.x+1.14f*random());
                int row=int(p.y)+y;
                for(int x=begin;x<=end;++x) {
                    float boundary=std::min({edge,float(x-begin),float(end-x)});
                    blend(x,row,boundary<1?.52f+.42f*random():patch+.115f*random());
                }
            }
        }
    }
    void rubber() {
        // Local clusters of rubber shed at the outside of the swept line.
        // Each texel covers just under 2 mm in the camera's main view.
        for(int i=0;i<420;++i) {
            V2 center=point();
            int count=2+int(18*random());
            for(int j=0;j<count;++j) {
                V2 p=center+V2{32*(random()-.5f),68*(random()-.5f)};
                float angle=tau*random();
                V2 q=p+direction(angle)*(.5f+7.8f*random());
                float width=.39f+1.92f*random();
                stroke(p,q,width,.44f+.56f*random());
            }
        }
    }
    void scuff() {
        // Chips, pitting and short arcs of scrubbed paint in a 2 m tile.
        for(int i=0;i<210;++i) {
            V2 p=point();
            float angle=.26f*(random()-.5f);
            int count=6+int(49*random());
            for(int j=0;j<count;++j) {
                auto a=p+V2{34*(random()-.5f),112*(random()-.5f)};
                auto b=a+direction(angle)*(.74f+24.f*random()*random());
                float radius=.45f+1.58f*random();
                stroke(a,b,radius,.32f+.68f*random());
            }
        }
        for(int i=0;i<75;++i) {
            auto p=point();
            float angle=tau*random();
            fracture(p,angle,11+int(48*random()),1.1f);
        }
    }
};
inline void prepare(RoadTextures& road) {
    Mask(road.channels[0],3,0x340f13ab).scuff();
    Mask(road.channels[1],2,0x9e8341eb).rubber();
    Mask(road.channels[2],3,0x17abd42e).repairs();
}
}
}
