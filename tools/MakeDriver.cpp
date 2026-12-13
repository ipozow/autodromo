#include "MakeDriver.hpp"
#include "render/DriverRig.hpp"
using namespace autodromo;

namespace {
constexpr V3 X{1,0,0},Y{0,1,0},Z{0,0,1};
constexpr U32 graphite=0x292D35, black=0x151B24, panel=0x393E47, flame=0xE94E17, pearl=0xE0E2E1;
float super(float q,float n) {return std::copysign(std::pow(std::abs(q),n),q);}
void cushion(Builder& m,V3 p,V3 width,V3 raise,V3 depth,SurfaceStyle style,float curve=.78f,int cols=20) {
    auto start=m.mesh.vertices.size();
    m.patch(cols,12,[&](float u,float v){
        float a=tau*u,b=pi*(v-.5f);
        return p+(width*super(std::cos(a),curve)+depth*super(std::sin(a),curve))
            *super(std::max(0.f,std::cos(b)),curve)+raise*super(std::sin(b),curve);
    },V3{0,0,0},style);
    // Point the normals outwards even for a mirrored grip or a pole.
    for(auto j=start;j<m.mesh.vertices.size();++j) {
        auto& v=m.mesh.vertices[j];
        if(simd_dot(v.normal(),v.position()-p)<0) {v.nx=-v.nx;v.ny=-v.ny;v.nz=-v.nz;}
    }
}
void glove(Builder& m,float side,Part joint) {
    const auto textile=SurfaceStyle{Seat,graphite,joint},nappa=SurfaceStyle{Seat,black,joint};
    const auto pad=SurfaceStyle{Seat,panel,joint},red=SurfaceStyle{Seat,flame,joint};
    const auto piping=SurfaceStyle{Seat,pearl,joint};
    auto g=[&](float x,float y,float z){return V3{side*x,y,z};};
    auto shell=[&](V3 p,float x,float y,float z,SurfaceStyle mat,float c=.73f){
        cushion(m,p,X*x,Y*y,Z*z,mat,c,16);
    };
    // Palm, metacarpal panel and gauntlet. Thumb lies inside the rim,
    // fingers follow it around the outside and curl towards the column.
    shell(g(.008f,-.004f,.031f),.039f,.047f,.021f,textile);
    shell(g(.018f,-.016f,.053f),.036f,.039f,.029f,textile,.88f);
    shell(pilot::cuff(side),.039f,.037f,.037f,nappa);
    shell(g(.044f,-.006f,.017f),.0114f,.041f,.024f,red);
    for(int i=0;i<4;++i) {
        float h=.032f-i*.021f;
        float length=i==3?.85f:1.f;
        V3 knuckle=g(.026f,h,.031f);
        V3 curl=g(.038f*length,h,-.008f);
        V3 tip=g(.008f,h-.001f,-.034f);
        V3 end=g(-.011f,h+.0008f,-.027f);
        shell(knuckle,.022f,.012f,.015f,i?pad:textile);
        m.tube(knuckle,curl,.0118f,nappa,10,false);
        m.tube(curl,tip,.0111f,textile,10,false);
        m.tube(tip,end,.0099f,nappa,9);
        shell(curl,.0121f,.0114f,.0124f,nappa);
        shell(tip,.0109f,.0101f,.011f,textile);
        auto rib=g(.016f,h-.005f,.045f);
        m.tube(rib,rib+g(.015f,0,-.001f),.0017f,pad,6);
        m.tube(knuckle+g(.014f,0,.005f),knuckle+g(.0165f,0,-.011f),.0026f,i==0?piping:red,7);
    }
    V3 base=g(-.013f,.011f,.038f);
    V3 proximal=g(-.035f,.039f,.027f);
    V3 tip=g(-.029f,.057f,.004f);
    m.tube(base,proximal,.017f,textile,12,false);
    m.tube(proximal,tip,.0148f,nappa,12,false);
    shell(base,.019f,.024f,.0181f,pad);
    shell(proximal,.0154f,.0158f,.016f,textile);
    shell(tip,.015f,.0159f,.014f,nappa);
    m.tube(base+g(-.008f,.001f,.015f),proximal+g(-.004f,.003f,.0142f),.0022f,red,7);
    // Embroidered three-stroke emblem on the back of the hand.
    for(int k=-1;k<=1;++k) {
        float x=.015f+.0091f*k;
        auto p=g(x,-.012f,.0815f),q=g(x+.005f,.004f,.0751f);
        m.beam(p,q,.0042f,.0021f,k==1?red:piping,Z);
    }
}
void sleeve(Builder& m,Part joint,float length,bool wrist) {
    auto outside=SurfaceStyle{Seat,graphite,joint},dark=SurfaceStyle{Seat,black,joint};
    auto red=SurfaceStyle{Seat,flame,joint},trim=SurfaceStyle{Seat,pearl,joint};
    float r0=wrist?.057f:.072f,r1=wrist?.041f:.057f;
    auto point=[&](float u,float t,float extra=0.f) {
        float a=tau*u;
        float fold=std::sin(32*t+2.9f*std::cos(a))*.0041f+std::sin(11*t+1.8f*std::sin(a))*.0022f;
        float r=std::lerp(r0,r1,t)+fold*(1.f-.74f*t)+extra;
        return V3{std::cos(a)*r,std::sin(a)*r*.94f,t*length};
    };
    m.patch(32,31,[&](float u,float v){return point(u,v);},V3{0,0,0},outside);
    cushion(m,V3{0,0,0},X*r0,Y*r0,Z*r0,outside,1.f);
    for(float angle:{.036f,.536f}) {
        m.patch(4,32,[&](float u,float v){return point(angle+.045f*u,v,.001f);},V3{0,0,0},red);
        m.patch(2,32,[&](float u,float v){return point(angle+.057f+.009f*u,v,.0012f);},V3{0,0,0},trim);
    }
    if(!wrist) return;
    auto band=[&](float start,float end,SurfaceStyle material,float extra) {
        m.patch(32,5,[&](float u,float v){return point(u,std::lerp(start,end,v),extra);},V3{0,0,0},material);
    };
    band(.659f,.988f,dark,.0051f);
    band(.677f,.748f,red,.0062f);
    band(.759f,.772f,trim,.0062f);
    band(.941f,.965f,red,.0058f);
    m.ring(Z*length*.981f,Z,.043f,.0039f,dark,32,6);
}
}
namespace {
void racer(Builder& m) {
    auto suit=SurfaceStyle{Seat,graphite,Body},belt=SurfaceStyle{Seat,0x93331D,Body};
    V3 chest{pilot::wheel.x,.73f,.393f};
    cushion(m,chest,X*.192f,Y*.175f,Z*.103f,suit,.68f);
    cushion(m,chest+Y*.133f,X*.103f,Y*.071f,Z*.094f,suit);
    for(float side:{-1.f,1.f}) {
        V3 a=chest+V3{side*.134f,.107f,-.064f};
        V3 b=chest+V3{side*.049f,-.145f,-.109f};
        m.beam(a,b,.056f,.012f,belt,Z);
        m.beam(a,a+Z*.162f+Y*.049f,.056f,.013f,belt);
        m.box(.65f*a+.35f*b-Z*.006f,V3{.061f,.034f,.013f},{Rim,0x6E6F72,Body});
    }
}
void crashHelmet(Builder& m) {
    const auto white=SurfaceStyle{Seat,0xD3D7DE,Helmet},red=SurfaceStyle{Seat,0xDB4114,Helmet};
    const auto rubber=SurfaceStyle{Carbon,0x161B22,Helmet},smoke=SurfaceStyle{Rim,0x172734,Helmet};
    auto p=pilot::helmet;
    cushion(m,p,X*.131f,Y*.146f,Z*.152f,white,.85f,40);
    auto shell=[&](float a,float h,float r) {
        float c=std::sqrt(std::max(0.f,1.f-h*h));
        return p+V3{std::sin(a)*.131f*c,h*.146f,-std::cos(a)*.161f*c}*r;
    };
    auto band=[&](float begin,float end,float level,float height,float r,SurfaceStyle mat) {
        m.patch(46,9,[&](float u,float v){
            float a=std::lerp(end,begin,u);
            return shell(a,level+height*v+.051f*std::cos(a)-.074f*square(std::sin(a)),r);
        },V3{0,0,0},mat);
    };
    band(-pi,pi,.486f,.127f,1.096f,red);
    band(-pi,pi,.42f,.043f,1.105f,rubber);
    band(-pi,pi,-.684f,.096f,1.103f,rubber);
    band(-pi,pi,-.543f,.061f,1.096f,red);
    band(-1.5f,1.5f,-.303f,.574f,1.107f,rubber);
    band(-1.456f,1.456f,-.25f,.47f,1.124f,smoke);
    band(-1.45f,1.45f,.144f,.08f,1.133f,red);
    for(float side:{-1.f,1.f}) {
        auto o=p+X*side*.137f;
        m.tube(o,o+X*side*.013f,.024f,rubber,18);
        m.tube(o+X*side*.012f,o+X*side*.017f,.011f,white,16);
    }
    cushion(m,p-Y*.067f-Z*.117f,X*.091f,Y*.043f,Z*.051f,white,.74f);
    cushion(m,p-Y*.073f-Z*.164f,X*.046f,Y*.013f,Z*.007f,rubber,.7f);
}
}

void makeDriver(Builder& m) {
    racer(m);
    crashHelmet(m);
    for(int j=0;j<2;++j) {
        glove(m,j?1.f:-1.f,Part(GloveLeft+j));
        sleeve(m,Part(UpperLeft+j),pilot::upperLength,false);
        sleeve(m,Part(ForeLeft+j),pilot::foreLength,true);
    }
}
