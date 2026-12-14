// Shared cabin and running gear, and the original Bruma S6 body. Dimensions in metres.
#include "Bodywork.hpp"
#include "world/Mesh.hpp"
#include "BakeOcclusion.hpp"
#include "sim/Vehicle.hpp"
#include "render/DriverRig.hpp"
#include "MakeDriver.hpp"
#include <cstdio>
#include <exception>

using namespace autodromo;
namespace {
constexpr SurfaceStyle enamel{Paint,0xED461A,Body}, graphite{Carbon,0x24282C,Body};
constexpr SurfaceStyle shadow{Matte,0x101318,Body}, silver{Polished,0xCDCFD1,Body};
constexpr SurfaceStyle glazing{Glass,0x152535,Body}, tail{RearLight,0xFF130B,Body};
constexpr SurfaceStyle stop{StopLight,0xC61007,Body}, reverseLamp{ReverseLight,0x9098A2,Body};
constexpr SurfaceStyle grille{Grille,0x191B1F,Body};
constexpr SurfaceStyle light{HeadLight,0xE8F5FF,Body}, leather{Cockpit,0x272B31,Body};
constexpr V3 up{0,1,0}, back{0,0,1}, axisX{1,0,0};
float bell(float x) { return std::exp(-x*x); }
float width(float z) {
    return .920f+.076f*bell((z-1.34f)/.73f)+.045f*bell((z+1.32f)/.57f)
        -.143f*square(saturate((-z-1.515f)/.76f))-.105f*square(saturate((z-1.66f)/.52f));
}
float upper(float t,float z) {
    float hood = .717f+.061f*std::tanh((z+.15f)*1.7f)+.06f*bell((z-1.8f)/1.0f)
                -.168f*square(saturate((-z-1.25f)/1.02f));
    float flare = .229f*bell((z+1.30f)/.69f)+.11f*bell((z-1.43f)/.69f);
    return hood-.026f*t*t+flare*bell((std::abs(t)-.835f)*4.f)
        -.039f*std::pow(std::abs(t),18.f);
}
float bottom(float z) {
    float d=std::min(std::abs(z+Vehicle::front),std::abs(z-Vehicle::rear));
    if(d>=.397f) return .136f;
    if(d>=.374f) return std::lerp(Vehicle::radius,.136f,(d-.374f)/.023f);
    return Vehicle::radius+std::sqrt(std::max(0.f,square(.374f)-d*d));
}
V3 flank(float s,float z,float t) {
    float y=std::lerp(upper(1,z),bottom(z),t);
    float x=width(z)+.014f*std::sin(pi*t)-.048f*square(t)-.027f*bell((t-.68f)*5.f)*bell(z*1.6f);
    return {s*x,y,z};
}
float canopyHeight(float z) {
    float front = saturate((z+1.09f)/1.13f), rear=saturate((1.54f-z)/1.13f);
    return 1.286f-.59f*std::pow(1-front,1.46f)-.462f*std::pow(1-rear,1.35f)-.028f*square(z-.21f);
}
V3 canopy(float x,float z) {
    float amount=saturate((canopyHeight(z)-.78f)*2);
    return {x*(.732f-.125f*amount),canopyHeight(z)-.044f*x*x,z};
}
V3 sideWindow(float side,float z,float v){
    V3 rail=canopy(side,z);
    V3 sill{side*.79f,upper(.79f/width(z),z)-.01f,z};
    return rail+(sill-rail)*v;
}
void windows(Builder& m) {
    // The optical pass uses one contiguous range of indices. Keep uv.y in a
    // separate interval on the side windows to identify their ceramic border.
    m.patch(42,68,[](float u,float v){return canopy(u*2-1,std::lerp(-1.09f,1.54f,v));},up,glazing);
    auto sideFirst=m.mesh.vertices.size();
    for(float side:{-1.f,1.f})
        m.patch(48,9,[&](float u,float v){return sideWindow(side,std::lerp(-1.09f,1.54f,u),v);},axisX*side,glazing);
    for(size_t i=sideFirst;i<m.mesh.vertices.size();++i) m.mesh.vertices[i].v+=2.f;
    m.mesh.glassCount=U32(m.mesh.indices.size());
}
void sealsAndWipers(Builder& m) {
    for(float z:{-.20f,.653f,1.429f}) for(int j=0;j<30;++j) {
        auto p=[&](int i) {
            float x=2.f*i/30.f-1.f;
            return canopy(x,z-(z>1?.16f*square(x):0))+up*.0045f;
        };
        m.tube(p(j),p(j+1),.0094f,shadow,7,false);
    }
    for(float side:{-1.f,1.f}) {
        for(int j=0;j<32;++j) {
            auto bead=[&](int i) {
                return canopy(side*.947f,-1.01f+2.44f*i/32.f)+up*.004f;
            };
            m.tube(bead(j),bead(j+1),.007f,shadow,6,false);
        }
        auto arc=[&](int i) {
            float u=i/14.f;
            return canopy(side*(.021f+.806f*u),-.932f+.062f*u+.048f*u*u)+up*.013f;
        };
        auto joint=arc(7)+up*.015f;
        auto base=canopy(side*.121f,-1.007f)+up*.043f;
        m.tube(base-up*.045f,base,.012f,graphite,10);
        m.beam(base,joint,.014f,.009f,shadow);
        m.beam(arc(4),joint,.016f,.008f,graphite);
        m.beam(arc(10),joint,.016f,.008f,graphite);
        for(int j=0;j<14;++j) m.beam(arc(j),arc(j+1),.011f,.012f,shadow);
    }
    // Radio fin and a flexible base sitting flush on the roof panel.
    for(float side:{-1.f,1.f})
        m.patch(18,8,[&](float u,float v){
            float z=.373f+.218f*u;
            float lift=.087f*std::sin(pi*std::pow(u,1.71f));
            return canopy(0,z)+V3{side*(.022f-.018f*v)*std::sin(pi*u),.013f+v*lift,0};
        },side*axisX,graphite);
}
void coachwork(Builder& m) {
    m.patch(56,126,[](float u,float v){
        float x=u*2-1,z=std::lerp(-2.23f,2.16f,v);
        return V3{x*width(z),upper(x,z),z};
    },up,{Deck,enamel.color,Body});
    m.box(V3{0,.137f,0},V3{1.47f,.08f,4.17f},graphite);
    for(float side:{-1.f,1.f}) {
        V3 out=side*axisX;
        m.patch(208,12,[&](float u,float v){return flank(side,std::lerp(-2.23f,2.16f,u),v);},out,enamel);
        for(float z0:{-Vehicle::front,Vehicle::rear}) {
            m.patch(60,3,[&](float u,float v){
                float a=u*pi, z=z0+.376f*std::cos(a);
                return V3{side*(width(z)-.037f-.18f*v),Vehicle::radius+.373f*std::sin(a),z};
            },-up,shadow);
            for(int i=0;i<36;++i) {
                auto arch=[&](int j){
                    float a=j*pi/36, z=z0+.382f*std::cos(a);
                    return V3{side*(width(z)-.031f),Vehicle::radius+.38f*std::sin(a),z};
                };
                m.tube(arch(i),arch(i+1),.012f,graphite,6,false);
            }
        }
        m.beam(V3{side*.928f,.12f,-.89f},V3{side*.968f,.14f,.985f},.108f,.062f,graphite);
        m.beam(V3{side*.964f,.157f,-.84f},V3{side*1.005f,.169f,.973f},.018f,.018f,enamel);
        m.quad(V3{side*.95f,.195f,.46f},V3{side*.975f,.49f,.53f},
               V3{side*.985f,.609f,.995f},V3{side*.96f,.18f,.879f},{Grille,0x333940,Body},out);
        for(int i=0;i<4;++i) {
            m.beam(V3{side*.974f,.224f+i*.067f,.54f},V3{side*.987f,.235f+i*.08f,.91f},
                   .012f,.018f,graphite);
        }
        m.beam(V3{side*.941f,.65f,.233f},V3{side*.948f,.655f,.393f},.018f,.023f,graphite);
        for(float z0:{-.786f,.463f}) {
            for(int i=0;i<16;++i) {
                auto line=[&](float t){return flank(side,z0+.044f*t,t)+out*.002f;};
                m.tube(line(i/16.f),line((i+1)/16.f),.0035f,shadow,5,false);
            }
        }
        for(int i=0;i<18;++i) {
            auto seam=[&](int j) {
                float z=-2.16f+1.19f*j/18;
                return V3{side*.602f*width(z),upper(.602f,z)+.001f,z};
            };
            m.tube(seam(i),seam(i+1),.003f,shadow,5,false);
        }
        // Dark intake blades on the rear haunches.
        for(int i=0;i<6;++i) {
            float z=1.23f+i*.07f;
            m.beam(V3{side*.685f*width(z),upper(.685f,z)+.007f,z},
                   V3{side*.853f*width(z),upper(.853f,z)+.003f,z},.038f,.015f,graphite);
        }
    }
}
void greenhouse(Builder& m) {
    // Glazed greenhouse, separate pillars and roof.
    sealsAndWipers(m);
    m.patch(24,18,[](float u,float v){
        return canopy(u*2-1,std::lerp(-.195f,.641f,v))+up*.016f;
    },up,graphite);
    m.patch(24,18,[](float u,float v){
        return canopy(u*2-1,std::lerp(-.195f,.641f,v))-up*.002f;
    },-up,leather);
    for(float side:{-1.f,1.f}) {
        auto sideGlass=[&](float z,float v){return sideWindow(side,z,v);};
        m.patch(14,8,[&](float u,float v){
            float z=std::lerp(.52f+.23f*v,1.56f,u);
            return sideGlass(z,v)+axisX*side*.012f;
        },axisX*side,enamel);
        for(int i=0;i<32;++i) {
            float a=-1.06f+i*.08f,b=a+.08f;
            m.tube(canopy(side,a),canopy(side,b),.033f,a<-.19f || a>.59f?enamel:graphite,10,false);
            m.tube(sideGlass(a,.975f),sideGlass(b,.975f),.019f,graphite,8,false);
        }
        m.tube(sideGlass(.517f,0),sideGlass(.625f,1),.036f,shadow,10);
        m.tube(V3{side*.76f,.768f,-.68f},V3{side*1.025f,.875f,-.56f},.025f,graphite);
        V3 mirror{side*1.033f,.897f,-.574f};
        m.patch(24,14,[&](float u,float v){
            float a=tau*u,b=pi*v;
            return mirror+V3{.132f*std::sin(b)*std::cos(a),.056f*std::cos(b),.079f*std::sin(b)*std::sin(a)};
        },V3{0,0,0},enamel);
        m.patch(32,5,[&](float u,float v) {
            float angle=tau*u;
            return mirror+V3{.111f*v*std::cos(angle),.043f*v*std::sin(angle),.082f-.011f*v*v};
        },back,{Mirror,0xB6C3D3,Body});
        for(int j=0;j<32;++j) {
            auto edge=[&](int k){
                return mirror+V3{.113f*std::cos(tau*k/32),.044f*std::sin(tau*k/32),.069f};
            };
            m.tube(edge(j),edge(j+1),.005f,shadow,6,false);
        }
    }
}
void nose(Builder& m) {
    auto fascia=[](float x,float v) {
        constexpr float z=-2.23f;
        return V3{x*flank(1,z,1-v).x,std::lerp(.136f,upper(x,z),v),
                  z-.071f*std::sin(v*pi)*(1-x*x)+.056f*bell(x*1.8f)*(1-v)};
    };
    m.patch(48,14,[&](float u,float v){return fascia(u*2-1,v);},-back,enamel);
    // Follow the bumper contours and leave a narrow painted return around
    // the centre inlet. All coordinates are on the same shell as the fascia.
    auto mouth=[&](float u,float v) {
        float t=2*u-1;
        float x=t*(.646f-.12f*v-.024f*square(t)*(1.f-v));
        return fascia(x,.033f+.087f*t*t+v*(.56f-.14f*t*t))-back*.009f;
    };
    m.patch(36,9,mouth,-back,grille);
    for(int i=0;i<32;++i) {
        for(float t:{0.f,1.f}) m.tube(mouth(i/32.f,t),mouth((i+1)/32.f,t),.011f,graphite,7,false);
    }
    for(int i=-4;i<=4;++i) {
        float u=.5f+i*.106f;
        m.beam(mouth(u,0)-back*.005f,mouth(u,1)-back*.008f,.011f,.019f,graphite);
    }
    auto splitter=[&](float u,float v) {
        float x=2*u-1;
        return V3{.909f*x,.112f+.028f*std::abs(x)+.014f*std::cos(x*7.f),
                  -2.38f+.164f*x*x+.328f*v};
    };
    m.patch(46,5,splitter,up,graphite);
    m.patch(46,2,[&](float u,float v){return splitter(u,0)-up*.028f*v;},-back,graphite);
    for(int i=-1;i<=1;++i) {
        float x=i*.059f;
        m.beam(fascia(x+.019f,.715f)-back*.008f,fascia(x-.019f,.866f)-back*.008f,
               .021f,.012f,silver,back);
    }
    for(float s:{-1.f,1.f}) {
        auto duct=[&](float u,float v) {
            float x=std::lerp(.683f-.119f*v,.968f-.052f*(1-v),u);
            return fascia(s*x,.075f-.046f*u+v*(.481f+.149f*u))-back*.0085f;
        };
        m.patch(12,10,duct,-back,shadow);
        for(int i=0;i<3;++i) {
            float v=.116f+i*.324f;
            for(int j=0;j<9;++j)
                m.tube(duct(j/9.f,v),duct((j+1)/9.f,v),.01f,graphite,6,false);
        }
        // Inset covers and three curved light guides. They follow the upper
        // skin of each fender instead of cutting through it as straight beams.
        auto lens=[&](float u,float v,float lift) {
            float t=2*v-1;
            float x=s*(.729f+.198f*(2*u-1)*(.989f-.187f*t*t)+.068f*t);
            float z=-2.199f+.069f*u+(.124f+.152f*u)*v;
            return V3{x*width(z),upper(x,z)+lift,z};
        };
        m.patch(22,11,[&](float u,float v){return lens(u,v,.005f);},up,shadow);
        for(int i=0;i<3;++i) {
            float t=.186f+.288f*i;
            m.patch(21,2,[&](float u,float v){
                float x=std::lerp(.069f+.092f*i,.949f-.012f*i,u);
                return lens(x,t+.128f*(v-.5f)*(1.13f-.73f*u),.009f);
            },up,light);
        }
        m.patch(18,2,[&](float u,float v){
            return fascia(s*(.555f+.39f*u),.758f+.086f*u+.052f*v)-back*.004f;
        },-back,shadow);
        m.patch(18,2,[&](float u,float v){
            return fascia(s*(.573f+.355f*u),.773f+.086f*u+.022f*v)-back*.007f;
        },-back,light);
        for(int j=0;j<5;++j) {
            m.patch(10,3,[&](float u,float v) {
                float x=s*(.233f+.19f*u+.018f*j);
                float z=-1.661f+.044f*u+j*.058f+v*.025f;
                return V3{x*width(z),upper(x,z)+.002f+.008f*v*std::sin(pi*u),z};
            },up,graphite);
            m.patch(10,1,[&](float u,float v){
                float x=s*(.233f+.19f*u+.018f*j);
                float z=-1.636f+.044f*u+j*.058f;
                return V3{x*width(z),upper(x,z)+(.002f+.008f*std::sin(pi*u))*v,z};
            },back,shadow);
        }
    }
}
void tailSection(Builder& m) {
    constexpr float z=2.16f;
    auto rear=[](float x,float t){
        float y=std::lerp(.136f,upper(x,z),t);
        return V3{x*flank(1,z,1-t).x,y,z+.065f*std::sin(pi*t)*(1-x*x)};
    };
    m.patch(64,22,[&](float u,float v){return rear(u*2-1,v);},back,enamel);
    m.patch(50,6,[&](float u,float v){
        float x=(u*2-1)*(.94f-.072f*(1-v));
        return rear(x,std::lerp(.501f+.071f*x*x,.851f-.012f*x*x,v))+back*.008f;
    },back,grille);
    auto strip=[&](float from,float to,float t,float radius,SurfaceStyle style){
        for(int i=0;i<32;++i){
            auto point=[&](int j){
                float x=std::lerp(from,to,j/32.f);
                return rear(x,t+.009f*x*x)+back*.023f;
            };
            m.tube(point(i),point(i+1),radius,style,8,false);
        }
    };
    strip(-.937f,.937f,.813f,.0145f,tail);
    strip(-.93f,.93f,.778f,.005f,stop);
    strip(-.235f,.235f,.966f,.008f,stop);
    for(float s:{-1.f,1.f}) {
        strip(s*.512f,s*.912f,.674f,.014f,tail);
        m.beam(rear(s*.912f,.68f)+back*.023f,rear(s*.937f,.822f)+back*.023f,.022f,.028f,tail);
        for (int i=0;i<8;++i) {
            float x=s*(.28f+.068f*i);
            m.beam(rear(x,.55f)+back*.02f,rear(x+.035f*s,.647f)+back*.02f,.02f,.008f,graphite);
        }
        m.beam(V3{s*.878f,.159f,1.84f},V3{s*.824f,.18f,2.19f},.088f,.07f,graphite);
        m.box(V3{s*.682f,.374f,2.211f},V3{.198f,.021f,.02f},stop);
        m.box(V3{s*.436f,.385f,2.228f},V3{.164f,.042f,.02f},shadow);
        m.box(V3{s*.436f,.385f,2.24f},V3{.143f,.012f,.01f},reverseLamp);
        // Two round tailpipes on each side with a recessed dark throat.
        for(float x:{.528f,.692f}) {
            V3 tip{s*x,.251f,2.269f};
            m.tube(tip-back*.18f,tip,.073f,silver,28,false);
            m.tube(tip-back*.08f,tip-back*.008f,.067f,shadow,28);
            m.ring(tip,back,.069f,.006f,silver,28,6);
        }
    }
    m.patch(32,7,[](float u,float v){
        float x=2*u-1;
        return V3{x*(.88f-.085f*v),.105f+.222f*v,2.118f+.142f*v-.037f*x*x};
    },back,graphite);
    for(int i=-4;i<=4;++i) {
        m.beam(V3{i*.105f,.135f,1.72f},V3{i*.107f,.167f,2.299f},.019f,.137f,graphite);
    }
    for(int i=-1;i<=1;++i) m.beam(V3{.05f*i-.015f,.541f,2.25f},
                                     V3{.05f*i+.015f,.604f,2.25f},.013f,.026f,silver);
    m.box(V3{0,.421f,2.239f},V3{.383f,.091f,.018f},graphite);
    m.quad(V3{-.18f,.462f,2.25f},V3{.18f,.462f,2.25f},V3{.18f,.382f,2.25f},V3{-.18f,.382f,2.25f},
           {Plate,0x101214,Body},back);
    // Twin deck seams and recessed grille frame.
    strip(-.865f,.865f,.495f,.005f,graphite);
    for(float side:{-1.f,1.f}) {
        m.beam(V3{side*.805f,.288f,2.176f},V3{side*.811f,.392f,2.182f},.072f,.021f,shadow);
        m.beam(V3{side*.807f,.398f,2.183f},V3{side*.757f,.487f,2.192f},.064f,.021f,shadow);
    }
    // A shallow swan-neck wing and carbon endplates.
    for(float s:{-1.f,1.f}) {
        m.beam(V3{s*.529f,.838f,1.782f},V3{s*.52f,1.031f,1.991f},.024f,.083f,graphite);
        m.beam(V3{s*.52f,1.031f,1.991f},V3{s*.52f,1.028f,2.081f},.023f,.043f,graphite);
        m.orientedBox(V3{s*.956f,1.015f,2.058f},axisX*.012f,V3{0,.075f,-.008f},V3{0,.018f,.164f},graphite);
    }
    auto blade=[](float u,float v){
        float x=u*2-1;
        return V3{x*.956f,.995f+.019f*x*x+.041f*v-.017f*std::sin(pi*v),1.926f+.269f*v-.047f*x*x};
    };
    m.patch(44,9,blade,up,graphite);
    for(int i=0;i<26;++i) {
        for(float t:{0.f,1.f}) m.tube(blade(i/26.f,t),blade((i+1)/26.f,t),.011f,graphite,7,false);
    }
}

void wheels(Builder& m,Car model) {
    for(int i=0;i<4;++i) {
        float s=i%2==0?-1.f:1.f;
        Part part=Part(FrontLeft+i);
        auto first=m.mesh.vertices.size();
        SurfaceStyle tire{Rubber,0x222327,part}, alloy{Rim,0x636368,part};
        SurfaceStyle cut{Polished,0xADB1B3,part}, disk{Rotor,0xAAA6A1,part};
        V3 axis=s*axisX;
        V3 center{Vehicle::wheelOffset(i).x,Vehicle::radius,-Vehicle::wheelOffset(i).y};
        auto offset=[&](float t){return center+axis*t;};
        float t=i<2?.134f:.146f;
        m.tube(offset(-t+.017f),offset(t-.017f),Vehicle::radius,tire,64,false);
        for(float sign:{-1.f,1.f}) {
            m.ring(offset(sign*(t-.02f)),axis,.317f,.027f,tire,56,8);
            m.tube(offset(sign*(t-.026f)),offset(sign*t),.318f,tire,56,true);
        }
        for(float groove:{-.086f,-.024f,.03f,.089f})
            m.ring(offset(groove),axis,.343f,.003f,{Rubber,0x0C0D0F,part},48,4);
        m.tube(offset(t+.0005f),offset(t+.002f),.269f,{Matte,0x0D0E13,part},56);
        m.ring(offset(t+.011f),axis,.256f,.012f,alloy,56,8);
        m.ring(offset(t+.021f),axis,.262f,.003f,cut,56,5);
        m.tube(offset(t+.003f),offset(t+.006f),.182f,disk,48);
        m.ring(offset(t+.007f),axis,.177f,.004f,cut,48,4);
        m.tube(offset(t+.0065f),offset(t+.009f),.094f,{Rim,0x373C43,part},40);
        m.ring(offset(t+.0092f),axis,.088f,.0031f,cut,40,4);
        m.tube(offset(t+.01f),offset(t+.036f),.066f,alloy,28);
        m.tube(offset(t+.035f),offset(t+.039f),.035f,cut,24);
        m.tube(offset(t+.039f),offset(t+.041f),.031f,{Matte,0x171B23,part},24);
        for(float k:{-1.f,0.f,1.f}) {
            V3 a=offset(t+.042f)+V3{0,-.011f,s*k*.011f-.005f*s};
            m.beam(a,a+V3{0,.022f,.01f*s},.0066f,.0026f,cut,axis);
        }
        // Wheel coordinates in metres stay attached to the unsprung part.
        // This gives tread, wall moulding and disc holes the correct spin.
        for(auto n=first;n<m.mesh.vertices.size();++n) {
            auto& v=m.mesh.vertices[n];
            auto mat=v.tag&65535;
            if(mat!=Rotor && mat!=Rubber) continue;
            v.u=v.y-center.y;
            v.v=s*(v.z-center.z);
        }
        int spokes=model==Car::bruma?10:model==Car::cala?5:7;
        if(model==Car::cala) alloy.color=0xBECAD8;
        if(model==Car::filo) alloy.color=0x53535A;
        for(int j=0;j<spokes;++j) {
            float angle=j*tau/spokes;
            auto radial=[&](float a,float r0,float radius) {
                return offset(t+r0)+V3{0,std::cos(a),std::sin(a)}*radius;
            };
            if(model==Car::cala) {
                auto p=[&](float a,float r){return radial(angle+a,.028f-.019f*r/.25f,r);};
                m.quad(p(-.43f,.052f),p(.43f,.052f),p(.095f,.252f),p(-.146f,.252f),alloy,axis);
                m.beam(p(-.015f,.054f),p(-.032f,.249f),.035f,.023f,cut,axis);
                m.tube(radial(angle,.035f,.042f),radial(angle,.047f,.042f),.0085f,shadow,9);
                continue;
            }
            if(model==Car::filo) {
                for(float a:{-1.f,1.f}) {
                    auto p=radial(angle+.115f*a,.041f,.056f);
                    auto q=radial(angle+.205f*a+.059f,.012f,.254f);
                    m.beam(p,q,.019f,.028f,alloy,axis);
                    m.beam(p+axis*.011f,q+axis*.011f,.005f,.006f,cut,axis);
                }
                m.tube(radial(angle,.041f,.037f),radial(angle,.046f,.037f),.006f,graphite,7);
                continue;
            }
            V3 inner=radial(angle,.019f,.051f),elbow=radial(angle-.055f,.032f,.151f);
            m.beam(inner,elbow,.028f,.03f,alloy,axis);
            for(float spread:{.04f,-.149f}) {
                V3 end=radial(angle+spread,.016f,.25f);
                m.beam(elbow,end,.018f,.018f,alloy,axis);
                m.beam(elbow+axis*.01f,end+axis*.01f,.006f,.005f,cut,axis);
            }
            if(j%2==0) m.tube(radial(angle,.036f,.05f),radial(angle,.046f,.05f),.0075f,cut,7);
        }
        Part hub=Part(HubFrontLeft+i);
        SurfaceStyle caliper{Brake,model==Car::filo?0xF5B515u:0xD74516u,hub};
        V3 mount=offset(t+.012f)+V3{0,.012f,.158f};
        m.box(mount,V3{.017f,.124f,.073f},caliper);
        for(float dir:{-1.f,1.f}) {
            m.box(mount+up*(dir*.069f)-back*.01f,V3{.017f,.023f,.052f},caliper);
            V3 screw=mount+up*(dir*.038f)+axis*.009f;
            m.tube(screw,screw+axis*.003f,.006f,{Polished,0x888C8F,hub},8);
        }
    }
}
constexpr SurfaceStyle trim{Rim,0x777C80,Body},stitch{Seat,0xB95928,Body};
void dash(Builder& m) {
    auto lip=[](float s,float t) {
        // Padded top curling over the fascia, gently recessed at the ends.
        float k=(s*2-1),angle=t*1.45f;
        return V3{.771f*k,.801f+.038f*std::cos(angle)-.019f*k*k,
                  -.357f+.049f*std::sin(angle)+.086f*k*k};
    };
    m.patch(32,9,lip,up+back,leather);
    m.patch(32,5,[&](float u,float v){return lip(u,0)-v*V3{0,.043f,.442f};},up,leather);
    m.patch(32,4,[&](float u,float v){return lip(u,1)-v*V3{0,.223f,.061f};},back,leather);
    m.patch(32,3,[&](float u,float v){return lip(u,1)+V3{0,-.05f*v,.0015f-.012f*v};},back,graphite);
    for(int i=0;i<36;++i) {
        auto rail=[&](int k){return lip(k/36.f,1)+back*.001f;};
        m.tube(rail(i),rail(i+1),.0038f,enamel,8,false);
    }
    for(int i=0;i<130;++i)
        m.tube(lip(i/130.f,.54f),lip((i+.56f)/130,.54f),.00091f,stitch,4,false);
    for(float side:{-1.f,1.f}) {
        for(int i=0;i<15;++i) {
            auto pillar=[&](int k) {
                float z=-.982f+.058f*k;
                return canopy(side,z)-axisX*(side*.023f)-up*.011f;
            };
            m.tube(pillar(i),pillar(i+1),.034f,leather,12,false);
            V3 edge=V3{-side*.021f,-.019f,.017f};
            m.tube(pillar(i)+edge,pillar(i+1)+edge,.0021f,trim,5,false);
        }
        m.tube(V3{side*.726f,.735f,-.76f},V3{side*.714f,.791f,.384f},.039f,leather);
        m.tube(V3{side*.709f,.739f,-.76f},V3{side*.693f,.788f,.384f},.0032f,stitch,6);
        m.box(V3{side*.713f,.594f,.014f},V3{.123f,.037f,.38f},graphite);
    }
    for(float x:{-.627f,-.028f,.15f,.642f}) {
        V3 c{x,.735f,-.301f+.086f*square(x/.771f)};
        m.tube(c-back*.042f,c+back*.007f,.058f,graphite,38);
        m.tube(c+back*.007f,c+back*.011f,.05f,shadow,38);
        m.ring(c+back*.009f,back,.055f,.0045f,trim,36,6);
        m.ring(c+back*.012f,back,.049f,.0016f,silver,36,5);
        for(int k=-3;k<=3;++k) {
            float height=k*.012f;
            float span=2.f*std::sqrt(square(.048f)-square(height));
            m.orientedBox(c+V3{0,height,.014f},axisX*(span*.5f),V3{0,.0016f,.0007f},V3{0,-.0018f,.0045f},leather);
        }
        m.box(c+back*.021f,V3{.03f,.006f,.009f},trim);
    }
    // Recessed centre console with two knurled selectors and four toggles.
    V3 axis=unit(V3{0,.76f,1}), slope=simd_cross(axis,axisX);
    V3 center{.055f,.625f,-.213f};
    auto panel=[&](float x,float y,float z){return center+axisX*x+slope*y+axis*z;};
    m.orientedBox(center-axis*.037f,axisX*.144f,slope*.081f,axis*.042f,graphite);
    // Satin switch plate. The two recessed dials sit above the plate,
    // with engraved radial scales in the same plane as the fasteners.
    m.orientedBox(center+axis*.006f,axisX*.131f,slope*.073f,axis*.003f,{Cockpit,0x30353B,Body});
    for(float dx:{-.121f,.121f}) for(float dy:{-.062f,.062f}) {
        auto a=panel(dx,dy,.0085f);
        m.tube(a,a+axis*.0018f,.0034f,trim,8);
        m.beam(a+axis*.002f-axisX*.0022f,a+axis*.002f+axisX*.0022f,.0008f,.00045f,shadow,axis);
    }
    for(float s:{-1.f,1.f}) {
        V3 c=panel(s*.065f,.022f,.009f);
        for(int j=-9;j<=9;++j) {
            float angle=j*.256f;
            auto dir=std::sin(angle)*axisX+std::cos(angle)*slope;
            auto transverse=std::cos(angle)*axisX-std::sin(angle)*slope;
            auto a=c+.037f*dir+.0003f*axis;
            auto b=a+(j%3==0?.0063f:.0034f)*dir;
            auto edge=transverse*(j%3==0?.00115f:.00058f);
            m.quad(a-edge,a+edge,b+edge,b-edge,{Cockpit,j==9?0xE45225u:0xBCB7ACu,Body},axis);
        }
        m.tube(c,c+axis*.021f,.032f,trim,30);
        m.tube(c+axis*.021f,c+axis*.025f,.031f,leather,30);
        m.ring(c+axis*.021f,axis,.031f,.0018f,silver,30,5);
        for(int j=0;j<24;++j) {
            V3 v=axisX*std::cos(j*tau/24)+slope*std::sin(j*tau/24);
            m.tube(c+.032f*v,c+.032f*v+axis*.019f,.0011f,shadow,4,false);
        }
        V3 direction=unit(slope+.39f*axisX*s);
        m.tube(c+axis*.025f+.016f*direction,c+axis*.025f+.03f*direction,.0016f,{Cockpit,0xFA592A,Body},5,false);
    }
    for(int i=0;i<4;++i) {
        float x=(i-1.5f)*.056f;
        auto c=panel(x,-.043f,.011f);
        m.orientedBox(c,.023f*axisX,.015f*slope,.006f*axis,graphite);
        m.orientedBox(c+axis*.007f,.016f*axisX,.002f*slope,.001f*axis,{Cockpit,i==1?0xFA592Au:0xB9C7CFu,Body});
    }
}
void timer(Builder& m) {
    // Canted toward the driver's eye. This is an emissive in-world surface,
    // so it remains readable when the screen-space HUD is hidden.
    const V3 center{.05f,.851f,-.273f};
    auto face=unit(V3{-.53f,.226f,1.f});
    auto across=unit(simd_cross(up,face)),rise=simd_cross(face,across);
    auto pos=[&](float x,float y,float depth=0.f){return center+across*x+rise*y+face*depth;};
    m.orientedBox(pos(0,-.068f,-.028f),across*.093f,rise*.0054f,face*.026f,graphite);
    for(float side:{-1.f,1.f}) {
        auto anchor=pos(.086f*side,-.067f,-.022f);
        m.beam(anchor,anchor-up*.015f-back*.076f,.024f,.011f,graphite);
        m.beam(anchor,anchor-up*.021f+back*.025f,.024f,.008f,leather);
        m.beam(pos(.114f*side,-.060f,.001f),pos(.114f*side,.060f,.001f),.0017f,.0036f,trim,face);
    }
    m.beam(pos(-.114f,-.060f,.001f),pos(.114f,-.060f,.001f),.003f,.0016f,trim,face);
    m.orientedBox(pos(0,0,-.018f),across*.128f,rise*.069f,face*.014f,graphite);
    m.orientedBox(pos(0,0,-.004f),across*.122f,rise*.063f,face*.004f,shadow);
    m.orientedBox(pos(0,.068f,-.003f),across*.129f,rise*.0025f,face*.022f,leather);
    for(float x:{-.121f,.121f}) for(float y:{-.052f,.052f}) {
        auto screw=pos(x,y,-.004f);
        m.tube(screw,screw+face*.0054f,.0031f,trim,10);
        m.tube(screw+face*.0054f,screw+face*.0056f,.0017f,shadow,6);
    }
    m.quad(pos(-.111f,.057f,.0009f),pos(.111f,.057f,.0009f),
           pos(.111f,-.057f,.0009f),pos(-.111f,-.057f,.0009f),{LapDisplay,0xFFFFFF,Body},face);
}
void interior(Builder& m) {
    dash(m);
    timer(m);
    m.box(V3{0,.681f,.891f},V3{1.512f,.16f,.962f},leather);
    m.box(V3{0,.584f,.773f},V3{1.481f,.388f,.131f},shadow);
    for(float side:{-1.f,1.f}) {
        V3 point{side*.417f,.765f,1.115f};
        m.tube(point,point+up*.023f,.118f,shadow,24);
        m.ring(point+up*.025f,up,.114f,.004f,graphite,24,6);
    }
    m.box(V3{-.345f,.81f,-.304f},V3{.345f,.16f,.129f},leather);
    m.box(V3{-.345f,.81f,-.239f},V3{.309f,.141f,.012f},shadow);
    m.quad(V3{-.491f,.748f,-.232f},V3{-.199f,.748f,-.232f},
           V3{-.199f,.872f,-.232f},V3{-.491f,.872f,-.232f},{Screen,0x102029,Body},back);
    m.box(V3{0,.404f,.06f},V3{1.57f,.095f,.81f},leather);
    // Keep the transmission tunnel below the lowest bank of switches.
    m.box(V3{.052f,.488f,-.035f},V3{.268f,.11f,.65f},leather);
    m.box(V3{.052f,.548f,-.035f},V3{.235f,.011f,.62f},{Cockpit,0x1E2228,Body});
    for(float x:{-.069f,.173f})
        m.tube(V3{x,.546f,-.167f},V3{x,.546f,.258f},.0025f,trim,8);
    for(float side:{-1.f,1.f}) {
        m.box(V3{side*.764f,.566f,.03f},V3{.058f,.36f,1.18f},leather);
        m.beam(V3{side*.728f,.705f,-.35f},V3{side*.727f,.715f,.364f},.015f,.013f,enamel);
    }
    for(float side:{-1.f,1.f})
        m.beam(V3{side*.732f,.764f,-.75f},V3{side*.731f,.743f,.45f},.064f,.069f,leather);
    auto hood=[](float u,float v) {
        float t=2*u-1;
        return V3{-.345f+.186f*t,.907f-.049f*square(square(square(t)))-.062f*v*v,-.198f-.23f*v+.017f*t*t};
    };
    m.patch(44,8,hood,up,leather);
    m.patch(44,2,[&](float u,float v) {return hood(u,0)-up*.022f*v;},back,leather);
    m.box(V3{0,.515f,-.408f},V3{1.55f,.45f,.1f},leather);
    V3 mid=pilot::wheel, axis=pilot::column(), y=simd_cross(axis,axisX);
    SurfaceStyle suede{Cockpit,0x1C1D20,Steering}, grip{Carbon,0x353A3D,Steering};
    SurfaceStyle brushed{Rim,0x94979B,Steering},black{Matte,0x101215,Steering};
    auto rim=[&](float u,float v){
        float a=tau*u,b=tau*v;
        V3 radial=axisX*std::cos(a)+y*std::sin(a);
        float t=std::sin(a), radius=pilot::rimRadius(t);
        float width=.0195f+.006f*bell((t-.04f)*3.6f)+.008f*bell((t-.345f)*10);
        // The thumb rests grow towards the inside of the rim.
        return mid+radial*(radius+.02f-width+width*std::cos(b))+axis*(.021f*std::sin(b));
    };
    m.patch(104,16,rim,V3{0,0,0},suede);
    m.patch(5,16,[&](float u,float v){
        auto p=rim(.241f+u*.018f,v);
        return p+.001f*unit(p-(mid+.172f*y));
    },y,{Seat,0xFF6A22,Steering});
    m.tube(mid-axis*.037f,mid+axis*.021f,.058f,grip,36);
    m.ring(mid+axis*.021f,axis,.052f,.0024f,brushed,48,7);
    m.tube(mid+axis*.021f,mid+axis*.027f,.045f,suede,40);
    m.tube(mid+axis*.027f,mid+axis*.029f,.029f,{Rim,0xCED1D4,Steering},32);
    m.ring(mid+axis*.029f,axis,.029f,.0015f,black,32,5);
    for(int i=0;i<6;++i) {
        float a=tau*(i+.5f)/6;
        V3 c=mid+axis*.026f+(axisX*std::cos(a)+y*std::sin(a))*.038f;
        m.tube(c,c+axis*.002f,.0027f,brushed,8);
        m.tube(c+axis*.002f,c+axis*.0025f,.0015f,black,6);
    }
    for(int i=-1;i<=1;++i)
        m.beam(mid+axis*.031f+axisX*(i*.013f-.006f)-y*.012f,
               mid+axis*.031f+axisX*(i*.013f+.006f)+y*.012f,.006f,.004f,
               {Matte,0x202931,Steering},axis);
    for(int i=0;i<104;++i) {
        auto point=[&](float k,float t) {return rim(k/104,t)+axis*.00055f;};
        m.tube(point(i,.295f),point(i+.63f,.328f),.00072f,{Seat,0xDE723E,Steering},5,false);
    }
    for(float s:{-1.f,1.f}) {
        V3 side=s*axisX;
        m.beam(mid+side*.024f-y*.139f,mid+side*.013f-y*.028f,.021f,.018f,grip,axis);
        m.beam(mid+side*.034f,mid+side*.168f-y*.021f,.044f,.026f,grip,axis);
        auto spoke=[&](float u,float v) {
            float d=.022f+.02f*saturate(u*1.7f);
            return mid+side*(.036f+.126f*u)+y*((2*v-1)*d-.013f*u)
                   +axis*(.016f-.008f*square(2*v-1)+.003f*std::sin(u*pi));
        };
        m.patch(14,8,spoke,axis,grip);
        for(int j=0;j<12;++j) {
            m.tube(spoke(j/12.f,.98f),spoke((j+1)/12.f,.98f),.0021f,brushed,6,false);
        }
        // Column-mounted paddles stay level as the wheel turns.
        V3 paddle=mid+side*.134f-axis*.066f;
        auto blade=[&](float u,float v) {
            float t=2*v-1;
            return paddle+side*(.035f*(u-.5f)-.022f*t*t)+y*.096f*t+axis*.012f*(u-.5f);
        };
        m.patch(4,16,blade,axis,trim);
        for(int j=0;j<16;++j)
            m.tube(blade(1,j/16.f),blade(1,(j+1)/16.f),.002f,silver,6,false);
        for(int k:{-1,1}) {
            V3 c=mid+side*.083f+axis*.018f+float(k)*.012f*y;
            m.tube(c,c+axis*.006f,.009f,black,16);
            m.tube(c+axis*.006f,c+axis*.009f,.0078f,
                {Seat,k>0?(s<0?0xEE4622u:0xF6A729u):0x858A90u,Steering},14);
        }
        V3 knob=mid+side*.119f+axis*.017f-y*.012f;
        m.tube(knob,knob+axis*.013f,.016f,brushed,24);
        m.tube(knob+axis*.013f,knob+axis*.015f,.014f,suede,24);
        m.ring(knob+axis*.014f,axis,.015f,.0017f,brushed,24,5);
        for(int j=-4;j<=4;++j) {
            V3 v=y*std::cos(j*.46f)+axisX*std::sin(j*.46f);
            m.tube(knob+axis*.003f+v*.019f,knob+axis*.003f+v*.022f,.0008f,brushed,5,false);
        }
        m.tube(knob+axis*.016f,knob+axis*.016f+(y+side*.5f)*.011f,.0016f,
               {Seat,0xFF6125,Steering},6,false);
        V3 seat{s*.361f,.784f,.551f};
        m.box(seat,V3{.459f,.386f,.118f},leather);
        m.box(seat+up*.242f,V3{.263f,.193f,.143f},leather);
    }
    m.tube(V3{0,1.269f,-.209f},V3{0,1.144f,-.341f},.011f,leather);
    m.tube(V3{0,1.163f,-.321f},V3{0,1.157f,-.327f},.014f,trim,12);
    m.tube(V3{0,1.297f,-.221f},V3{0,1.246f,-.221f},.031f,leather);
    m.patch(56,9,[](float u,float v) {
        float a=tau*u,b=pi*v;
        auto squareEdge=[](float x){return std::copysign(std::pow(std::abs(x),.21f),x);};
        return V3{.126f*squareEdge(std::cos(a))*std::sin(b),
                  1.119f+.038f*squareEdge(std::sin(a))*std::sin(b),-.327f+.024f*std::cos(b)};
    },V3{0,0,0},leather);
    m.box(V3{0,1.119f,-.315f},V3{.239f,.066f,.025f},shadow);
    m.quad(V3{-.113f,1.09f,-.301f},V3{.113f,1.09f,-.301f},
           V3{.113f,1.148f,-.301f},V3{-.113f,1.148f,-.301f},{Mirror,0xB5CBDE,Body},back);
}
}
int main(int argc, char** argv) {
    if(argc<2 || argc>3) return 1;
    Car design=Car::bruma;
    if(argc==3) {
        auto found=std::find_if(cars.begin(),cars.end(),[&](Car c){return std::string_view(argv[2])==spec(c).id;});
        if(found==cars.end()) return 1;
        design=*found;
    }
    try {
        Builder model;
        windows(model);
        if(design==Car::bruma) {
            coachwork(model);
            greenhouse(model);
            nose(model);
            tailSection(model);
        } else {
            // Raise the Cala's greenhouse from its belt line. The wheel hubs,
            // instrument panel and articulated driver keep their own frames.
            greenhouse(model);
            if(design==Car::cala) for(auto& v:model.mesh.vertices) {
                if(v.y>.76f) {
                    v.y=.76f+(v.y-.76f)*1.205f;
                    auto n=unit(V3{v.nx,v.ny/1.205f,v.nz});
                    v.nx=n.x;v.ny=n.y;v.nz=n.z;
                }
            }
            buildSkin(model,design);
        }
        wheels(model,design);
        model.mesh.cabinFirst=U32(model.mesh.indices.size());
        interior(model);
        makeDriver(model);
        // Round off the fascia returns. Use the inverse transpose of the bend for normals.
        for(auto& v:model.mesh.vertices) {
            if(design!=Car::bruma) {
                auto mat=v.tag&65535;
                if((mat==Paint || mat==Seat) && (v.rgb==enamel.color || v.rgb==0xB95928 ||
                   v.rgb==0xFF6A22 || v.rgb==0xFF6125 || v.rgb==0xDE723E)) v.rgb=paintColor(design);
            }
            if((v.tag>>16)!=Body) continue;
            float amount=saturate((std::abs(v.z)-1.86f)/.28f);
            float side=saturate((std::abs(v.x)-.65f)/.265f);
            float dx=.12f*side*side*amount*amount*std::copysign(1.f,v.z);
            float zx=-.24f*side*amount*amount/.265f*std::copysign(1.f,v.x*v.z);
            float zz=std::abs(v.z)<2.14f ? 1.f-.24f*side*side*amount/.28f : 1.f;
            v.z-=dx;
            V3 n=unit(V3{v.nx-zx*v.nz/zz,v.ny,v.nz/zz});
            v.nx=n.x;v.ny=n.y;v.nz=n.z;
        }
        bakeOcclusion(model.mesh);
        model.mesh.save(argv[1]);
        std::printf("%s | %zu vertices | %u exterior | %zu total triangles\n",spec(design).name,
                    model.mesh.vertices.size(),model.mesh.cabinFirst/3,model.mesh.indices.size()/3);
    } catch(const std::exception& e) {
        std::fprintf(stderr,"%s\n",e.what()); return 2;
    }
}
