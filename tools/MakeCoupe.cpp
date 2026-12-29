// Shared cabin and running gear, and the original Bruma S6 body. Dimensions in metres.
#include "Bodywork.hpp"
#include "Undertray.hpp"
#include "world/Mesh.hpp"
#include "BakeOcclusion.hpp"
#include "sim/Vehicle.hpp"
#include "Cockpit.hpp"
#include "render/Windscreen.hpp"
#include "MakeDriver.hpp"
#include <cstdio>
#include <exception>
#include <initializer_list>
#include <tuple>

using namespace autodromo;
namespace {
constexpr SurfaceStyle enamel{Paint,paintColor(Car::bruma),Body}, graphite{Carbon,0x24282C,Body};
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
        -.039f*std::pow(std::abs(t),18.f)+WheelPanels::shoulder(t,z);
}
float sideWidth(float z,float y) {
    float top=upper(1,z),t=(top-y)/(top-.136f);
    return width(z)+WheelPanels::roll(z,t,top-.136f)
           -.027f*bell((t-.68f)*5.f)*bell(z*1.6f)*saturate(t*12);
}
V3 flank(float s,float z,float t) {
    float y=std::lerp(upper(1,z),WheelPanels::skirt(z,.136f),t);
    return {s*sideWidth(z,y),y,z};
}
V3 canopy(float x,float z) {
    return windscreen::surface(x,z,Car::bruma);
}
V3 sideWindow(float side,float z,float v,Car model){
    V3 rail=canopy(side,z);
    float height=(model==Car::bruma?upper(.79f/width(z),z):waistHeight(model,.79f,z))
                -.011f-.019f*saturate((-z-.74f)*4);
    // The final greenhouse stretch is about the waist. Undo it here so
    // the seal follows the deck of the taller coupe after that operation.
    if(height>.76f) height=.76f+(height-.76f)/windscreen::stretch(model);
    V3 sill{side*.79f,height,z};
    return rail+(sill-rail)*v;
}
void windows(Builder& m,Car model) {
    // Round the buried forward corners away from the swept front tyres.
    auto station=[](float x,float t) {
        return std::lerp(-1.09f,1.54f,t)+.051f*square(x*x*x)*bell(t*36.f);
    };
    // The optical pass uses one contiguous range of indices. Keep uv.y in a
    // separate interval on the side windows to identify their ceramic border.
    m.patch(42,68,[&](float u,float v){
        float x=u*2-1;
        return canopy(x,station(x,v));
    },up,glazing);
    auto sideFirst=m.mesh.vertices.size();
    for(float side:{-1.f,1.f})
        m.patch(48,9,[&](float u,float v){return sideWindow(side,station(side,u),v,model);},axisX*side,glazing);
    for(size_t i=sideFirst;i<m.mesh.vertices.size();++i) m.mesh.vertices[i].v+=2.f;
    m.mesh.glassCount=U32(m.mesh.indices.size());
}
void wipers(Builder& m,Car car) {
    for(float side:{-1.f,1.f}) {
        auto part=side<0?WiperLeft:WiperRight;
        SurfaceStyle rubber{Matte,0x101318,part},arm{Carbon,0x272C32,part},bolt{Anodized,0x596068,part};
        V3 base=windscreen::pivot(side,car),normal=windscreen::axis(side,car);
        auto blade=[&](float t){return windscreen::blade(side,t,car);};
        auto joint=blade(.49f)+normal*.014f;
        m.tube(base-normal*.032f,base,.014f,graphite,12);
        m.tube(base-normal*.004f,base+normal*.006f,.010f,arm,12);
        m.tube(base+normal*.006f,base+normal*.008f,.006f,bolt,6);
        m.beam(base,joint,.014f,.008f,arm,normal);
        m.beam(base,joint*.29f+base*.71f,.019f,.011f,rubber,normal);
        m.tube(joint-normal*.011f,joint+normal*.006f,.008f,arm,10);
        for(float t:{.219f,.792f}) {
            auto hinge=blade(t)+normal*.006f;
            m.beam(hinge,joint,.010f,.005f,arm,normal);
            m.tube(hinge-normal*.005f,hinge+normal*.004f,.006f,arm,8);
        }
        for(int i=0;i<14;++i) {
            auto a=blade(i/14.f),b=blade((i+1)/14.f);
            m.beam(a,b,.011f,.008f,rubber,normal);
            m.beam(a+normal*.005f,b+normal*.005f,.008f,.003f,arm,normal);
        }
    }
}
void seals(Builder& m) {
    for(float z:{-.20f,.653f,1.429f}) {
        coachEdge(m,[&](float t) {
            float x=2*t-1;
            return canopy(x,z-(z>1?.16f*square(x):0))+up*.0045f;
        },30,.0094f,shadow);
    }
    for(float side:{-1.f,1.f})
        coachEdge(m,[&](float t){
            return canopy(side*.947f,-1.01f+2.44f*t)+up*.004f;
        },32,.007f,shadow);
    // Radio fin and a flexible base sitting flush on the roof panel.
    for(float side:{-1.f,1.f})
        m.patch(18,8,[&](float u,float v){
            float z=.373f+.218f*u;
            float lift=.087f*std::sin(pi*std::pow(u,1.71f));
            return canopy(0,z)+V3{side*(.022f-.018f*v)*std::sin(pi*u),.013f+v*lift,0};
        },side*axisX,graphite);
}
V3 fascia(float x,float v,bool seam=false) {
    constexpr float z=-2.23f;
    return V3{x*flank(1,z,1-v).x,std::lerp(.136f,upper(x,z),v),
              z-.071f*std::sin(v*pi)*(1-x*x)+.056f*bell(x*1.8f)*(1-v)*(seam?1-square(square(x*x)):1.f)};
}
V3 rear(float x,float t) {
    constexpr float z=2.16f;
    float y=std::lerp(.136f,upper(x,z),t);
    return V3{x*flank(1,z,1-t).x,y,z+.065f*std::sin(pi*t)*(1-x*x)};
}
constexpr PanelCorners corners{-2.23f,2.16f,.136f,
    [](float x,float z){return V3{x*width(z),upper(x,z),z};},
    flank,[](float x,float v,bool tail){return tail?rear(x,v):fascia(x,v,true);}};
