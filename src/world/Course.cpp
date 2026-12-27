#include "Course.hpp"

namespace autodromo::landscape {
namespace {
constexpr SurfaceStyle blue{WallPaint,0x0E3871}, charcoal{WallPaint,0x202734}, scarlet{WallPaint,0xC52721};
constexpr SurfaceStyle gold{WallPaint,0xFBC43B};
}
void sign(Builder& m,V3 center,V3 right,V3 rise,V3 face,Legend name,U32 color) {
    V2 uv{(name%2)*.5f,(2+int(name)/2)/6.f};
    m.quad(center-right+rise,center+right+rise,center+right-rise,center-right-rise,{Sign,color},face,
           uv+V2{.0005f,.001f},uv+V2{.4995f,1.f/6-.001f});
}

void carriageway(SectorBuilder& m,const Track& track) {
    const bool spa=track.spa();
    auto stations=track.stations();
    for(unsigned i=0;i<stations.size();++i) {
        auto a=stations[i],b=stations[(i+1)%stations.size()];
        float s=a.distance,end=s+track.spacing();
        auto v=[&](const Station& st,float x,float d) {
            float here=st.curvature;
            float entry=track.at(d+45.f).curvature,exit=track.at(d-40.f).curvature;
            float line=std::tanh(68.f*(here-.45f*(entry+exit)));
            float rubber=saturate(28.f*(std::abs(entry)+std::abs(here)));
            // Painted-in history, separate from the player's actual inputs.
            // A braking zone has a gradual onset and a shorter release.
            float marks=0;
            for(auto& turn:track.turns()) {
                float ahead=turn.apex-st.distance;
                if(ahead<0 || ahead>206) continue;
                float far=turn.apex==5474?205.f:turn.apex<1600 || turn.apex>5800?129.f:63.f;
                if(spa) far=(turn.apex==2286 || turn.apex==6600)?204.f:turn.apex==232?133.f:92.f;
                float sweep=saturate((far-ahead)/34.f)*saturate((ahead-7)/28.f);
                marks=std::max(marks,sweep*sweep);
            }
            auto style=SurfaceStyle{Road,(U32(128+line*99)<<16)|(U32(55+200*rubber)<<8)|U32(marks*255)};
            return m.vertex(st.world(x),st.normal(),style,V2{x,d});
        };
        // Give cast shade near concrete walls its own vertices instead of
        // interpolating two dark road edges across the entire lane.
        auto l=v(a,-a.width,s),p=v(b,-b.width,end);
        for(float fraction:{-Track::asphaltSplit,0.f,Track::asphaltSplit,1.f}) {
            auto r=v(a,a.width*fraction,s),q=v(b,b.width*fraction,end);
            m.tri(l,r,q);m.tri(l,q,p);
            l=r;p=q;
        }
        bool summit=s>1590 && s<3920;
        auto outer=track.outerSurface(s);
        bool grid=outer==Surface::runoff;
        bool straight=outer==Surface::grass;
        auto normal=unit(a.normal()+b.normal());
        for(float side:{-1.f,1.f}) {
            float wa=a.boundary(side),wb=b.boundary(side);
            auto A=[&](float x,float h=0){return a.world(side*x,h);};
            auto B=[&](float x,float h=0){return b.world(side*x,h);};
            auto shoulder=[&](float from,float to,float h0,float h1,SurfaceStyle style) {
                m.quad(A(a.width+from,h0),A(a.width+to,h1),B(b.width+to,h1),B(b.width+from,h0),style,normal,
                       V2{from,s},V2{to,end});
            };
            bool bend=std::abs(a.curvature)>.0035f || (!spa && s>3250 && s<3850);
            bool marked=bend || std::abs(track.at(s-23).curvature)>.0065f ||
                        std::abs(track.at(s+24).curvature)>.0065f;
            SurfaceStyle kerb{Kerb,marked?(i%4>=2?0xD73322u:0xEEECE4u):0x87847Cu};
            if(spa) {
                if(marked || (s>820 && s<1270))
                    kerb.color=i%2?0xD4202Au:0xFFD532u;
                else kerb.color=0x787977;
            }
            shoulder(-.272f,-.117f,.009f,.009f,white);
            shoulder(0,.47f,0,Track::kerbHeight,kerb);
            shoulder(.47f,1.f,Track::kerbHeight,0,kerb);
            float extraA=std::min(2.2f,wa-a.width+.04f),extraB=std::min(2.2f,wb-b.width+.04f);
            auto apron=SurfaceStyle{Runoff,marked?(summit?0x77726Bu:0x696B68u):0x757571u};
            if(grid && side<0) apron.color=0x626A70;
            if(spa) apron.color=marked?0x178577:straight?0x6F8746:0x696C70;
            m.quad(A(a.width+1),A(a.width+extraA),B(b.width+extraB),B(b.width+1),apron,normal,
                   {1,s},{extraB,end});
            if(wa>a.width+2.16f || wb>b.width+2.16f) {
                auto style=grid?SurfaceStyle{Runoff,0x81817E}:
                    (straight?SurfaceStyle{Pasture,0xB3A864}:SurfaceStyle{Gravel,0xA98E70});
                if(spa && straight) style={Grass,0x99AB63};
                m.quad(A(a.width+extraA),A(wa+.16f,Track::elevation(wa+.16f,a.width)),
                       B(wb+.16f,Track::elevation(wb+.16f,b.width)),B(b.width+extraB),style,normal,
                       V2{2.2f,s},V2{wa+.16f-a.width,end});
            }
        }
        // A public road between race weekends. Retain the faint longitudinal
        // paint along Mountain and Conrod Straights.
        if(!spa && straight && i%8<3)
            m.quad(a.world(-.054f,.008f),a.world(.054f,.008f),b.world(.054f,.008f),b.world(-.054f,.008f),
                   {Stripe,0xAAA9A1},normal);
        if(i%80==79) m.finish();
    }
    m.finish();
}

void bridge(SectorBuilder& m,const Station& s,Legend text,SurfaceStyle color,bool start) {
    Basis basis(s);
    auto F=basis.forward,D=basis.right;
    float left=s.leftWall+1.32f,right=s.rightWall+1.34f;
    float radius=(left+right)*.5f;
    V3 origin=s.world((right-left)*.5f);
    auto point=[&](float x,float h,float offset=0.f){return origin+x*D+up*h+F*offset;};
    for(float side:{-1.f,1.f}) {
        for(float t:{-1.f,1.f})
            basis.box(m,point(side*radius,2.66f,t*.86f),.42f,6.72f,.36f,dark);
        for(int j=0;j<6;++j)
            m.beam(point(side*radius,j,-.83f),point(side*radius,j+1,.83f),.124f,.165f,steel);
        basis.box(m,point(side*radius,2.94f),.69f,5.88f,1.1f,color);
        basis.box(m,point(side*radius,6.05f),1.52f,.65f,2.1f,charcoal);
    }
    basis.box(m,point(0,6.96f),2*radius+1,2.23f,2.01f,dark);
    basis.box(m,point(0,5.831f),2*radius+1.3f,.144f,2.14f,color.color==blue.color?gold:scarlet);
    basis.box(m,point(0,8.11f),2*radius+1.18f,.13f,2.16f,canopy);
    for(float side:{-1.f,1.f}) {
        auto middle=point(0,6.971f,-side*1.017f);
        auto dx=D*(radius+.49f)*side,dy=up*1.084f;
        if(!start) {
            m.quad(middle-dx+dy,middle+dx+dy,middle+dx-dy,middle-dx-dy,color,-F*side);
            sign(m,middle-F*side*.01f,dx*.76f,dy,-F*side,text,color.color);
            for(float edge:{-1.f,1.f}) for(int j=0;j<3;++j) {
                auto o=middle+dx*(.765f+.075f*j)*edge-F*side*.025f;
                auto e=dx*(edge*.038f);
                m.quad(o-e+dy*.68f,o+dy*.68f,o+e-dy*.68f,o-dy*.68f,white,-F*side);
            }
        } else m.quad(middle-dx+dy,middle+dx+dy,middle+dx-dy,middle-dx-dy,
                      {Banner,color.color},-F*side);
    }
    if(start) {
        basis.box(m,point(0,5.31f),4.68f,.925f,.49f,dark);
        for(float side:{-1.f,1.f}) {
            // Independent timing boards above the racing surface.
            float x=side*5.91f;
            basis.box(m,point(x,5.287f),4.45f,1.122f,.55f,charcoal);
            auto a=point(x,5.287f,-.281f),r=D*2.09f,h=up*.495f;
            float u=side>0?1.f:0.f;
            m.quad(a-r-h,a+r-h,a+r+h,a-r+h,{TrackClock,0x111317},-F,
                   {u+.001f,.001f},{u+.999f,.999f});
            basis.box(m,point(x,4.72f),4.42f,.064f,.531f,steel);
            auto pole=point(side*(radius-.61f),8.2f);
            m.tube(pole,pole+up*3.38f,.062f,steel,7);
            m.patch(15,6,[&](float u,float v) {
                return pole+D*(2.39f*u)+up*(2.04f+1.21f*v-u*.16f)+F*(u*.4f);
            },-F,{Flag,side>0?0x336DA2u:0xE5422Au});
        }
        for(int i=-6;i<=6;++i)
            basis.box(m,point(i*1.6f,8.503f),.06f,.78f,.079f,steel);
        basis.box(m,point(0,8.871f),19.31f,.061f,.063f,steel);
        basis.box(m,point(0,8.56f),19.31f,.042f,.06f,steel);
        basis.box(m,point(0,8.662f),.357f,.697f,.278f,dark);
        basis.box(m,point(0,9.023f),.561f,.33f,.791f,canopy);
        m.tube(point(0,9.021f,-.38f),point(0,9.021f,-.597f),.139f,dark,9);
        for(int i=-2;i<=2;++i) for(int j=0;j<2;++j) {
            auto p=point(i*.891f,5.095f+j*.43f,-.25f);
            m.tube(p,p-F*.133f,.216f,steel,14);
            m.startLamp(p,p-F*.159f,.189f,j?1+std::abs(i):0);
            basis.box(m,p+up*.193f-F*.165f,.43f,.045f,.33f,dark);
        }
    }
    m.finish();
}
}
