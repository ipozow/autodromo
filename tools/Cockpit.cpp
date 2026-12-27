// Original touring-car interior. All trim, seams and switchgear are
// tessellated by the offline mesh builder in metres.
#include "Cockpit.hpp"
#include "Bodywork.hpp"
#include "render/DriverRig.hpp"
#include "render/Windscreen.hpp"

namespace autodromo {
namespace {
constexpr V3 up{0,1,0},back{0,0,1},axisX{1,0,0};
constexpr SurfaceStyle leather{Cockpit,0x272B31,Body},graphite{Carbon,0x24282C,Body};
constexpr SurfaceStyle silver{Polished,0xCDCFD1,Body},shadow{Matte,0x101318,Body};
float bell(float x){return std::exp(-x*x);}
constexpr SurfaceStyle suede{Suede,0x30353C,Body},jet{Suede,0x191E24,Body};
constexpr SurfaceStyle hide{Nappa,0x232831,Body},satin{Anodized,0x929DA3,Body};
constexpr SurfaceStyle polymer{Cockpit,0x232831,Body};
constexpr SurfaceStyle smoke{Anodized,0x4A5460,Body},steel{Anodized,0xC5CAC6,Body};
constexpr SurfaceStyle ivory{Braid,0xDDDACC,Body},ink{Cockpit,0x12161B,Body};
constexpr SurfaceStyle vermilion{Anodized,0xEB481C,Body};

// A small local frame keeps bezels, scales and fasteners on the same
// tooling surface, including the two tilted displays and rotating wheel.
struct Panel {
    V3 p,x,y,z;
    Part part;
    SurfaceStyle finish(SurfaceStyle material) const {material.part=part;return material;}
    V3 operator()(float u,float v,float depth=0.f) const {return p+x*u+y*v+z*depth;}
    Panel at(float u,float v,float depth=0.f) const {return {(*this)(u,v,depth),x,y,z,part};}
    Panel turn(float a) const {
        float c=std::cos(a),s=std::sin(a);
        return {p,c*x+s*y,c*y-s*x,z,part};
    }
};
Panel facing(V3 origin,V3 normal,Part part=Body) {
    auto z=unit(normal),x=unit(simd_cross(up,z),axisX);
    return {origin,x,simd_cross(z,x),z,part};
}
// Rounded rectangle with a recessed return and an independent bevel.
// Width and height here are half-extents. The front is flush with p.
void bezel(Builder& m,Panel frame,float width,float height,float radius,float depth,float bevel,
           SurfaceStyle surface,SurfaceStyle rim) {
    surface=frame.finish(surface);
    rim=frame.finish(rim);
    constexpr int quarter=5;
    U32 center=m.vertex(frame.p,frame.z,surface);
    U32 rear=m.vertex(frame.p-frame.z*depth,-frame.z,surface);
    for(int j=0;j<=quarter*4;++j) {
        int corner=(j/quarter)%4;
        float a=(corner+float(j%quarter)/(quarter-1))*(pi*.5f);
        V3 out=frame.x*std::cos(a)+frame.y*std::sin(a);
        V3 c=frame((corner==0 || corner==3?1.f:-1.f)*(width-radius),
                   (corner<2?1.f:-1.f)*(height-radius));
        V3 front=c+out*(radius-bevel),shoulder=c+out*radius-frame.z*bevel;
        V3 end=c+out*radius-frame.z*depth;
        U32 i=m.vertex(front,frame.z,surface);
        m.vertex(front,unit(frame.z+.46f*out),rim);
        m.vertex(shoulder,unit(.46f*frame.z+out),rim);
        m.vertex(shoulder,out,surface);
        m.vertex(end,out,surface);
        m.vertex(end,-frame.z,surface);
        if(j==0) continue;
        m.tri(center,i-6,i);m.tri(rear,i+5,i-1);
        for(U32 k:{i+1,i+3}) {m.tri(k-6,k-5,k);m.tri(k,k-5,k+1);}
    }
}
void socket(Builder& m,Panel f,float radius) {
    m.tube(f.p-f.z*.0004f,f.p+f.z*radius*.34f,radius,f.finish(satin),10);
    m.tube(f.p+f.z*radius*.34f,f.p+f.z*radius*.395f,radius*.548f,f.finish(shadow),6);
}
void line(Builder& m,Panel f,float x0,float y0,float x1,float y1,float width,SurfaceStyle finish) {
    auto p=f(x0,y0),q=f(x1,y1),n=unit(simd_cross(f.z,q-p))*(width*.5f);
    m.quad(p+n,p-n,q-n,q+n,f.finish(finish),f.z);
}
void emblem(Builder& m,Panel f,float size,SurfaceStyle material,SurfaceStyle accent) {
    for(int i=-1;i<=1;++i)
        m.beam(f((.42f*i-.19f)*size,-.5f*size),f((.42f*i+.19f)*size,.5f*size),
               .233f*size,.084f*size,f.finish(i==1?accent:material),f.z);
}
void dial(Builder& m,Panel f,float r,float angle,SurfaceStyle accent,int divisions) {
    // A separate black recess keeps the bright machined lip off the panel.
    auto material=[&](SurfaceStyle style){return f.finish(style);};
    m.tube(f.p-r*.14f*f.z,f.p+r*.12f*f.z,1.12f*r,material(ink),28);
    m.tube(f.p,f.p+.68f*r*f.z,r,material(smoke),28);
    for(int j=0;j<20;++j) {
        V3 dir=f.x*std::cos(j*tau/20)+f.y*std::sin(j*tau/20);
        auto a=f.p+r*dir;
        m.tube(a,a+f.z*r*.577f,r*.054f,material(j%2?satin:shadow),4,false);
    }
    auto top=f.at(0,0,r*.71f).turn(angle);
    m.tube(top.p-r*.055f*f.z,top.p,r*.965f,material(polymer),24);
    m.ring(top.p,f.z,r*.911f,r*.064f,material(silver),28,5);
    for(int i=-divisions;i<=divisions;++i) {
        float a=2.32f*i/divisions;
        bool major=i%2==0;
        line(m,f.at(0,0,.0005f).turn(a),0,1.18f*r,0,(major?1.425f:1.31f)*r,
             (major?.085f:.046f)*r,i==divisions?accent:ivory);
    }
    auto ridge=top.at(0,0,r*.164f);
    bezel(m,ridge,r*.268f,r*.719f,r*.129f,r*.202f,r*.061f,smoke,satin);
    line(m,ridge.at(0,0,.00036f),0,r*.055f,0,r*.65f,.13f*r,accent);
}
void key(Builder& m,Panel f,SurfaceStyle face,bool upper,float side) {
    constexpr float radius=.0106f;
    m.tube(f.p-.0017f*f.z,f.p+.0021f*f.z,radius*1.21f,f.finish(ink),18);
    m.ring(f.p+.00215f*f.z,f.z,radius*1.034f,.00108f,f.finish(smoke),20,5);
    m.tube(f.p+.0019f*f.z,f.p+.0058f*f.z,radius*.881f,f.finish(face),18);
    auto glyph=f.at(0,0,.0061f);
    if(upper) {
        line(m,glyph,-.0044f,0,.0044f,0,.0016f,ink);
        if(side>0) line(m,glyph,0,-.0044f,0,.0044f,.0016f,ink);
    } else {
        for(float sign:{-1.f,1.f})
            line(m,glyph,-side*.0022f,.004f*sign,side*.0022f,0,.0016f,ivory);
    }
}
void paddle(Builder& m,float s) {
    const Panel frame=facing(pilot::wheel,pilot::column());
    auto blade=[&](float u,float v) {
        float t=v*2-1;
        float r=.139f-.022f*t*t+(.031f+.009f*t*t)*(u-.5f);
        return frame(s*r,.087f*t,-.068f+.011f*u+.008f*t*t);
    };
    m.beam(frame(s*.032f,0,-.079f),blade(.38f,.5f),.024f,.016f,smoke,frame.z);
    m.patch(5,16,blade,frame.z,graphite);
    m.patch(2,16,[&](float u,float v){return blade(.811f+.189f*u,v)+frame.z*.0012f;},frame.z,satin);
    for(float t:{0.f,1.f}) {
        m.patch(1,16,[&](float u,float v){return blade(t,v)-frame.z*.0036f*u;},frame.x*s*(2*t-1),smoke);
    }
    auto f=facing(blade(.418f,.89f)+.001f*frame.z,frame.z-.31f*s*frame.x);
    line(m,f,-.0066f,0,.0066f,0,.0026f,ivory);
    if(s>0) line(m,f,0,-.0066f,0,.0066f,.0026f,ivory);
    for(float y:{.19f,.809f}) socket(m,facing(blade(.524f,y),frame.z),.0023f);
}
void steeringRim(Builder& m,Panel f,SurfaceStyle accent) {
    auto rim=[&](float a,float b,float lift=0.f) {
        auto radial=f.x*std::cos(a)+f.y*std::sin(a);
        float t=std::sin(a);
        auto section=pilot::rimSection(t);
        float fingerGroove=.0016f*bell(t*2.83f)*square(std::min(0.f,std::sin(b)))*std::cos(45*a);
        return f.p+radial*(section.center+(section.radial+lift)*std::cos(b))
            +f.z*(section.axial+fingerGroove+lift)*std::sin(b);
    };
    // The wrap follows both arcs in metres. Close the perforation pattern
    // on an even row so the stagger agrees at the outside of the rim.
    constexpr V2 section=V2{199.f,26.f}/float(HidePeriodsPerMeter);
    constexpr V2 grip=V2{36.f,26.f}/float(HidePeriodsPerMeter);
    // The seam is narrower than the regular grid. Add six rows around
    // the two rolled edges and keep the UVs proportional to arc length.
    auto angle=[](float v) {
        constexpr float angles[]={.5f*pi,1.762f,1.86f,1.93f,1.985f,2.04f,2.11f,2.162f,.7f*pi};
        float row=v*26.f;
        if(row<=5) return row*pi*.1f;
        if(row>=13) return (row-6)*pi*.1f;
        unsigned i=unsigned(row)-5;
        return std::lerp(angles[i],angles[i+1],row-float(i+5));
    };
    auto skin=[&](float start,float span,float lift,int cols,SurfaceStyle mat,V2 tile) {
        auto first=m.mesh.vertices.size();
        m.patch(cols,26,[&](float u,float v){
            float b=angle(v),d=b-1.985f;
            float lip=.00022f*bell((std::abs(d)-.083f)/.061f);
            float valley=.00047f*bell(d/.044f);
            return rim(start+span*u,b,lift+lip-valley);
        },V3{0,0,0},f.finish(mat),tile);
        for(auto i=first;i<m.mesh.vertices.size();++i) {
            auto& p=m.mesh.vertices[i];
            p.v=angle(p.v/tile.y)*(tile.y/tau);
        }
    };
    skin(0,tau,0,128,suede,section);
    auto wrap=[&](float a,float span,float lift,int rows,SurfaceStyle material) {
        if(material.material==Nappa) skin(a-.5f*span,span,lift,rows,material,grip);
        else m.patch(rows,20,[&](float u,float v){return rim(a+span*(u-.5f),tau*v,lift);},
                     V3{0,0,0},f.finish(material));
    };
    wrap(.5f*pi,.117f,.0012f,5,accent);
    for(float s:{-1.f,1.f}) {
        wrap(.5f*pi+.065f*s,.012f,.00127f,1,ivory);
        float base=s>0?0.f:pi;
        wrap(base,1.154f,.00094f,25,hide);
        for(float sign:{-1.f,1.f}) {
            wrap(base+.576f*sign,.022f,.00151f,1,ink);
            wrap(base+.55f*sign,.011f,.00173f,1,smoke);
        }
    }
    // Sew through both rolled edges. Each loop pierces the hide at its
    // ends and passes over or under the other cord in the channel.
    auto cord=[&](float angle0,float first,float last,float width,float arch,SurfaceStyle color) {
        U32 id=U32(m.mesh.vertices.size());
        auto at=[&](float t,float height) {
            float a=angle0+.0435f*t;
            float wrapLift=std::abs(std::sin(a))<.545f?.00094f:0.f;
            return rim(a,std::lerp(first,last,t),height+wrapLift);
        };
        for(float t:{0.f,.133f,.5f,.867f,1.f}) {
            bool buried=t==0 || t==1;
            float h=buried?-.0006f:(t==.5f?arch:.00028f);
            auto p=at(t,h);
            auto normal=unit(at(t,h+.001f)-p);
            auto side=unit(simd_cross(normal,at(t+.01f,h)-at(t-.01f,h)));
            float w=buried?width*.51f:width;
            m.vertex(p-side*w,unit(normal*.29f-side),color);
            m.vertex(p+normal*(.71f*w),normal,color);
            m.vertex(p+side*w,unit(normal*.29f+side),color);
            if(t==0) continue;
            for(U32 k=id;k<id+2;++k) {
                m.tri(k,k+3,k+4);
                m.tri(k,k+4,k+1);
            }
            id+=3;
        }
    };
    for(int i=0;i<122;++i) {
        float center=tau*i/122;
        if(std::abs(center-pi*.5f)<.09f) continue;
        float a=center-.02175f;
        cord(a,1.84f,2.13f,.00055f,.00087f,f.finish(accent));
        cord(a,2.13f,1.84f,.000425f,.00014f,f.finish(ivory));
    }
}
void wheel(Builder& m,Car model) {
    auto f=facing(pilot::wheel,pilot::column(),Steering);
    auto carbon=f.finish(graphite),black=f.finish(ink);
    auto accent=SurfaceStyle{Braid,paintColor(model),Steering};
    // Telescoping column and the wide flange of the quick release.
    m.tube(f(0,0,-.199f),f(0,0,-.061f),.048f,jet,36);
    m.tube(f(0,0,-.072f),f(0,0,-.045f),.044f,smoke,36);
    m.tube(f(0,0,-.051f),f(0,0,-.032f),.043f,carbon,32);
    for(int i=0;i<3;++i)
        m.ring(f(0,0,-.073f-.017f*i),f.z,.047f,.0048f,hide,32,5);
    steeringRim(m,f,accent);
    for(float s:{-1.f,1.f}) {
        // Each front skin wraps around a structural lower spoke and a
        // gently curved shelf that carries the two pushbuttons and encoder.
        auto arm=[&](float u,float v) {
            float y=.032f+.117f*u;
            float x=.026f+.026f*u+.006f*std::sin(pi*u);
            return f(s*(x+(.026f-.013f*u)*(2*v-1)),-y,.015f-.013f*u);
        };
        m.patch(12,4,arm,f.z,carbon);
        auto bridge=[&](float u,float v){
            float x=.021f+.14f*u;
            float h=.029f+.014f*std::sin(pi*u);
            return f(s*x,h*(2*v-1)-.009f*u,.016f-.005f*square(2*v-1)-.014f*std::pow(u,8.f));
        };
        m.patch(20,8,bridge,f.z,carbon);
        for(float t:{0.f,1.f}) {
            V3 dir=s*f.x*(2*t-1);
            m.patch(12,2,[&](float u,float v){return arm(u,t)-v*f.z*.017f;},dir,f.finish(smoke));
            m.patch(20,2,[&](float u,float v){return bridge(u,t)-v*f.z*.023f;},f.y*(2*t-1),black);
            m.patch(20,1,[&](float u,float v){
                float edge=t+(1-2*t)*(.026f+.033f*v);
                return bridge(u,edge)+f.z*.00082f;
            },f.z,t==1?f.finish(satin):accent);
        }
        m.patch(12,1,[&](float u,float v){
            return arm(u,.82f+.124f*v)+f.z*.00064f;
        },f.z,f.finish(satin));
        for(float y:{.0135f,-.0173f})
            key(m,f.at(.0726f*s,y,.016f),y<0?smoke:s<0?vermilion:steel,y>0,s);
        dial(m,f.at(.111f*s,-.0054f,.016f),.0145f,-s*.47f,accent,6);
        socket(m,f.at(.093f*s,-.032f,.0136f),.0028f);
        if(!spec(model).electric()) paddle(m,s);
    }
    // Turned hub, anodised fasteners and an inset enamel badge.
    m.tube(f(0,0,-.042f),f(0,0,.0185f),.0525f,carbon,48);
    m.ring(f(0,0,.018f),f.z,.0514f,.0021f,f.finish(smoke),48,6);
    m.tube(f(0,0,.018f),f(0,0,.021f),.0471f,f.finish(polymer),48);
    m.ring(f(0,0,.021f),f.z,.0473f,.0012f,f.finish(satin),44,5);
    m.tube(f(0,0,.021f),f(0,0,.0248f),.0322f,black,44);
    m.ring(f(0,0,.024f),f.z,.0305f,.0017f,f.finish(steel),44,6);
    m.ring(f(0,0,.025f),f.z,.0268f,.00091f,accent,44,4);
    emblem(m,f.at(0,0,.0266f),.026f,steel,accent);
    for(int i=0;i<6;++i) {
        float a=tau*(i+.5f)/6;
        socket(m,f.at(std::cos(a)*.039f,std::sin(a)*.039f,.021f),.0036f);
    }
}
void instruments(Builder& m,SurfaceStyle accent) {
    // Recess the emissive instrument plane beneath a flocked hood. Its UV
    // origin is at the lower left, opposite to the auxiliary lap display.
    auto f=facing(V3{pilot::wheel.x,.81f,-.232f},back);
    bezel(m,f.at(0,0,-.011f),.177f,.082f,.027f,.105f,.006f,jet,graphite);
    bezel(m,f.at(0,0,-.004f),.166f,.074f,.021f,.011f,.0026f,graphite,smoke);
    bezel(m,f.at(0,0,-.001f),.153f,.067f,.009f,.006f,.0014f,ink,satin);
    m.quad(f(-.146f,-.062f),f(.146f,-.062f),f(.146f,.062f),f(-.146f,.062f),{Screen,0x102029,Body},back);
    for(float side:{-1.f,1.f}) for(float y:{-.051f,.051f})
        socket(m,f.at(.159f*side,y,-.004f),.0031f);
    auto hood=[](float u,float v) {
        float t=2*u-1;
        return V3{pilot::wheel.x+.188f*t,.913f-.065f*square(square(t)*t)-.068f*v*v,
                  -.198f-.241f*v+.018f*t*t};
    };
    m.patch(44,11,hood,up,jet);
    m.patch(44,3,[&](float u,float v){return hood(u,0)-up*.024f*v-back*.005f*v*v;},back,suede);
    m.patch(44,1,[&](float u,float v){return hood(u,0)-up*(.018f+.006f*v);},back,graphite);
    m.patch(44,1,[&](float u,float v){return hood(u,0)-up*(.016f+.0017f*v);},back,accent);
    for(float s:{0.f,1.f}) {
        m.patch(13,6,[&](float u,float v) {
            auto a=hood(s,u);
            return a+V3{(2*s-1)*.009f*v,-.105f*v,-.046f*v};
        },axisX*(2*s-1),jet);
    }
    for(int i=0;i<48;++i)
        m.tube(hood(i/48.f,.062f),hood((i+.6f)/48,.062f),.00077f,smoke,4,false);
}
// A moulded plug, cable and grommet span the gap between the inclined
// timing unit and the padded dashboard. Terminate both ends axially.
void harness(Builder& m,Panel f,V3 anchor,V3 n) {
    auto plug=f.at(.125f,-.046f,-.02f);
    V3 a=plug.p+plug.x*.032f,b=a+.059f*plug.x,c=anchor+.064f*n;
    m.tube(plug.p,a,.0074f,ink,12);
    m.tube(plug.p,a-plug.x*.014f,.009f,smoke,12);
    for(float t:{.003f,.008f,.013f}) m.ring(a-t*plug.x,plug.x,.0072f,.0014f,jet,12,4);
    m.tube(anchor-n*.004f,anchor+n*.004f,.010f,ink,16);
    // Sink the outer bead into the crown even at the steeper edge.
    m.ring(anchor-n*.0005f,n,.0102f,.0022f,leather,18,6);
    m.ring(anchor+n*.004f,n,.0058f,.0012f,smoke,16,5);
    m.patch(9,14,[&](float u,float v) {
        float s=1-v;
        V3 p=a*(s*s*s)+b*(3*v*s*s)+c*(3*v*v*s)+anchor*(v*v*v);
        V3 tangent=unit((b-a)*(s*s)+(c-b)*(2*v*s)+(anchor-c)*(v*v));
        V3 x=unit(simd_cross(up,tangent)),y=simd_cross(tangent,x);
        return p+.0038f*(x*std::cos(tau*u)+y*std::sin(tau*u));
    },V3{},leather);
}
void timer(Builder& m,SurfaceStyle accent,auto brow) {
    auto f=facing(V3{.036f,.871f,-.245f},V3{-.53f,.226f,1});
    // Two triangulated supports hold the canted time display clear of
    // the padded brow. Its glass, gasket and housing use distinct planes.
    for(float s:{-1.f,1.f}) {
        auto hinge=f(.056f*s,-.055f,-.026f);
        m.beam(hinge,hinge-up*.015f-back*.088f,.023f,.016f,graphite);
        m.beam(hinge,V3{.042f+.012f*s,.785f,-.336f},.018f,.012f,smoke);
        m.tube(hinge-f.x*.018f,hinge+f.x*.018f,.009f,smoke,12);
    }
    bezel(m,f.at(0,0,-.006f),.131f,.072f,.016f,.029f,.004f,graphite,smoke);
    bezel(m,f.at(0,0,-.003f),.128f,.068f,.012f,.007f,.0023f,ink,satin);
    bezel(m,f.at(0,0,-.0009f),.114f,.060f,.0054f,.004f,.0011f,jet,smoke);
    // Bend the top lip down over the corners. Preserve the full flag
    // area and taper the returns before reaching the tactile buttons.
    for(float s:{-1.f,1.f}) {
        auto hood=[&](float u,float edge,float depth) {
            float k=u*8,a=saturate((k-1)*.25f)*(.5f*pi);
            float drop=saturate((k-5)/3),r=.004f+.006f*edge;
            float x=.119f*saturate(k)+r*std::sin(a);
            return f(s*x,.063f+r*std::cos(a)-.022f*drop,-.008f+(.022f-.011f*drop*drop)*depth);
        };
        m.patch(8,2,[&](float u,float v){return hood(u,v,1)+f.z*(.001f*std::sin(pi*v));},f.z,jet);
        m.patch(8,1,[&](float u,float v){return hood(u,1,v);},s*f.x+f.y,graphite);
        m.patch(8,1,[&](float u,float v){return hood(u,0,v);},-s*f.x-f.y,ink);
        m.patch(1,1,[&](float u,float v){return hood(1,u,v);},-f.y,ink);
        for(float y:{-.053f,.053f}) socket(m,f.at(.1195f*s,y,-.003f),.0032f);
        line(m,f.at(0,0,-.0024f),s*.121f,.029f,s*.121f,.041f,.0026f,accent);
    }
    for(int i=0;i<3;++i) {
        auto pad=f.at(.1208f,-.022f+.017f*i,.0013f);
        bezel(m,pad,.0042f,.0057f,.0024f,.005f,.001f,hide,smoke);
        for(int j=0;j<=i;++j) {
            float y=.0024f*(j-i*.5f);
            line(m,pad.at(0,0,.0003f),-.0024f,y,.0024f,y,.00095f,satin);
        }
    }
    V3 tx=brow(.686f,.784f)-brow(.666f,.784f);
    V3 ty=brow(.676f,.794f)-brow(.676f,.774f);
    harness(m,f,brow(.676f,.784f),unit(simd_cross(ty,tx)));
    m.quad(f(-.111f,.057f),f(.111f,.057f),f(.111f,-.057f),f(-.111f,-.057f),{LapDisplay,0xFFFFFF,Body},f.z);
}
void vent(Builder& m,float x,SurfaceStyle accent) {
    float height=std::abs(x)<.24f?.716f:.71f;
    auto f=facing(V3{x,height,-.277f+.082f*square(x/.762f)},V3{-.443f*(x-pilot::wheel.x),.23f,1});
    auto dir=[&](float a){return f.x*std::cos(a)+f.y*std::sin(a);};
    // Taper the duct behind the dash to clear the switch panel. Model
    // the visible arcs of the three lips and share their contact radii.
    auto roll=[&](float radius,float depth,float thickness,float start,float end,int steps,SurfaceStyle style) {
        m.patch(36,steps,[&](float u,float v) {
            float a=std::lerp(start,end,v)*pi;
            return f.p+dir(tau*u)*(radius+thickness*std::cos(a))+f.z*(depth+thickness*std::sin(a));
        },V3{},style);
    };
    m.patch(36,1,[&](float u,float v) {
        return f.p+dir(tau*u)*std::lerp(.033f,.0585f,v)+f.z*std::lerp(-.091f,-.00733f,v);
    },V3{},graphite);
    roll(.056f,-.003f,.005f,-1.f/3,1,5,jet);
    roll(.054f,.001f,.0024f,0,4.f/3,4,satin);
    roll(.051f,-.001f,.00145f,0,1,3,ink);
    m.patch(36,1,[&](float u,float v) {
        return f.p+dir(tau*u)*std::lerp(.047f,.04955f,v)+f.z*std::lerp(-.012f,-.001f,v);
    },f.z,smoke);
    auto hub=m.vertex(f(0,0,-.012f),f.z,ink);
    for(int i=0;i<=36;++i) {
        auto edge=m.vertex(f(0,0,-.012f)+.047f*dir(tau*i/36),f.z,ink);
        if(i) m.tri(hub,edge-1,edge);
    }
    // Curved turbine vanes terminate in a satin lip. Each leaves a gap
    // down into the black barrel behind the central adjuster.
    for(int i=0;i<10;++i) {
        auto vane=[&](float u,float v) {
            float a=tau*i/10+.427f*u+.281f*v;
            return f.p+dir(a)*(.011f+.039f*u)+f.z*(-.011f+.012f*v-.004f*u);
        };
        m.patch(5,2,vane,f.z,leather);
        // The forward edge rolls over the vane instead of terminating
        // in a straight, detached strip on the outer half of the arc.
        m.patch(5,2,[&](float u,float v) {
            auto p=vane(u,1);
            V3 across=unit(simd_cross(f.z,p-f.p));
            return p+.0019f*v*across+.0009f*std::sin(v*pi)*f.z;
        },f.z,smoke);
    }
    m.tube(f(0,0,-.014f),f(0,0,.005f),.014f,smoke,18);
    m.ring(f(0,0,.005f),f.z,.0133f,.0013f,satin,22,5);
    bezel(m,f.at(0,0,.011f),.019f,.0041f,.0038f,.009f,.0012f,hide,satin);
    line(m,f.at(0,0,.0114f),-.009f,0,.009f,0,.0016f,accent);
    for(float s:{-1.f,1.f}) for(float dx:{.0115f,.014f})
        line(m,f.at(dx*s,0,.0114f),0,-.0023f,0,.0023f,.0011f,smoke);
}
// Arco uses a continuous horizontal register. Each half has its own
// vane pack and sliding thumb tab. The thin centre rail ties both halves
// together without changing the locations of the instruments above it.
void slotVent(Builder& m,SurfaceStyle accent) {
    auto f=facing(V3{.059f,.718f,-.268f},V3{-.162f,.23f,1});
    constexpr float span=.103f;
    bezel(m,f.at(0,0,-.018f),.149f,.046f,.045f,.082f,.003f,ink,jet);
    // Sweep the barrel, return and lip round the two semicircular ends.
    auto rim=[&](float r0,float z0,float r1,float z1,SurfaceStyle style) {
        for(float side:{-1.f,1.f}) {
            m.patch(16,1,[&](float u,float v) {
                float a=pi*(u-.5f),r=std::lerp(r0,r1,v);
                return f(side*(span+r*std::cos(a)),r*std::sin(a),std::lerp(z0,z1,v));
            },f.z,style);
            m.patch(1,1,[&](float u,float v) {
                return f((2*u-1)*span,side*std::lerp(r0,r1,v),std::lerp(z0,z1,v));
            },f.z,style);
        }
    };
    rim(.031f,-.018f,.036f,-.001f,smoke);
    rim(.036f,-.001f,.038f,.0015f,ink);
    rim(.038f,.0015f,.040f,.001f,satin);
    rim(.040f,.001f,.042f,-.001f,smoke);
    rim(.042f,-.001f,.046f,-.018f,hide);
    for(float side:{-1.f,1.f}) {
        for(float y:{-.0255f,-.0085f,.0085f,.0255f}) {
            float tip=span+std::sqrt(square(.034f)-y*y);
            m.patch(4,3,[&](float u,float v) {
                float x=std::lerp(.004f,tip,u);
                return f(x*side,y+.004f*(1-v*v),-.018f+.014f*v+.0017f*std::sin(u*pi));
            },f.z,leather);
            m.beam(f(.004f*side,y,-.003f),f(tip*side,y,-.003f),.0016f,.0023f,smoke,f.z);
        }
        auto thumb=f.at(.067f*side,0,.008f);
        bezel(m,thumb,.018f,.0073f,.006f,.012f,.0015f,graphite,satin);
        for(int j=-2;j<=2;++j) line(m,thumb.at(.0036f*j,0,.00045f),0,-.0036f,0,.0036f,.0013f,smoke);
    }
    bezel(m,f.at(0,0,-.0004f),.0068f,.036f,.006f,.018f,.0022f,jet,smoke);
    m.beam(f(-.14f,0,-.0002f),f(.14f,0,-.0002f),.0058f,.0042f,smoke,f.z);
    line(m,f.at(0,0,.0022f),-.1394f,0,.1394f,0,.002f,accent);
}
void switchgear(Builder& m,SurfaceStyle accent) {
    auto f=facing(V3{.087f,.593f,-.207f},V3{-.202f,.734f,1});
    bezel(m,f.at(0,0,-.012f),.152f,.088f,.019f,.111f,.006f,hide,graphite);
    bezel(m,f.at(0,0,-.004f),.146f,.081f,.015f,.014f,.003f,graphite,satin);
    bezel(m,f,.14f,.075f,.012f,.006f,.0014f,smoke,ink);
    for(float s:{-1.f,1.f}) {
        for(float t:{-1.f,1.f}) socket(m,f.at(.129f*s,.063f*t),.0035f);
        dial(m,f.at(.075f*s,.021f),.0256f,s*.38f,s<0?accent:vermilion,9);
    }
    // A recessed hazard triangle with its own safety collar.
    auto keycap=f.at(0,.021f,.009f);
    bezel(m,keycap.at(0,0,-.002f),.023f,.021f,.012f,.011f,.002f,ink,satin);
    bezel(m,keycap,.019f,.017f,.008f,.006f,.0018f,vermilion,smoke);
    auto symbol=keycap.at(0,0,.00045f);
    for(float s:{-1.f,1.f}) line(m,symbol,s*.0102f,-.007f,0,.011f,.0021f,ivory);
    line(m,symbol,-.0109f,-.007f,.0109f,-.007f,.0021f,ivory);
    for(int i=0;i<4;++i) {
        auto g=f.at((i-1.5f)*.058f,-.044f,.003f);
        bezel(m,g,.024f,.0164f,.005f,.006f,.001f,ink,graphite);
        auto rocker=facing(g(0,0,.006f),g.z+g.y*(i==1?.198f:-.198f));
        bezel(m,rocker,.020f,.013f,.003f,.008f,.0017f,leather,smoke);
        line(m,rocker.at(0,0,.0004f),-.011f,.0066f,.011f,.0066f,.0018f,i==1?accent:ivory);
    }
}
void demisters(Builder& m,auto brow) {
    // Carry the brow's crown and its 44 sections right up to the two
    // slots. Leave the openings out of the pad so the louvers sit below
    // the surface and the front edge stays flush in the windscreen.
    constexpr float rear=.566f,front=.668f;
    constexpr V3 slope{0,-.062f,-.49f};
    auto deck=[&](float x,float t){return brow(x/44,0)+slope*t;};
    m.patch(44,4,[&](float u,float v){return deck(44*u,rear*v);},up,jet);
    m.patch(44,2,[&](float u,float v){return deck(44*u,std::lerp(front,1.f,v));},up,jet);
    for(int x:{0,20,39}) {
        int count=x==20?4:5;
        m.patch(count,1,[&](float u,float v){
            return deck(x+count*u,std::lerp(rear,front,v));
        },up,jet);
    }
    for(int x:{5,24}) {
        auto at=[&](float u,float v,float recess) {
            return deck(x+15*u,std::lerp(rear,front,v))-up*recess;
        };
        m.patch(15,1,[&](float u,float v){return at(u,v,.019f);},up,ink);
        for(float s:{-1.f,1.f}) {
            auto lip=[&](float u,float t,float depth) {
                return at(u,.5f+s*(.5f-t),depth);
            };
            m.patch(15,1,[&](float u,float v){return lip(u,.082f*v,.0009f*v);},up,smoke);
            m.patch(15,1,[&](float u,float v){return lip(u,.082f,.0009f+.0181f*v);},back*s,graphite);
            auto end=[&](float u,float v,float depth) {
                float curve=.009f+.021f*square(square(2*v-1));
                return at(.5f+s*(.5f-u*curve),.082f+.836f*v,depth);
            };
            m.patch(1,8,[&](float u,float v){return end(u,v,.0009f*u);},up,smoke);
            m.patch(1,8,[&](float u,float v){return end(1,v,.0009f+.0181f*u);},-s*axisX,graphite);
        }
        // Two long inclined blades, supported by transverse ribs.
        for(float y:{.31f,.609f}) {
            auto blade=[&](float u,float v){return at(.0097f+.9806f*u,y+.12f*v,.015f-.012f*v);};
            m.patch(15,1,blade,up+back,graphite);
            m.patch(15,1,[&](float u,float v){return blade(u,1)-back*(.002f*v);},up,smoke);
        }
        for(int i=1;i<8;++i) {
            auto rib=[&](float t){return at(i*.125f,t,.006f);};
            m.beam(rib(.078f),rib(.922f),.0031f,.009f,leather,up);
        }
    }
    // Small smoked dome and elastomer foot between the air outlets.
    auto p=deck(22,.658f);
    auto x=unit(deck(23,.658f)-deck(21,.658f));
    auto n=unit(simd_cross(x,slope)),z=simd_cross(n,x);
    m.tube(p-.0018f*n,p+.0014f*n,.016f,ink,20);
    m.patch(20,4,[&](float u,float v) {
        float r=.013f*(1-v);
        return p+r*(x*std::cos(tau*u)+z*std::sin(tau*u))+n*(.0052f-.0038f*square(1-v));
    },n,{Rim,0x1D2934,Body});
}
void dashboard(Builder& m,SurfaceStyle accent,bool electric) {
    auto brow=[](float u,float v) {
        float k=2*u-1,a=v*1.483f;
        float end=k*(.762f-.027f*square(k*k)*k*k);
        return V3{end,.801f+.045f*std::cos(a)-.019f*k*k+.009f*bell((k-.46f)*3.7f),
                  -.362f+.052f*std::sin(a)+.082f*k*k-.019f*bell((k-.041f)*5.45f)};
    };
    auto fascia=[&](float u,float v) {
        auto lip=brow(u,1);
        return lip-V3{0,.256f*v,.012f*v+.041f*v*v};
    };
    m.patch(44,10,brow,up+back,suede);
    demisters(m,brow);
    m.patch(44,8,fascia,back,hide);
    m.patch(44,4,[&](float u,float v){return fascia(u,.058f+.259f*v)+.0024f*back;},back,graphite);
    m.patch(44,2,[&](float u,float v){return fascia(u,.047f*v)+back*(.001f+.003f*v);},back,ink);
    m.patch(44,1,[&](float u,float v){return fascia(u,.041f+.014f*v)+back*.0043f;},back,accent);
    m.patch(44,1,[&](float u,float v){return fascia(u,.293f+.012f*v)+back*.003f;},back,smoke);
    // Twin offset rows of saddle stitching with individual thread ends.
    for(int i=0;i<177;++i) for(float a:{.47f,.57f}) {
        float u=float(i)/177;
        m.tube(brow(u,a),brow(u+.0038f,a),.00079f,a<.5f?smoke:accent,4,false);
    }
    m.box({0,.515f,-.414f},{1.52f,.409f,.115f},jet);
    for(float x:{-.622f,.624f}) vent(m,x,accent);
    if(electric) slotVent(m,accent);
    else for(float x:{-.022f,.143f}) vent(m,x,accent);
    auto label=facing(V3{.383f,.758f,-.286f},V3{-.18f,.031f,1});
    emblem(m,label,.028f,satin,accent);
    instruments(m,accent);
    timer(m,accent,brow);
    switchgear(m,accent);
}
void seat(Builder& m,float side,SurfaceStyle accent) {
    // One compound-curved shell extends from the hip point to the head
    // restraint. Its integrated shoulders narrow above the harness guides.
    const float centre=.361f*side;
    auto bucket=[&](float x,float t) {
        float shoulder=bell((t-.588f)*7.f);
        float neck=.5f+.5f*std::tanh((t-.714f)*16.f);
        float w=.2f+.031f*shoulder-.062f*neck-.039f*std::pow(t,21.f);
        float z=.458f+.111f*t-.018f*bell((t-.266f)*7.f);
        z-=(.039f+.071f*shoulder+.096f*bell((t-.16f)*5.f))*std::pow(std::abs(x),3.f);
        float y=.46f+.684f*t-.04f*std::pow(t,11.f)*square(square(x));
        return V3{centre+w*x,y,z};
    };
    auto rear=[&](float x,float t){return bucket(x,t)+back*(.074f-.023f*square(x));};
    m.patch(20,31,[&](float u,float v){return bucket(2*u-1,v);},-back,hide);
    m.patch(20,31,[&](float u,float v){return rear(2*u-1,v);},back,graphite);
    for(float x:{-1.f,1.f}) {
        m.patch(3,31,[&](float u,float v){return bucket(x,v)+(rear(x,v)-bucket(x,v))*u;},axisX*x,graphite);
        // Edge welts and a slim return over the rear shell.
        m.patch(1,28,[&](float u,float v){return bucket(x*(.956f+.04f*u),v)-back*.002f;},-back,accent);
        m.patch(1,28,[&](float u,float v){return rear(x*(.913f+.021f*u),v)+back*.002f;},back,smoke);
        auto guide=facing(bucket(x*.392f,.626f)-back*.008f,V3{0,.17f,-1});
        bezel(m,guide,.049f,.023f,.012f,.024f,.003f,smoke,satin);
        bezel(m,guide.at(0,0,.001f),.042f,.016f,.011f,.004f,.0015f,ink,jet);
        auto clip=facing(rear(x*.392f,.626f)+back*.006f,V3{0,-.14f,1});
        bezel(m,clip,.049f,.023f,.012f,.024f,.003f,ink,smoke);
    }
    m.patch(20,2,[&](float u,float v){
        auto x=2*u-1;
        return bucket(x,1)+(rear(x,1)-bucket(x,1))*v;
    },up,hide);
    for(int i=0;i<4;++i) {
        m.patch(12,6,[&](float u,float v) {
            float x=u*2-1,relief=.007f+.016f*(1-x*x)*std::sin(pi*v);
            return bucket(x*.641f,.074f+i*.119f+.108f*v)-back*relief;
        },-back,suede);
    }
    auto headrest=facing(bucket(0,.842f)-back*.017f,V3{0,.155f,-1});
    bezel(m,headrest,.107f,.071f,.038f,.039f,.012f,jet,hide);
    emblem(m,headrest.at(0,0,.003f),.043f,ivory,accent);
    auto pad=facing(V3{centre,.486f,.229f},V3{0,1,.114f});
    bezel(m,pad,.188f,.216f,.051f,.063f,.019f,hide,suede);
}
// A shallow flared cup turns the quarter-light speaker towards the
// occupants. The flange follows the door trim rather than the lens axis.
void tweeter(Builder& m,V3 point,V3 out) {
    auto foot=facing(point,-out-.24f*up+.15f*back);
    auto face=facing(point+.014f*foot.z,-out+.16f*up+.55f*back);
    m.patch(24,4,[&](float u,float v) {
        float a=u*tau,c=std::cos(a),s=std::sin(a);
        V3 p=foot(c*.029f,s*.029f,-.005f);
        V3 q=face(c*.021f,s*.021f);
        return p+(q-p)*v+(face.x*c+face.y*s)*(.002f*std::sin(pi*v));
    },V3{},leather);
    m.tube(face(0,0,-.001f),face.p,.0213f,ink,24);
    m.ring(face.p,face.z,.0204f,.0016f,smoke,24,5);
    auto grille=face.at(0,0,.0008f).turn(.236f*out.x);
    for(int j=-4;j<=4;++j) {
        float y=j*.00394f,r=std::sqrt(square(.0196f)-y*y);
        line(m,grille,-r,y,r,y,.00156f,leather);
    }
}
void door(Builder& m,float side,Car model,SurfaceStyle accent) {
    V3 out=side*axisX;
    auto sill=[&](float u,float v) {
        float z=-.749f+1.289f*u,a=v*pi*.496f;
        return V3{side*(.745f-.052f*std::sin(a)),.731f+.048f*u+.039f*std::cos(a)+.011f*bell(7*u),z};
    };
    auto facingPanel=[&](float u,float v) {
        auto p=sill(u,1);
        return p+out*(.014f*v-.012f*std::sin(tau*v))+V3{0,-.311f*v,0};
    };
    m.patch(34,9,sill,up-out,hide);
    m.patch(32,9,facingPanel,-out,suede);
    // Rolled upper weatherstrip, with a return into the window channel.
    auto bead=[&](float u,float v) {
        float a=pi*v;
        return sill(u,0)+out*(-.004f-.006f*std::cos(a))
                +up*(.014f*std::sin(a)-.002f);
    };
    m.patch(34,6,bead,up,ink);
    m.patch(34,1,[&](float u,float v){return bead(u,1)+v*(.017f*out-.052f*up);},out,jet);
    m.patch(34,1,[&](float u,float v){return sill(u,.146f+.304f*v)+up*.0014f;},up,jet);
    m.patch(34,1,[&](float u,float v){return facingPanel(u,.011f+.136f*v)-out*.002f;},-out,graphite);
    m.patch(34,1,[&](float u,float v){return facingPanel(u,.041f+.015f*v)-out*.003f;},-out,accent);
    for(int i=0;i<105;++i) {
        float t=i/105.f;
        m.tube(sill(t,.695f),sill(t+.006f,.695f),.00084f,accent,4,false);
    }
    auto handle=facing(V3{side*.665f,.674f,-.073f},V3{-side,.181f,.08f}).turn(side*.119f);
    bezel(m,handle,.121f,.039f,.026f,.044f,.004f,graphite,smoke);
    auto pad=handle.at(0,0,.002f);
    bezel(m,pad,.108f,.029f,.023f,.008f,.002f,ink,jet);
    m.beam(handle(-.078f*side,.009f,.004f),handle(.059f*side,.002f,.021f),.019f,.012f,satin,handle.z);
    m.beam(handle(.057f*side,.002f,.021f),handle(.077f*side,.005f,.009f),.019f,.014f,satin,handle.z);
    line(m,pad.at(0,0,.0006f),-.092f*side,-.011f,-.063f*side,-.011f,.0035f,vermilion);
    auto rest=facing(V3{side*.652f,.54f,.057f},V3{-side,.282f,0});
    bezel(m,rest,.242f,.033f,.027f,.076f,.011f,hide,graphite);
    // Transport a local cross-section along the A-pillar. A flat strip
    // would expose the painted pillar where the tangent rolls into the roof.
    auto edge=[&](float u,float v) {
        float z=-.868f+.812f*u+.239f*square(u*u*u);
        auto p=windscreen::surface(side,z,model);
        V3 tangent=unit(windscreen::surface(side,z+.005f,model)-windscreen::surface(side,z-.005f,model));
        V3 down=unit(simd_cross(axisX,tangent)),inward=-side*simd_cross(tangent,down);
        // Wrap only the inner face of the post. Both ends of this arc
        // are on the cabin side of the panes meeting along the rail.
        float angle=std::lerp(.038f,1.881f+.043f*saturate((-z-.22f)*3),v);
        float radius=.0425f+.0045f*std::sin(v*pi)+(model==Car::cala?.003f:0.f);
        return p+inward*(.003f+radius*std::cos(angle))+down*(.007f+radius*std::sin(angle));
    };
    m.patch(28,14,[&](float u,float v){return edge(side<0?u:1-u,v);},V3{0,0,0},suede);
    for(int i=0;i<28;++i) {
        float a=i/28.f,b=(i+1)/28.f;
        m.tube(edge(a,.244f),edge(b,.244f),.0034f,jet,6,false);
        m.tube(edge(a,.778f),edge(b,.778f),.0016f,smoke,5,false);
    }
    // The quarter-window sail runs from the pillar to the waist seal.
    // Its curved top edge masks the outboard mirror fixing from the seat.
    auto sail=[&](float u,float v) {
        auto a=edge(.029f+.304f*v,.563f);
        auto b=bead(.46f-.028f*v,.45f)-up*(.066f*(1-v));
        return a+(b-a)*u+std::sin(pi*u)*((.024f-.014f*std::sin(pi*v))*out-.012f*v*up);
    };
    tweeter(m,sail(.258f,.67f),out);
    m.patch(18,7,sail,-out,jet);
    m.patch(18,4,[&](float u,float v){
        return sail(u,1)+out*(.008f*v)+up*(.0027f*std::sin(pi*v)-.005f*v*v);
    },up,ink);
    m.patch(18,2,[&](float u,float v) {
        return sail(u,.83f+.025f*v)-out*.0018f;
    },-out,graphite);
    m.patch(1,7,[&](float u,float v){
        return sail(1,v)+out*(.009f*u)-up*.005f*u;
    },back,ink);
}
void rearView(Builder& m,Car car) {
    // Keep the roof foot entirely inside the liner, even on the low
    // greenhouse. The taller Cala uses the same mirror at eye level.
    V3 base=windscreen::surface(0,-.141f,car)-.022f*up;
    // The pin follows the mirror's local horizontal. Seat its barrel
    // in the upper bevel, clear of the optical face and the glass.
    auto f=facing(pilot::mirror,pilot::mirrorNormal());
    V3 ball=f(0,.0436f,-.010f),stem=base-up*.032f;
    // A shallow pressed carrier keys into the headliner. The clamp
    // runs along the arm, preserving the glass clearance on both roofs.
    auto foot=[&](float u,float v) {
        float a=u*tau,x=std::cos(a),z=std::sin(a);
        V3 top=windscreen::surface(.084f*x,-.141f+.042f*z,car)-up*.008f;
        V3 end=V3{.035f*x,0,.028f*z} + stem;
        return top+(end-top)*v+.0028f*std::sin(v*pi)*V3{x,0,z};
    };
    m.patch(28,5,foot,V3{},leather);
    auto hub=m.vertex(stem,-up,jet);
    for(int i=0;i<=28;++i) {
        auto edge=m.vertex(foot(float(i)/28,1),-up,jet);
        if(i) m.tri(hub,edge-1,edge);
    }
    auto mount=facing(stem,-up);
    for(float side:{-1.f,1.f}) socket(m,mount.at(.022f*side,.004f),.0037f);
    V3 axis=unit(ball-stem);
    m.tube(stem,ball,.0076f,leather,14);
    m.tube(stem+axis*.038f,stem+axis*.044f,.0083f,smoke,14);
    m.tube(ball-axis*.029f,ball-axis*.023f,.0083f,smoke,14);
    m.tube(stem-axis*.008f,stem+axis*.024f,.0148f,ink,16);
    m.ring(stem+axis*.023f,axis,.0134f,.0019f,smoke,16,5);
    m.tube(stem+axis*.024f,stem+axis*.038f,.0107f,jet,16);
    for(float t:{.028f,.033f,.038f}) m.ring(stem+axis*t,axis,.0107f,.0015f,leather,16,4);
    m.tube(ball-axis*.024f,ball-axis*.006f,.0094f,ink,14);
    m.tube(ball-f.x*.016f,ball+f.x*.016f,.0082f,ink,14);
    m.tube(ball-f.x*.018f,ball+f.x*.018f,.0049f,satin,10);
    bezel(m,f.at(0,0,-.005f),.128f,.038f,.013f,.019f,.004f,graphite,smoke);
    bezel(m,f.at(0,0,-.0011f),.121f,.034f,.008f,.006f,.0019f,ink,jet);
    m.quad(f(-.113f,-.029f),f(.113f,-.029f),f(.113f,.029f),f(-.113f,.029f),{Mirror,0xB5CBDE,Body},f.z);
    bezel(m,f.at(.004f,-.039f,-.006f),.017f,.0054f,.003f,.015f,.0014f,jet,smoke);
    for(int i=0;i<3;++i) {
        float x=(i-1)*.006f;
        line(m,f.at(0,0,-.0054f),x,-.041f,x,-.037f,.0013f,satin);
    }
    auto roof=[&](float u,float v){
        return windscreen::surface(1.946f*(u-.5f),-.187f+.095f*v,car)-up*(.009f+.008f*std::sin(v*pi));
    };
    m.patch(36,8,roof,-up,jet);
    // The rolled weatherstrip seats between the outer glass seal and
    // the felt-covered edge. Extend both welts into the pillar linings.
    auto lip=[&](float u,float v) {
        float z=-.1887f-.0057f*std::cos(v*pi);
        return windscreen::surface(1.946f*(u-.5f),z,car)-up*(.0089f+.0057f*std::sin(v*pi));
    };
    m.patch(36,6,lip,V3{},ink);
    m.patch(36,1,[&](float u,float v){return lip(u,0)+up*.005f*v;},-back,jet);
    m.patch(36,4,[&](float u,float v) {
        return roof(u,.131f-.022f*std::cos(pi*v))-up*(.0018f*std::sin(pi*v));
    },V3{},leather);
}
// The floor and front bulkhead meet below the steering shaft. Turn
// the carpet through a compound radius around that joint, returning
// both ends through the underlying panels to avoid a floating edge.
void heelMat(Builder& m) {
    auto bend=[](float x,float v,float lift=0.f) {
        float a=v*(pi*.5f),radius=.129f-.023f*square(x/.248f);
        return V3{pilot::wheel.x+x,.45f+radius,-.358f+radius}
            +V3{0,std::sin(a),std::cos(a)}*(lift-radius);
    };
    m.patch(9,8,[&](float u,float v){return bend(.5f*(u-.5f),v);},up+back,jet);
    // Roll the edge of the moulded heel pad into the carpet.
    auto patch=[&](float u,float v,float lift=.0024f) {
        float w=.186f-.019f*square(square(2*v-1));
        float t=.192f+.641f*v+.069f*(1-2*v)*square(square(2*u-1));
        return bend((2*u-1)*w,t,lift);
    };
    m.patch(8,6,[&](float u,float v){return patch(u,v);},up+back,ink);
    for(float side:{0.f,1.f}) {
        m.patch(8,1,[&](float u,float v){return patch(u,side,.0024f-.0036f*v);},(1-2*side)*up,jet);
        m.patch(1,6,[&](float u,float v){return patch(side,v,.0024f-.0036f*u);},(2*side-1)*axisX,jet);
    }
    // The shallow ribs lean towards the pedals. Bury their ends and
    // both sides so the relief remains attached at a grazing angle.
    for(int i=-3;i<=3;++i) {
        m.patch(3,6,[&](float u,float v) {
            float s=2*u-1,ramp=std::min(1.f,6*std::min(v,1-v));
            float x=.029f*i+.020f*(v-.48f)+.0068f*s;
            float t=.284f+.446f*v+.031f*(1-2*v)*s*s+.027f*square(float(i)*.25f);
            return bend(x,t,.001f+.0044f*ramp*(1-s*s));
        },up+back,{Seat,0x25292D,Body});
    }
    for(float side:{-1.f,1.f}) {
        // Flush retaining studs and a raised welt on each side.
        float t=.608f;
        V3 normal=unit(up*std::sin(t*pi*.5f)+back*std::cos(t*pi*.5f));
        auto p=bend(.133f*side,t,.0031f);
        m.tube(p-normal*.002f,p+normal*.0007f,.0051f,{Matte,0x414853,Body},12);
        m.tube(p+normal*.0006f,p+normal*.0012f,.00245f,shadow,6);
        m.patch(2,8,[&](float u,float v){
            float x=.195f+.0035f*u-.013f*std::pow(std::abs(2*v-1),4.f);
            float rise=.0023f*(1-square(2*u-1))*std::min(1.f,8*std::min(v,1-v));
            return bend(side*x,.304f+.405f*v,rise-.0006f);
        },up+back,suede);
    }
}
void safetyCell(Builder& m,Car model,SurfaceStyle accent) {
    m.box({0,.404f,.06f},{1.57f,.095f,.91f},leather);
    heelMat(m);
    auto tunnel=facing(V3{.054f,.532f,-.018f},up);
    bezel(m,tunnel,.134f,.323f,.036f,.107f,.012f,hide,smoke);
    bezel(m,tunnel.at(0,0,.006f),.111f,.29f,.026f,.016f,.003f,graphite,satin);
    for(float s:{-1.f,1.f}) {
        m.tube(tunnel(s*.119f,-.222f,0),tunnel(s*.119f,.198f,0),.0025f,satin,8);
        seat(m,s,accent);
        door(m,s,model,accent);
    }
    // Rear bulkhead, parcel shelf and two flush speaker covers.
    m.box({0,.576f,.766f},{1.481f,.365f,.131f},jet);
    auto shelf=facing(V3{0,.746f,1.044f},up);
    bezel(m,shelf,.748f,.347f,.061f,.092f,.012f,suede,hide);
    for(float s:{-1.f,1.f}) {
        auto p=shelf(s*.417f,0);
        m.tube(p,p+up*.009f,.119f,{Grille,0x20242A,Body},24);
        m.ring(p+up*.009f,up,.114f,.004f,graphite,24,6);
    }
    rearView(m,model);
}
}
void buildCockpit(Builder& m,Car model) {
    SurfaceStyle accent{Anodized,paintColor(model),Body};
    dashboard(m,accent,spec(model).electric());
    wheel(m,model);
    safetyCell(m,model,accent);
}
}