void coachwork(Builder& m,SkinEdges& edges) {
    const WheelPanels panels{corners.nose,corners.tail,edges.rows};
    U32 deck=U32(m.mesh.vertices.size());
    edges.deck=m.mesh.indices.size();
    m.patch(edges.columns,panels.rows,[&](float u,float v){
        float x=u*2-1,z=panels.z(v);
        return corners.deck(x,z);
    },up,{Deck,enamel.color,Body});
    separateBonnet(m,edges.columns,panels.rows,11,enamel);
    panels.floor(m,.137f);
    for(float side:{-1.f,1.f}) {
        V3 out=side*axisX;
        U32 start=U32(m.mesh.vertices.size());
        (side<0?edges.left:edges.right)=m.mesh.indices.size();
        m.patch(panels.rows,edges.steps,[&](float u,float v){
            float z=panels.z(u);
            float t=corners.sideStation(z,v,WheelPanels::sample(z,v,upper(1,z),corners.sill));
            return corners.wall(side,z,t);
        },out,enamel);
        panels.normals(m,start,side,sideWidth);
        panels.side(m,side,deck,edges.columns,start,enamel,graphite);
        rockerRail(m,V3{side*.928f,.12f,-.89f},V3{side*.968f,.14f,.985f},.108f,.062f,graphite);
        rockerRail(m,V3{side*.964f,.157f,-.84f},V3{side*1.005f,.169f,.973f},.018f,.018f,enamel);
        panels.doorLine(m,side,deck,edges.columns,start,edges.steps);
        doorTrim(m,Car::bruma,side,[&](float z,float t){return flank(side,z,t);});
        auto intake=[&](float u,float v){
            float z=.561f+.346f*u+.044f*v;
            return flank(side,z,.908f-(.375f+.297f*u)*v)+out*.005f;
        };
        m.patch(12,7,intake,out,grille);
        for(float v:{0.f,1.f}) coachEdge(m,[&](float t){return intake(t,v);},10,.006f,graphite);
        for(float u:{0.f,1.f}) coachEdge(m,[&](float t){return intake(u,t);},8,.006f,graphite);
        for(int i=0;i<4;++i) {
            auto slat=[&](float u,float v) {
                float h=(i+1)*.183f+.03f*v;
                return intake(u,h)+out*(.018f*std::sin(pi*u)*v);
            };
            m.patch(10,1,slat,up,graphite);
            m.patch(10,1,[&](float u,float v){return slat(u,1)-up*.007f*v;},out,graphite);
        }
        // Dark intake blades on the rear haunches.
        for(int i=0;i<6;++i) {
            float z=1.23f+i*.07f;
            m.beam(V3{side*.685f*width(z),upper(.685f,z)+.007f,z},
                   V3{side*.853f*width(z),upper(.853f,z)+.003f,z},.038f,.015f,graphite);
        }
    }
}
void mirrorPod(Builder& m,float side) {
    auto first=m.mesh.vertices.size();
    // Hollow-section stalk with a broad foot at the door and a pivot
    // under the shell. The stalk tapers independently in plan and elevation.
    auto stem=[&](float t){return V3{side*(.753f+.273f*t),.765f+.081f*t+.013f*t*t,-.668f+.102f*t};};
    auto stalk=[&](float u,float v) {
        float a=side*tau*u;
        return stem(v)+V3{0,std::cos(a)*(.012f+.009f*std::exp(-4*v)),std::sin(a)*(.039f-.018f*v)};
    };
    m.patch(12,10,stalk,V3{0,0,0},graphite);
    m.patch(1,10,[&](float u,float v){return stalk(.015f*u+.011f,.049f+.854f*v)+up*.0012f;},up,{Rim,0x6A747C,Body});
    m.tube(stem(0),stem(.119f),.033f,shadow,16);
    m.tube(stem(.917f)-up*.012f,stem(.917f)+up*.022f,.024f,shadow,14);
    m.ring(stem(.917f)-up*.006f,up,.022f,.0035f,{Rim,0x737981,Body},16,5);
    // Angle the reflector inwards and taper the outboard corner. The dark
    // undercut and elastomer return are real geometry at the glass edge.
    V3 centre{side*1.032f,.894f,-.574f};
    auto outline=[&](float u,float r,float depth) {
        auto stretch=[](float q){return std::copysign(std::pow(std::abs(q),.67f),q);};
        float x=stretch(std::cos(tau*u)),y=stretch(std::sin(tau*u));
        float h=y*(1-.084f*side*x)+.106f*side*x;
        return centre+V3{.117f*r*x,.044f*r*h,depth+.027f*side*x*r};
    };
    auto cover=[&](float u,float v,float extra=0.f) {
        return outline(u,1.132f*std::sin(1.937f*v)+extra,.181f*v-.119f)+up*.011f*square(1-v);
    };
    m.patch(40,14,[&](float u,float v){return cover(u,v);},V3{0,0,0},enamel);
    m.patch(18,9,[&](float u,float v){return cover(.534f+.432f*u,.216f+.784f*v,.026f);},-up,graphite);
    m.patch(40,3,[&](float u,float v){return outline(u,.994f+.079f*v,.071f-.009f*v);},back,shadow);
    auto start=m.mesh.vertices.size();
    m.patch(40,5,[&](float u,float v){return outline(u,v,.08f-.01f*v*v);},back,{Mirror,0xB6C3D3,Body});
    // Preserve straight reflected lines on a noncircular outline. The
    // shader consumes polar UVs, continuous even across the angle seam.
    for(auto i=start;i<m.mesh.vertices.size();++i) {
        auto& v=m.mesh.vertices[i];
        if(v.v==0) continue;
        float x=(v.x-centre.x)/.117f,y=(v.y-centre.y)/.044f;
        v.u+=std::remainder(std::atan2(y,x)/tau-v.u,1.f);
        v.v=std::hypot(x,y);
    }
    coachEdge(m,[&](float u){return outline(u,1.011f,.069f);},40,.0034f,shadow);
    markIsland(m,first,DoorMirror);
}
void greenhouse(Builder& m,Car design) {
    // Glazed greenhouse, separate pillars and roof.
    auto first=m.mesh.vertices.size();
    seals(m);
    m.patch(24,18,[](float u,float v){
        return canopy(u*2-1,std::lerp(-.195f,.641f,v))+up*.016f;
    },up,graphite);
    m.patch(24,18,[](float u,float v){
        return canopy(u*2-1,std::lerp(-.195f,.641f,v))-up*.002f;
    },-up,leather);
    for(float side:{-1.f,1.f}) {
        bool panoramic=spec(design).electric();
        auto pillar=panoramic?SurfaceStyle{Rim,0x16282E,Body}:enamel;
        auto sideGlass=[&](float z,float v){return sideWindow(side,z,v,design);};
        m.patch(14,8,[&](float u,float v){
            float z=std::lerp(.52f+.23f*v,1.56f,u);
            return sideGlass(z,v)+axisX*side*.012f;
        },axisX*side,pillar);
        for(auto [from,to,count]:{std::tuple{-1.06f,-.18f,11},std::tuple{-.18f,.62f,10},std::tuple{.62f,1.50f,11}})
            coachEdge(m,[&](float t){return canopy(side,std::lerp(from,to,t));},count,.033f,
                      from<-.19f || from>.59f?pillar:graphite,10);
        coachEdge(m,[&](float t){return sideGlass(-1.06f+2.56f*t,.975f);},32,.019f,graphite,8);
        m.patch(36,2,[&](float u,float v){
            float z=-.78f+1.42f*u;
            auto p=sideGlass(z,.975f);
            return p+up*(.009f+.004f*v)-axisX*(side*(.004f+.049f*v));
        },up,shadow);
        if(panoramic)
            coachEdge(m,[&](float t){
                return canopy(side,-1.06f+2.56f*t)+V3{.028f*side,.016f,0};
            },32,.0048f,silver);
        m.tube(sideGlass(.517f,0),sideGlass(.625f,1),.036f,shadow,10);
        mirrorPod(m,side);
    }
    markIsland(m,first,SafetyCell);
}
void nose(Builder& m,SkinEdges& edges) {
    noseCarrier(m,[](float x,float v){return corners.cover(x,v);});
    auto cover=m.mesh.vertices.size();
    edges.nose=m.mesh.indices.size();
    m.patch(edges.columns,edges.steps,[&](float u,float v){return corners.cap(u*2-1,v);},-back,enamel);
    // Follow the bumper contours and leave a narrow painted return around
    // the centre inlet. All coordinates are on the same shell as the fascia.
    auto mouth=[&](float u,float v) {
        float t=2*u-1;
        float x=t*(.646f-.12f*v-.024f*square(t)*(1.f-v));
        return fascia(x,.033f+.087f*t*t+v*(.56f-.14f*t*t))-back*.009f;
    };
    m.patch(36,9,mouth,-back,grille);
    for(float t:{0.f,1.f}) coachEdge(m,[&](float u){return mouth(u,t);},32,.011f,graphite);
    for(int i=-4;i<=4;++i) {
        float u=.5f+i*.106f;
        m.beam(mouth(u,0)-back*.005f,mouth(u,1)-back*.008f,.011f,.019f,graphite);
    }
    auto splitter=[&](float u,float v) {
        float x=2*u-1;
        return V3{.909f*x,.112f+.028f*std::abs(x)+.014f*std::cos(x*7.f),
                  -2.38f+.164f*x*x+.328f*v};
    };
    frontLip(m,splitter,.028f,graphite,enamel,0);
    coachBadge(m,fascia(0,.776f)-back*.006f,-back+.397f*up,.163f);
    markIsland(m,cover,BumperCover);
    for(float s:{-1.f,1.f}) {
        auto vent=m.mesh.vertices.size();
        auto duct=[&](float u,float v) {
            float x=std::lerp(.683f-.119f*v,.968f-.052f*(1-v),u);
            return fascia(s*x,.075f-.046f*u+v*(.481f+.149f*u))-back*.0085f;
        };
        m.patch(12,10,duct,-back,shadow);
        for(int i=0;i<3;++i) {
            float v=.116f+i*.324f;
            coachEdge(m,[&](float t){return duct(t,v);},9,.01f,graphite);
        }
        markIsland(m,vent,BumperCover);
        auto lamps=m.mesh.vertices.size();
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
        markIsland(m,lamps,LampCluster);
        auto first=m.mesh.vertices.size();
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
        markIsland(m,first,Bonnet);
    }
}
void tailSection(Builder& m,SkinEdges& edges) {
    edges.tail=m.mesh.indices.size();
    m.patch(edges.columns,edges.steps,[&](float u,float v){return corners.cap(u*2-1,v,true);},back,enamel);
    m.patch(50,6,[&](float u,float v){
        float x=(u*2-1)*(.94f-.072f*(1-v));
        return rear(x,std::lerp(.501f+.071f*x*x,.851f-.012f*x*x,v))+back*.008f;
    },back,grille);
    auto strip=[&](float from,float to,float t,float radius,SurfaceStyle style){
        auto curve=[&](float u){
            float x=std::lerp(from,to,u);
            return rear(x,t+.009f*x*x)+back*(t>.9f?.013f:.02f);
        };
        int count=std::max(10,int(std::ceil(23*std::abs(to-from))));
        if(style.material==Carbon) coachEdge(m,curve,count,radius,style);
        else lightGuide(m,curve,count,radius,style,back);
    };
    strip(-.937f,.937f,.813f,.0145f,tail);
    strip(-.93f,.93f,.778f,.005f,stop);
    strip(-.235f,.235f,.966f,.008f,stop);
    for(float s:{-1.f,1.f}) {
        strip(s*.512f,s*.912f,.674f,.014f,tail);
        lightGuide(m,[&](float u){return rear(s*(.912f+.025f*u),.68f+.139f*u)+back*.021f;},6,.012f,tail,back);
        for (int i=0;i<8;++i) {
            float x=s*(.28f+.068f*i);
            m.beam(rear(x,.55f)+back*.02f,rear(x+.035f*s,.647f)+back*.02f,.02f,.008f,graphite);
        }
        auto swage=[&](float u,float v) {
            float x=.381f+.545f*u;
            return rear(s*x,.306f+.069f*v+.079f*u*u)+back*.011f;
        };
        m.patch(18,3,swage,back,graphite);
        lightGuide(m,[&](float u){return swage(.06f+.261f*u,.51f)+back*.006f;},7,.0071f,reverseLamp,back);
        lightGuide(m,[&](float u){return swage(.455f+.467f*u,.51f)+back*.006f;},9,.0085f,stop,back);
    }
    rearApron(m,Car::bruma,[&](float x,float t,float h){return rear(x,t)+h*back;});
    coachBadge(m,rear(0,.642f)+back*.016f,back+.137f*up,.16f);
    plate(m,V3{0,.421f,2.239f},true);
    strip(-.865f,.865f,.495f,.005f,graphite);
    // A shallow swan-neck wing and carbon endplates.
    auto wingStart=m.mesh.vertices.size();
    for(float s:{-1.f,1.f}) {
        m.beam(V3{s*.529f,.838f,1.782f},V3{s*.52f,1.031f,1.991f},.024f,.083f,graphite);
        m.beam(V3{s*.52f,1.031f,1.991f},V3{s*.52f,1.028f,2.081f},.023f,.043f,graphite);
        wingFence(m,s,false,enamel);
    }
    auto blade=[](float u,float v){
        float x=u*2-1;
        return V3{x*.956f,.995f+.019f*x*x+.041f*v-.017f*std::sin(pi*v),1.926f+.269f*v-.047f*x*x};
    };
    m.patch(44,9,blade,up,graphite);
    for(float t:{0.f,1.f}) coachEdge(m,[&](float u){return blade(u,t);},26,.011f,graphite);
    markIsland(m,wingStart,RearWing);
}

