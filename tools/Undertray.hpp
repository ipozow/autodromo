#pragma once
#include "Bodywork.hpp"
#include "sim/Vehicle.hpp"

namespace autodromo {
// Items below the existing structural floor. Leave the swept front and rear
// tyre volumes open, including at full lock. The nose and tail compress
// with the chassis rails, independently of the folding wheel liners.
// Low-detail cars keep the closed structural floor.
inline void addUndertray(Builder& m,Car car) {
    constexpr SurfaceStyle pan{Matte,0x414953,Body},seam{Matte,0x10141B,Body},
        steel{Rim,0x89959D,Body},zinc{Rim,0xB4B1A9,Body},fastener{Polished,0xBBC1C4,Body},
        carbon{Carbon,0x252B32,Body},alloy{Rim,0x68717B,Body},
        heat{Rim,0x9C7E62,Body},bus{Matte,0xE25C13,Body};
    constexpr V3 up{0,1,0};
    float h=car==Car::cala?.150f:car==Car::bruma?.111f:car==Car::filo?.101f:.122f;
    bool ev=car==Car::arco;
    auto start=m.mesh.vertices.size();
    auto p=[&](float x,float depth,float z){return V3{x,h-depth,z};};
    auto rib=[&](float x,float z,float width,float length,float depth,SurfaceStyle finish) {
        m.box(p(x,depth*.5f-.001f,z),V3{width,depth+.002f,length},finish);
    };
    auto stud=[&](float x,float z,float depth) {
        m.tube(p(x,depth-.002f,z),p(x,depth+.006f,z),.012f,fastener,6);
    };
    // Chamfered plates with a folded lip. The upper surface is embedded.
    auto plate=[&](float x,float z,float width,float length,float depth,SurfaceStyle finish) {
        float r=.18f*std::min(width,length);
        float w=width*.5f,l=length*.5f;
        V2 edge[]={{w-r,l},{w,l-r},{w,-l+r},{w-r,-l},{-w+r,-l},{-w,-l+r},{-w,l-r},{-w+r,l}};
        auto center=p(x,depth,z);
        for(int i=0;i<8;++i) {
            auto a=xz(edge[i]),b=xz(edge[(i+1)%8]);
            auto A=center+a,B=center+b;
            m.tri(m.vertex(A,-up,finish),m.vertex(center,-up,finish),m.vertex(B,-up,finish));
            m.quad(A,B,center+1.043f*b+up*(depth+.002f),center+1.043f*a+up*(depth+.002f),finish,unit(a+b));
        }
    };
    // Pressed side members, jacking pads and front/rear box sections.
    for(float s:{-1.f,1.f}) {
        rib(.677f*s,.04f,.076f,1.756f,.019f,pan);
        rib(.687f*s,.04f,.021f,1.62f,.022f,alloy);
        for(float z:{-.71f,.79f}) {
            rib(.668f*s,z,.096f,.127f,.025f,seam);
            stud(.668f*s,z,.025f);
        }
        for(float z:{-Vehicle::front,Vehicle::rear}) {
            float end=z<0?.447f:.584f;
            V3 mount=p(end*s,.013f,z);
            for(float t:{-1.f,1.f}) {
                V3 pin=p(.258f*s,.017f,z+.233f*t);
                m.beam(pin,mount,.047f,.027f,alloy);
                stud(pin.x,pin.z,.027f);
            }
            m.tube(mount,p(s*(end+.021f),-.025f,z),.032f,seam,9);
        }
        m.beam(p(.622f*s,.018f,-.729f),p(.196f*s,.018f,-.358f),.044f,.015f,steel);
        m.beam(p(.62f*s,.018f,.735f),p(.196f*s,.018f,.399f),.044f,.015f,steel);
        for(float z:{-1.904f,1.92f}) {
            if(z<0 && car==Car::cala) z+=.036f;
            rib(.558f*s,z,.259f,.145f,.011f,carbon);
            for(int i=-1;i<=1;++i) rib(.558f*s+i*.071f,z,.012f,.124f,.021f,alloy);
        }
        for(float z:{-.478f,-.242f,.002f,.247f,.49f}) {
            rib(.433f*s,z,.345f,.018f,.014f,ev?alloy:pan);
        }
    }
    plate(0,-1.289f,.581f,.653f,.022f,ev?pan:alloy);
    plate(0,1.322f,.509f,.519f,.028f,alloy);
    for(int i=-3;i<=3;++i) {
        rib(.051f*i,-1.295f,.014f,.409f,.027f,steel);
        rib(.046f*i,1.324f,.013f,.317f,.033f,zinc);
    }
    for(float s:{-1.f,1.f}) {
        stud(.223f*s,-1.49f,.022f);
        stud(.189f*s,1.44f,.028f);
        // The rear diffuser tapers up into the valance beyond the axle.
        for(float x:{.222f,.482f}) {
            float tail=car==Car::cala?1.99f:2.09f;
            m.beam(p(s*x,.015f,1.808f),p(s*x,.001f,tail),.017f,.036f,carbon);
        }
    }
    if(ev) {
        // The battery enclosure has extrusion seams and an orange conduit
        // to the rear drive unit. There are no silencers or exhaust tips.
        for(float s:{-1.f,1.f}) {
            plate(s*.32f,.047f,.548f,1.581f,.01f,pan);
            for(float z:{-.57f,-.292f,-.014f,.264f,.542f}) stud(s*.548f,z,.014f);
            m.tube(p(s*.026f,.017f,-.893f),p(s*.026f,.017f,1.116f),.013f,bus,8);
            for(float z:{-.568f,.032f,.63f}) rib(.03f*s,z,.066f,.044f,.031f,seam);
        }
    } else {
        // Dual pipes on the six and eight, one on the lightweight four.
        plate(0,.015f,.413f,1.775f,.013f,steel);
        for(float s:{-1.f,1.f}) {
            plate(.428f*s,.013f,.367f,1.379f,.008f,pan);
            if(car==Car::cala && s<0) continue;
            float x=car==Car::cala?0.f:.086f*s;
            V3 route[]{p(s*.268f,.006f,-1.237f),p(x,.018f,-.755f),p(x,.021f,.819f),
                       p(s*.336f,.015f,1.209f),p(s*.36f,.016f,1.626f),p(s*.407f,-.024f,1.948f)};
            for(unsigned j=1;j<std::size(route);++j)
                m.tube(route[j-1],route[j],.023f,heat,9,false);
            for(float z:{-.653f,.017f,.608f}) {
                m.tube(p(x,.021f,z-.013f),p(x,.021f,z+.013f),.025f,zinc,9);
                rib(x,z,.123f,.023f,.019f,pan);
            }
            plate(x,-.353f,.13f,.358f,.045f,zinc);
            plate(s*.354f,1.572f,.188f,.34f,.039f,zinc);
            for(float sign:{-1.f,1.f}) rib(.354f*s,1.571f+sign*.092f,.198f,.015f,.043f,pan);
        }
    }
    for(auto i=start;i<m.mesh.vertices.size();++i) {
        auto& v=m.mesh.vertices[i];
        v.u=float(FloorPan);
        v.v=0;
    }
}
}