// Revolve a section in (axial distance, radius) about the half shaft.
// A common indexed ring at every station keeps the shoulder, bead and
// tread smooth under rotation, even after the tread is flattened.
struct Station {
    float depth,radius;
    U32 tint{};
    V2 point() const {return {depth,radius};}
};
void turnSection(Builder& m,V3 center,V3 axis,int sides,SurfaceStyle style,
                 std::initializer_list<Station> section) {
    U32 first=U32(m.mesh.vertices.size());
    auto points=section.begin();
    for(unsigned j=0;j<section.size();++j) {
        V2 p=points[j].point(),tangent{};
        if(j>0) tangent+=simd_normalize(p-points[j-1].point());
        if(j+1<section.size()) tangent+=simd_normalize(points[j+1].point()-p);
        tangent=simd_normalize(tangent);
        auto material=style;
        if(points[j].tint) material.color=points[j].tint;
        for(int k=0;k<sides;++k) {
            float a=tau*k/sides;
            V3 radial{0,std::cos(a),std::sin(a)};
            auto n=tangent.x*radial-tangent.y*axis;
            m.vertex(center+p.x*axis+p.y*radial,n,material);
            if(!j) continue;
            U32 i=first+k,next=first+(k+1)%sides;
            m.tri(i-sides,i,next);m.tri(i-sides,next,next-sides);
        }
        first+=sides;
    }
}
void caliper(Builder& m,V3 face,V3 axis,int wheel,Car model) {
    Part hub=Part(HubFrontLeft+wheel);
    SurfaceStyle enamelled{Brake,model==Car::arco?paintColor(model):model==Car::filo?0xF5B515u:0xD74516u,hub};
    SurfaceStyle steel{Anodized,0xA5ABB0,hub},dark{Rim,0x1D2227,hub};
    // The casting curves around the edge of the disc. Its inner return
    // clears the rotor and its front posts stay behind the spinning spokes.
    auto casing=[&](float u,float v,float d=0.f) {
        float s=2*u-1,a=.468f*s+.052f;
        float r=.117f+(wheel<2?0.f:-.004f)+.09f*v+.012f*(1-2*v)*square(s*s);
        float x=-.014f-.004f*s*s-.009f*square(square(2*v-1))+d;
        return face+x*axis+r*V3{0,std::sin(a),std::cos(a)};
    };
    m.patch(12,6,[&](float u,float v){return casing(u,v);},axis,enamelled);
    for(float s:{0.f,1.f}) {
        m.patch(12,1,[&](float u,float v){
            return casing(u,s,-v*(s==0?.004f:.035f));
        },back*(2*s-1),enamelled);
        m.patch(1,12,[&](float u,float v){
            auto p=casing(s,v);
            float depth=-.031f-.031f*saturate((v-.91667f)*12);
            return p+u*axis*(depth-simd_dot(p-face,axis));
        },up*(2*s-1),enamelled);
        auto q=casing(.225f+.55f*s,.489f);
        m.tube(q-axis*.002f,q+axis*.002f,.008f,dark,9);
        m.tube(q+axis*.002f,q+axis*.003f,.0045f,steel,6);
    }
    for(float t:{.23f,.768f})
        m.patch(8,2,[&](float u,float v){
            return casing(.13f+.74f*u,t+.052f*v,.0009f+.0018f*std::sin(pi*v));
        },axis,enamelled);
    for(int i=-1;i<=1;++i) {
        float u=.5f+i*.046f;
        m.beam(casing(u-.02f,.411f,.002f),casing(u+.02f,.594f,.002f),
               .0034f,.0018f,dark,axis);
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
        constexpr float r=Vehicle::radius;
        constexpr U32 groove=0x080A0D;
        // Recess four water channels into the tread and keep even the
        // highest lands exactly on the simulation's rolling radius.
        turnSection(m,center,axis,64,tire,{
            {-t+.009f,.255f},{-t-.002f,.271f},{-t-.006f,.297f},{-t-.004f,.319f},
            {-t+.001f,.331f},{-t+.009f,.34f},{-t+.021f,r},
            {-.093f,r},{-.088f,r-.005f,groove},{-.083f,r},{-.034f,r},{-.029f,r-.005f,groove},{-.024f,r},
            {.024f,r},{.029f,r-.005f,groove},{.034f,r},{.083f,r},{.088f,r-.005f,groove},{.093f,r},
            {t-.021f,r},{t-.009f,.34f},{t-.001f,.331f},{t+.004f,.319f},
            {t+.006f,.297f},{t+.002f,.271f},{t-.009f,.255f}});
        SurfaceStyle dark{Rim,0x252B30,part};
        m.tube(offset(-t+.007f),offset(-t+.009f),.258f,{Matte,0x0D1116,part},40);
        auto face=offset(t);
        turnSection(m,face,axis,56,dark,{{-.01f,.259f},{.009f,.264f},{.017f,.252f},
                                     {.012f,.241f},{-.005f,.237f},{.009f-2*t,.242f},{.009f-2*t,.258f}});
        turnSection(m,face,axis,56,cut,{{.008f,.264f},{.014f,.264f},{.018f,.258f},{.016f,.255f}});
        float rotor=i<2?.185f:.178f;
        m.tube(offset(t-.061f),offset(t-.035f),rotor,disk,52);
        turnSection(m,face,axis,48,cut,{{-.036f,rotor},{-.034f,rotor},{-.034f,rotor-.003f}});
        m.tube(offset(t-.036f),offset(t-.024f),.094f,dark,36);
        turnSection(m,face,axis,36,cut,{{-.024f,.091f},{-.022f,.089f},{-.024f,.087f}});
        m.tube(offset(t-.026f),offset(t+.036f),.066f,alloy,32);
        m.tube(offset(t+.035f),offset(t+.039f),.035f,cut,28);
        m.tube(offset(t+.039f),offset(t+.041f),.031f,{Matte,0x171B23,part},28);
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
        int spokes=model==Car::bruma?10:model==Car::cala?5:model==Car::arco?6:7;
        if(model==Car::cala) alloy.color=0xA2A6AF;
        if(model==Car::filo) alloy.color=0x545860;
        for(int j=0;j<spokes;++j) {
            float angle=j*tau/spokes;
            auto radial=[&](float a,float r0,float radius) {
                return offset(t+r0)+V3{0,std::cos(a),std::sin(a)}*radius;
            };
            // Sweep each forged spoke from inside the hub into the rim.
            // A narrow milled chamfer catches the light as the wheel spins.
            struct End {float radius,angle,depth,halfWidth;};
            auto spoke=[&](End a,End b,float camber,int steps) {
                auto at=[&](float u,float v,float sink) {
                    float radius=std::lerp(a.radius,b.radius,u);
                    float phase=angle+std::lerp(a.angle,b.angle,u);
                    float width=std::lerp(a.halfWidth,b.halfWidth,u);
                    float d=std::lerp(a.depth,b.depth,u)+4*camber*u*(1-u);
                    return radial(phase+v*width/radius,d-sink,radius);
                };
                m.patch(steps,1,[&](float u,float v){return at(u,.765f*(2*v-1),0);},axis,alloy);
                m.patch(steps,1,[&](float u,float v){return at(u,2*v-1,.019f);},-axis,dark);
                for(float sign:{-1.f,1.f}) {
                    V3 side=sign*V3{0,-std::sin(angle),std::cos(angle)};
                    m.patch(steps,1,[&](float u,float v){
                        return at(u,sign*(.765f+.235f*v),.003f*v);
                    },axis+side,sign>0?cut:alloy);
                    m.patch(steps,1,[&](float u,float v){
                        return at(u,sign,.003f+.016f*v);
                    },side,dark);
                }
                if(model==Car::cala)
                    m.patch(steps,2,[&](float u,float v){
                        return at(.16f+.82f*u,.32f*(2*v-1)*std::sin(pi*u),-.002f-.003f*std::sin(pi*v));
                    },axis,cut);
            };
            if(model!=Car::filo && (model!=Car::bruma || j%2==0)) {
                float a=angle+pi/spokes;
                auto at=[&](float d){return radial(a,d,.049f);};
                m.tube(at(.035f),at(.037f),.011f,dark,10);
                m.tube(at(.037f),at(.043f),.007f,cut,6);
                m.tube(at(.043f),at(.0436f),.0027f,dark,6);
            }
            if(model==Car::arco) {
                // Curved aero inserts with milled leading edges. Both
                // wheels on an axle sweep back at the top of the tyre.
                SurfaceStyle vane{Rim,0x253037,part},accent{Rim,paintColor(model),part};
                auto blade=[&](float u,float v,float lift=0.f) {
                    float a=angle-.261f+.382f*u*u+(.962f-.209f*u)*v;
                    float d=.031f-.015f*u*u+.009f*std::sin(pi*u)-.005f*v;
                    return radial(a,d+lift,.056f+.197f*u);
                };
                m.patch(8,6,[&](float u,float v){return blade(u,v);},axis,vane);
                for(float edge:{0.f,1.f})
                    m.patch(8,1,[&](float u,float v){return blade(u,edge,-.012f*v);},axis,vane);
                m.patch(8,2,[&](float u,float v){return blade(u,.066f+v*(.25f-.16f*u),.0021f);},axis,cut);
                m.patch(1,6,[&](float u,float v){return blade(.911f+.029f*u,.183f+.783f*v,.002f);},axis,accent);
            } else if(model==Car::cala) {
                spoke({.048f,.024f,.023f,.019f},{.25f,-.061f,.013f,.032f},.016f,6);
            } else if(model==Car::filo) {
                for(float sign:{-1.f,1.f})
                    spoke({.052f,.093f*sign,.024f,.0067f},
                          {.249f,.207f*sign+.043f,.013f,.0101f},.012f,5);
            } else {
                End elbow{.134f,-.049f,.033f,.013f};
                spoke({.05f,0,.018f,.014f},elbow,.003f,2);
                for(float spread:{.04f,-.149f})
                    spoke({.131f,-.049f,.0329f,.012f},{.248f,spread,.013f,.009f},.003f,3);
            }
        }
        if(model==Car::filo) {
            // Single centre lock with a recessed retaining collar.
            SurfaceStyle lock{Anodized,0xCCA458,part};
            m.tube(offset(t+.036f),offset(t+.038f),.062f,dark,24);
            m.tube(offset(t+.038f),offset(t+.039f),.052f,lock,12);
            turnSection(m,face,axis,24,dark,{{.039f,.044f},{.04f,.039f},{.04f,.031f}});
        }
        caliper(m,face,axis,i,model);
    }
}
// The baked ray samples resolve small contacts but can project sharp
// wedges onto the much coarser paint grid. Diffuse ambient visibility
// over one ring of that same panel only. Normal and distance weights
// protect narrow creases, returns and seams between independent parts.
void softenPanelOcclusion(Mesh& mesh) {
    std::vector<V2> sums(mesh.vertices.size(),V2{0,0});
    auto& vertices=mesh.vertices;
    for(U32 j=0;j<mesh.cabinFirst;j+=3) {
        U32 tag=vertices[mesh.indices[j]].tag;
        if((tag>>16)!=Body || ((tag&65535)!=Paint && (tag&65535)!=Deck)) continue;
        for(int k=0;k<3;++k) {
            U32 a=mesh.indices[j+k],b=mesh.indices[j+(k+1)%3];
            auto& p=vertices[a];
            auto& q=vertices[b];
            float cohesion=saturate(8.f*(simd_dot(p.normal(),q.normal())-.875f));
            float weight=cohesion/(1+simd_distance_squared(p.position(),q.position())/square(.035f));
            sums[a]+=weight*V2{float(q.rgb>>24),1};
            sums[b]+=weight*V2{float(p.rgb>>24),1};
        }
    }
    for(U32 i=0;i<vertices.size();++i) if(sums[i].y>0) {
        auto& color=vertices[i].rgb;
        float mean=(sums[i].x+3.f*(color>>24))/(sums[i].y+3);
        float shift=std::clamp(mean-float(color>>24),-64.f,64.f);
        color=(color&0xffffffu)|(U32(std::round(float(color>>24)+shift))<<24);
    }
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
        windows(model,design);
        if(design==Car::bruma) {
            SkinEdges edges{56,154,14};
            coachwork(model,edges);
            greenhouse(model,design);
            nose(model,edges);
            tailSection(model,edges);
            edges.fair(model);
            for(float s:{-1.f,1.f}) for(float x:{.528f,.692f})
                tailpipe(model,design,V3{s*x,.251f,2.269f},.073f,.041f);
        } else {
            // Raise the Cala's greenhouse from its belt line. The wheel hubs,
            // instrument panel and articulated driver keep their own frames.
            greenhouse(model,design);
            if(design==Car::cala) for(auto& v:model.mesh.vertices) {
                if(v.y>.76f) {
                    v.y=.76f+(v.y-.76f)*1.205f;
                    auto n=unit(V3{v.nx,v.ny/1.205f,v.nz});
                    v.nx=n.x;v.ny=n.y;v.nz=n.z;
                }
            }
            buildSkin(model,design);
        }
        addUndertray(model,design);
        wipers(model,design);
        wheels(model,design);
        model.mesh.cabinFirst=U32(model.mesh.indices.size());
        buildCockpit(model,design);
        makeDriver(model);
        // Round off the fascia returns. Use the inverse transpose of the bend for normals.
        for(auto& v:model.mesh.vertices) {
            if(design!=Car::bruma) {
                auto mat=v.tag&65535;
                if((mat==Paint || mat==Seat) && (v.rgb==enamel.color || v.rgb==0xB95928 ||
                   v.rgb==0xFF6A22 || v.rgb==0xFF6125 || v.rgb==0xDE723E)) v.rgb=paintColor(design);
            }
            if((v.tag>>16)!=Body) continue;
            float t=saturate((std::abs(v.z)-1.804f)/.407f);
            float amount=t*t*(3-2*t);
            float side=saturate((std::abs(v.x)-.672f)/.342f);
            float dx=.146f*side*side*amount*std::copysign(1.f,v.z);
            float zx=side<1?-.292f*side*amount/.342f*std::copysign(1.f,v.x*v.z):0.f;
            float zz=1.f-.146f*side*side*6*t*(1-t)/.407f;
            v.z-=dx;
            V3 n=unit(V3{v.nx-zx*v.nz/zz,v.ny,v.nz/zz});
            v.nx=n.x;v.ny=n.y;v.nz=n.z;
        }
        bakeOcclusion(model.mesh);
        softenPanelOcclusion(model.mesh);
        model.mesh.save(argv[1]);
        std::printf("%s | %zu vertices | %u exterior | %zu total triangles\n",spec(design).name,
                    model.mesh.vertices.size(),model.mesh.cabinFirst/3,model.mesh.indices.size()/3);
    } catch(const std::exception& e) {
        std::fprintf(stderr,"%s\n",e.what()); return 2;
    }
}
