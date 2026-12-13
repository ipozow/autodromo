#include "BathurstLand.hpp"

namespace autodromo::landscape {
namespace {
constexpr SurfaceStyle blue{WallPaint,0x0E3871}, charcoal{WallPaint,0x202734}, scarlet{WallPaint,0xC52721};
constexpr SurfaceStyle chalk{WallPaint,0xF0EFE4}, gold{WallPaint,0xFBC43B};
enum Legend {Bathurst,MountainStraight,Cutting,Skyline,Esses,Conrod,Chase,PitLane};
void sign(Builder& m,V3 center,V3 right,V3 rise,V3 face,Legend name,U32 color) {
    V2 uv{(name%2)*.5f,(2+int(name)/2)/6.f};
    m.quad(center-right+rise,center+right+rise,center+right-rise,center-right-rise,{Sign,color},face,
           uv+V2{.0005f,.001f},uv+V2{.4995f,1.f/6-.001f});
}

void carriageway(SectorBuilder& m,const Track& track) {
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
                float sweep=saturate((far-ahead)/34.f)*saturate((ahead-7)/28.f);
                marks=std::max(marks,sweep*sweep);
            }
            auto style=SurfaceStyle{Road,(U32(128+line*99)<<16)|(U32(55+200*rubber)<<8)|U32(marks*255)};
            return m.vertex(st.world(x),st.normal(),style,V2{x,d});
        };
        // Give cast shade near concrete walls its own vertices instead of
        // interpolating two dark road edges across the entire lane.
        auto l=v(a,-a.width,s),p=v(b,-b.width,end);
        for(float fraction:{-.81f,0.f,.81f,1.f}) {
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
            bool bend=std::abs(a.curvature)>.0035f || (s>3250 && s<3850);
            bool marked=bend || std::abs(track.at(s-23).curvature)>.0065f ||
                        std::abs(track.at(s+24).curvature)>.0065f;
            SurfaceStyle kerb{Kerb,marked?(i%4>=2?0xD73322u:0xEEECE4u):0x87847Cu};
            shoulder(-.272f,-.117f,.009f,.009f,white);
            shoulder(0,.47f,0,Track::kerbHeight,kerb);
            shoulder(.47f,1.f,Track::kerbHeight,0,kerb);
            float extraA=std::min(2.2f,wa-a.width+.04f),extraB=std::min(2.2f,wb-b.width+.04f);
            auto apron=SurfaceStyle{Runoff,marked?(summit?0x77726Bu:0x696B68u):0x757571u};
            if(grid && side<0) apron.color=0x626A70;
            m.quad(A(a.width+1),A(a.width+extraA),B(b.width+extraB),B(b.width+1),apron,normal,
                   {1,s},{extraB,end});
            if(wa>a.width+2.16f || wb>b.width+2.16f) {
                auto style=grid?SurfaceStyle{Runoff,0x81817E}:
                    (straight?SurfaceStyle{Pasture,0xB3A864}:SurfaceStyle{Gravel,0xA98E70});
                m.quad(A(a.width+extraA),A(wa+.16f,Track::elevation(wa+.16f,a.width)),
                       B(wb+.16f,Track::elevation(wb+.16f,b.width)),B(b.width+extraB),style,normal,
                       V2{2.2f,s},V2{wa+.16f-a.width,end});
            }
        }
        // A public road between race weekends. Retain the faint longitudinal
        // paint along Mountain and Conrod Straights.
        if(straight && i%8<3)
            m.quad(a.world(-.054f,.008f),a.world(.054f,.008f),b.world(.054f,.008f),b.world(-.054f,.008f),
                   {Stripe,0xAAA9A1},normal);
        if(i%80==79) m.finish();
    }
    m.finish();
}

void barriers(SectorBuilder& m,const Track& track) {
    auto paint=[](unsigned index,float distance,float side) -> U32 {
        if(distance>6095 || distance<240) return side>0?blue.color:charcoal.color;
        if(distance>1340 && distance<1555) return scarlet.color;
        if(distance>1790 && distance<2060) return blue.color;
        if(distance>2500 && distance<2730) return charcoal.color;
        if(distance>2900 && distance<3040) return scarlet.color;
        if(distance>=3270 && distance<=3800 && index/46%2==0) return blue.color;
        if(distance>3805 && distance<3980) return scarlet.color;
        if(distance>=5090 && distance<5780 && side>0) return blue.color;
        if(distance>5950 && distance<6095) return charcoal.color;
        return chalk.color;
    };
    auto stations=track.stations();
    for(unsigned i=0;i<stations.size();++i) {
        auto a=stations[i],b=stations[(i+1)%stations.size()];
        float s=a.distance,end=s+track.spacing();
        bool pit=s>6095 || s<240;
        bool forest=s>=1570 && s<3970;
        bool chase=s>=5090 && s<5780;
        for(float side:{-1.f,1.f}) {
            auto A=[&](float x,float y){return a.world(side*(a.boundary(side)+x),y);};
            auto B=[&](float x,float y){return b.world(side*(b.boundary(side)+x),y);};
            auto n=xz(rightOf(a.forward))*(-side);
            auto strip=[&](float lo,float hi,float dx,SurfaceStyle mat,Material finish=Barrier) {
                // Metres from the timing line and height above the road.
                // Opposite UV directions give both faces the same tangent basis.
                m.quad(A(dx,lo),B(dx,lo),B(dx,hi),A(dx,hi),{finish,mat.color},n,
                       {side*s,lo},{side*end,hi});
            };
            bool exposed=(s>476 && s<1290) || (s>4220 && s<5000);
            bool rail=exposed && ((s>4000)==(side>0));
            if(rail) {
                for(float t:{.31f,.61f}) {
                    m.quad(A(.07f,t-.154f),B(.07f,t-.154f),B(0,t),A(0,t),steel,n-up*.37f);
                    m.quad(A(0,t),B(0,t),B(.07f,t+.154f),A(.07f,t+.154f),steel,n+up*.37f);
                }
                if(i%2==0) m.beam(A(.18f,-.83f),A(.18f,.82f),.128f,.169f,dark);
                if(i%9==0) m.box(A(.18f,.9f),V3{.15f,.24f,.11f},side<0?red:white);
                m.quad(A(-.12f,-.026f),B(-.12f,-.026f),B(2.5f,-.7f),A(2.5f,-.7f),
                       {Pasture,0xAD9952},up);
                continue;
            }
            float top=pit && side<0?1.05f:1.13f;
            m.quad(A(0,-.16f),B(0,-.16f),B(.023f,.23f),A(.023f,.23f),concrete,n,{s,0},{end,.4f});
            m.quad(A(.023f,.23f),B(.023f,.23f),B(.13f,.43f),A(.13f,.43f),{Barrier,chalk.color},n+up*.55f,{side*s,.23f},{side*end,.43f});
            SurfaceStyle wallColor{Barrier,paint(i,s,side)};
            // Print only complete stencils directly on the wall. Keep the
            // same UVs and occlusion at seams, with no coplanar decal.
            bool label=i>=WallPeriod && i%WallPeriod<3 && wallColor.color!=chalk.color;
            if(label) {
                unsigned first=i-i%WallPeriod;
                label=first+2<stations.size() &&
                      paint(first,stations[first].distance,side)==wallColor.color &&
                      paint(first+2,stations[first+2].distance,side)==wallColor.color;
            }
            strip(.429f,top,.13f,wallColor,label?LetteredBarrier:Barrier);
            m.quad(A(.13f,top),B(.13f,top),B(.45f,top),A(.45f,top),chalk,up,{s,0},{end,.32f});
            m.quad(A(.45f,-1.17f),A(.45f,top),B(.45f,top),B(.45f,-1.17f),concrete,-n,{0,s},{2.3f,end});
            if(wallColor.color!=chalk.color) {
                strip(.415f,.475f,.118f,wallColor.color==blue.color?gold:chalk);
                if(i%18==8 || i%18==9) for(int k=0;k<3;++k) {
                    auto here=[&](float along,float rise) {
                        return A(.088f,rise)+(B(.088f,rise)-A(.088f,rise))*(.04f+along+.31f*k);
                    };
                    m.quad(here(.02f,.565f),here(.16f,.565f),here(.30f,1.02f),here(.16f,1.02f),white,n);
                }
            } else if((forest || chase) && i%8<2) strip(.99f,top,.12f,scarlet);
            bool outer=side*a.curvature<-.0045f;
            bool fencing=(pit && side>0) || (chase && side>0) || (outer && !(s>3080 && s<3890)) ||
                         (side>0 && s>219 && s<406);
            if(fencing) {
                m.quad(A(.37f,top),B(.37f,top),B(.37f,3.67f),A(.37f,3.67f),{Wire,0x374349},n,
                       {s,top},{end,3.67f});
                if(i%3==0) {
                    m.beam(A(.365f,top),A(.365f,3.72f),.081f,.071f,dark);
                    m.beam(A(.365f,3.72f),A(-.13f,4.22f),.063f,.061f,steel);
                }
                m.beam(A(.37f,3.622f),B(.37f,3.622f),.034f,.034f,dark);
            }
        }
        if(i%80==79) m.finish();
    }
    m.finish();
}

void bridge(SectorBuilder& m,const Station& s,Legend text,SurfaceStyle color,bool start=false) {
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
            m.tube(p,p-F*.159f,.189f,{Lamp,j==0?0x42BD81u:0x472727u},14);
            basis.box(m,p+up*.193f-F*.165f,.43f,.045f,.33f,dark);
        }
    }
    m.finish();
}

void garages(SectorBuilder& m,const Track& track) {
    for(int bay=-15;bay<29;++bay) {
        constexpr float depth=6.4f;
        float d=depth*bay;
        auto s=track.at(d);
        Basis b(s);
        auto R=b.right,F=b.forward;
        auto root=s.world(-25.5f);
        auto block=[&](float x,float y,float z,float w,float h,float l,SurfaceStyle style){
            b.box(m,root+R*x+up*y+F*z,w,h,l,style);
        };
        // Pit apron, shuttered bays, hospitality level, railing and roof fascia.
        auto a=track.at(d-depth*.5f),c=track.at(d+depth*.5f);
        m.quad(a.world(-30,-.078f),a.world(-a.leftWall-.24f,-.078f),
               c.world(-c.leftWall-.24f,-.078f),c.world(-30,-.078f),concrete,up,
               {-30,d},{-13,d+depth});
        m.quad(a.world(-22,-.048f),a.world(-21.83f,-.048f),
               c.world(-21.83f,-.048f),c.world(-22,-.048f),white,up);
        block(-6.91f,1.64f,0,13.69f,5.12f,depth+.075f,charcoal);
        block(.02f,2.25f,0,.19f,3.57f,depth-.59f,bay%5?steel:dark);
        for(int i=0;i<9;++i) block(.126f,.61f+i*.411f,0,.035f,.028f,depth-.6f,dark);
        block(.27f,2.04f,-3.05f,.685f,4.7f,.46f,canopy);
        block(.23f,4.23f,0,.28f,.349f,depth,scarlet);
        block(-5.1f,4.65f,0,17.9f,.53f,depth+.21f,canopy);
        block(-6.4f,6.9f,0,13.7f,4.f,depth+.15f,window);
        block(-6.f,8.9f,0,17.f,.31f,depth+.13f,canopy);
        block(-7.3f,10.35f,0,11.9f,2.8f,depth+.17f,dark);
        block(-5.28f,11.93f,0,17.2f,.31f,depth+.18f,canopy);
        block(2.53f,8.87f,0,.175f,.16f,depth+.17f,blue);
        block(3.31f,11.85f,0,.12f,.21f,depth+.12f,scarlet);
        for(int i=-2;i<=2;++i) {
            float t=i*1.28f;
            block(.585f,6.99f,t,.19f,3.92f,.123f,steel);
            block(-1.21f,10.33f,t,.13f,2.721f,1.104f,window);
            block(3.64f,5.42f,t,.069f,1.15f,.055f,steel);
        }
        block(3.65f,5.98f,0,.086f,.071f,depth+.03f,steel);
        block(3.65f,5.39f,0,.086f,.041f,depth+.03f,steel);
        block(3.85f,4.66f,0,.09f,.47f,depth+.02f,(bay+15)%4?blue:scarlet);
        // Number panels face both an arriving driver and the pit lane.
        float number=float(29-bay);
        auto board=[&](V3 p,V3 r,V3 n,SurfaceStyle base) {
            V3 h=up*.39f;
            m.quad(p-r-h,p+r-h,p+r+h,p-r+h,base,n,{number+.002f,0},{number+.998f,1});
        };
        block(1.06f,3.51f,-2.69f,1.52f,.84f,.18f,charcoal);
        board(root+R*1.06f+up*3.51f-F*2.787f,R*.709f,-F,{PitNumber,0x183667});
        board(root+R*1.06f+up*3.51f-F*2.593f,-R*.709f,F,{PitNumber,0x183667});
        if((bay+15)%3==1) {
            // Overhead hose boom, feed cables and wheeled service cabinet.
            block(1.56f,1.88f,2.31f,.186f,3.81f,.183f,dark);
            block(4.23f,3.69f,2.31f,5.61f,.217f,.31f,bay%2?blue:scarlet);
            auto at=[&](float x,float y,float z){return root+R*x+up*y+F*z;};
            m.beam(at(1.56f,2.39f,2.31f),at(4.64f,3.69f,2.31f),.1f,.127f,steel);
            for(int n=0;n<9;++n) {
                auto loop=[&](float u) {
                    return at(6.22f-.54f*std::sin(u*pi*.96f),3.61f-1.986f*u,2.31f-.18f*u);
                };
                m.beam(loop(n/9.f),loop((n+1)/9.f),.043f,.04f,dark);
            }
            block(2.77f,.66f,1.22f,.92f,1.25f,2.61f,charcoal);
            for(int n=0;n<5;++n)
                block(3.248f,.33f+n*.21f,1.22f,.07f,.144f,2.43f,bay%2?steel:scarlet);
            block(2.8f,1.30f,1.22f,1.07f,.078f,2.71f,steel);
            block(2.63f,1.69f,1.22f,.103f,.56f,1.21f,dark);
        }
        // Box lights and vents break up the closed shutters.
        for(float t:{-1.57f,1.57f}) {
            block(.375f,4.08f,t,.39f,.094f,1.95f,dark);
            block(.42f,4.015f,t,.29f,.04f,1.79f,canopy);
        }
        auto post=root-F*3.f;
        m.beam(post+R*1.06f+up*4.65f,post+R*3.28f+up*11.87f,.19f,.235f,canopy);
        if((bay+15)%3==0) {
            auto base=root+up*12.01f+R*2.2f;
            m.tube(base,base+up*4.27f,.045f,steel,7);
            m.patch(12,4,[&](float u,float v) {
                return base+V3{2.47f*u,2.95f+1.21f*v-.18f*u,.67f*u+.104f*std::sin(8*u+bay+v)};
            },south,{Flag,bay%2?0xD53929u:0x194B8Bu});
        }
        if((bay+15)%6==5) m.finish();
    }
    m.finish();
    auto station=track.at(94);
    Basis b(station);
    V3 base=station.world(-32);
    for(int j=0;j<4;++j) {
        auto y=12.f+3.44f*j;
        b.box(m,base+up*(y+1.591f),16.3f+j*.6f,3.3f,19.f+j*.43f,window);
        b.box(m,base+up*(y+3.311f),18.1f+j*.6f,.365f,20.f+j*.43f,canopy);
        for(int i=-4;i<=4;++i)
            b.box(m,base+up*(y+1.6f)+b.forward*i*2.38f+b.right*(8.27f+j*.3f),.24f,3.12f,.196f,steel);
    }
    b.box(m,base+up*26.98f,12.6f,3.1f,16.78f,concrete);
    for(float side:{-1.f,1.f}) {
        auto anchor=base+up*28.48f+b.forward*6.f*side;
        m.tube(anchor,anchor+up*8.74f,.116f,steel,7);
        m.tube(anchor+up*6.2f,anchor+up*7.92f,.249f,canopy,9);
    }
    m.finish();
}

void stands(SectorBuilder& m,const Track& track) {
    // Staging for a private test day. Moulded shells, aisle railings, a
    // suspended canopy and an empty press gallery along the pit straight.
    Random rng{0x41503631u};
    constexpr SurfaceStyle back{Matte,0x353E49}, trim{Matte,0xDAE2E6};
    for(int i=-3;i<=6;++i) {
        Station s=track.at(i*26.f);
        Basis b(s);
        auto v=[&](float x,float h,float z){return s.world(15)+b.right*x+up*h+b.forward*z;};
        b.box(m,v(-.18f,.36f,0),.41f,1.91f,25.9f,back);
        b.box(m,v(10.77f,3.13f,0),.4f,9.12f,25.9f,back);
        for(int j=0;j<15;++j) {
            float x=j*.78f,y=j*.45f+1.15f;
            b.box(m,v(x,y,0),.82f,.453f,25.9f,concrete);
            for(float side:{-1.f,1.f}) {
                b.box(m,v(x+.186f,y+.33f,12.28f*side),.419f,.215f,1.35f,trim);
                b.box(m,v(x-.346f,y+.232f,12.28f*side),.094f,.023f,1.32f,gold);
                if(j%3==0)
                    m.beam(v(x,y+.22f,side*11.53f),v(x,y+1.24f,side*11.53f),.061f,.062f,steel);
            }
        }
        for(float side:{-1.f,1.f}) {
            float z=side*11.53f;
            m.beam(v(-.23f,2.26f,z),v(11.06f,8.77f,z),.07f,.068f,trim);
            m.beam(v(-.23f,1.75f,z),v(11.06f,8.26f,z),.044f,.046f,steel);
            auto a=v(-.5f,.06f,12.8f*side),c=v(11.04f,7.74f,12.8f*side);
            m.quad(a,c,c-up*8.09f,a-up*.47f,back,b.forward*side);
        }
        for(int k=-2;k<=2;++k) {
            auto z=k*6.35f;
            m.beam(v(10,-1,z),v(10,12,z),.286f,.29f,steel);
            m.beam(v(10,8.68f,z),v(-2.52f,10.31f,z),.177f,.2f,trim);
            m.beam(v(10,12.02f,z),v(-2.52f,10.03f,z),.18f,.18f,steel);
            m.beam(v(2.91f,0,z),v(2.91f,3.13f,z),.24f,.26f,dark);
            for(int n=0;n<11;++n) {
                float x=2.1f+n*.713f,next=x+.713f;
                auto rib=[&](float d,bool top){return v(d,top?10.43f+.153f*d:9.98f-.13f*d,z);};
                m.beam(rib(x,n%2),rib(next,n%2==0),.08f,.087f,steel);
            }
        }
        for(int k=0;k<8;++k)
            b.box(m,v(k*1.84f-1.75f,10.11f+.253f*k,0),.116f,.195f,25.86f,steel);
        m.orientedBox(v(5.27f,11.3f,0),b.right*7.98f+up*1.1f,up*.154f,b.forward*12.94f,canopy);
        b.box(m,v(-2.7f,10.12f,0),.172f,.77f,25.94f,blue);
        b.box(m,v(-2.71f,9.708f,0),.18f,.066f,25.94f,gold);
        for(float z:{-8.1f,0.f,8.1f})
            sign(m,v(-2.805f,10.107f,z),-b.forward*2.34f,up*.342f,-b.right,Bathurst,blue.color);
        // South-facing edge and roof safety rail.
        for(float h:{1.94f,2.33f,12.95f}) {
            float x=h>10?13.f:-.57f;
            m.beam(v(x,h,-12.94f),v(x,h,12.94f),.071f,.068f,trim);
        }
        for(int j=-6;j<=6;++j) {
            m.beam(v(-.57f,1.27f,j*2.f),v(-.57f,2.34f,j*2.f),.056f,.052f,trim);
            m.beam(v(13,12.35f,j*2.f),v(13,12.95f,j*2.f),.07f,.07f,steel);
        }
        m.finish(0,1300);
        auto first=m.batches.size();
        for(int lod=0;lod<2;++lod) {
            for(int row=0;row<15;++row) {
                float x=row*.78f,y=row*.45f+1.376f;
                bool band=row==4 || row==10;
                if(lod) {
                    auto flat=SurfaceStyle{Matte,band?0xABBDCBu:0x30628Du};
                    m.quad(v(x-.23f,y+.18f,-11.37f),v(x-.23f,y+.18f,11.37f),
                           v(x+.38f,y+.751f,11.37f),v(x+.38f,y+.751f,-11.37f),flat,up*.45f-b.right);
                    continue;
                }
                b.box(m,v(x+.1f,y+.18f,0),.24f,.32f,22.7f,back);
                for(int k=0;k<42;++k) {
                    float z=(k-20.5f)*.543f;
                    U32 colors[]={0x247AB6,0x235889,0x194F80,0x3A7AA5,0x3081B3,0x466780};
                    SurfaceStyle shell{Matte,band?(rng()>.5f?0xBCD2DAu:0xDBE6EBu):colors[int(rng()*6)%6]};
                    auto p=[&](float a,float h,float across){return v(x+a,y+h,z+across);};
                    m.quad(p(-.217f,.383f,-.229f),p(-.217f,.383f,.229f),
                           p(.23f,.321f,.226f),p(.23f,.321f,-.226f),shell,up);
                    m.quad(p(.23f,.321f,-.226f),p(.23f,.321f,.226f),
                           p(.328f,.758f,.197f),p(.328f,.758f,-.197f),shell,-b.right+up*.27f);
                    m.quad(p(.328f,.758f,-.197f),p(.328f,.758f,.197f),
                           p(.361f,.778f,.181f),p(.361f,.778f,-.181f),shell,up);
                    m.quad(p(-.222f,.312f,-.219f),p(-.222f,.312f,.219f),
                           p(-.217f,.383f,.229f),p(-.217f,.383f,-.229f),shell,-b.right);
                }
            }
            m.finish(lod?164.f:0.f,lod?650.f:164.f);
        }
        unify(m.batches[first],m.batches[first+1]);
    }
}

void gridAndSigns(SectorBuilder& m,const Track& t) {
    for(int j=0;j<2;++j) for(int i=0;i<36;++i) {
        float x=-6.48f+i*.36f;
        auto a=t.at(j*.36f),b=t.at((j+1)*.36f);
        m.quad(a.world(x,.016f),a.world(x+.36f,.016f),b.world(x+.36f,.016f),b.world(x,.016f),
               (i+j)%2?white:charcoal,a.normal());
    }
    for(int j=0;j<23;++j) {
        float d=-8.3f-j*5.61f;
        auto a=t.at(d),b=t.at(d-1.65f);
        float x=j%2?3.4f:-3.4f;
        auto line=[&](float from,float to,float l,SurfaceStyle style){
            auto c=t.at(d-l);
            m.quad(a.world(from,.014f),a.world(to,.014f),c.world(to,.014f),c.world(from,.014f),style,a.normal());
        };
        line(x-1.27f,x+1.27f,.133f,white);
        for(float sign:{-1.f,1.f}) line(x+1.19f*sign,x+1.27f*sign,1.16f,white);
        m.quad(b.world(x-.22f,.014f),b.world(x+.22f,.014f),t.at(d-1.78f).world(x+.22f,.014f),
               t.at(d-1.78f).world(x-.22f,.014f),gold,b.normal());
    }
    m.finish();
    for(int bend:{0,1,2,5,8,9,10,17,20,22}) {
        auto apex=t.turns()[bend].apex;
        float side=t.at(apex).curvature>0?-1.f:1.f;
        for(int i=0;i<3;++i) {
            auto s=t.at(apex-(i+1)*50.f);
            Basis basis(s);
            auto p=s.world(side*(s.boundary(side)+.66f),2.22f);
            basis.box(m,p,1.92f,1.17f,.14f,charcoal);
            m.tube(p-2.91f*up,p,.063f,steel,7);
            V3 x=basis.right*.898f,y=up*.526f,center=p-basis.forward*.077f;
            m.quad(center-x+y,center+x+y,center+x-y,center-x-y,{DistanceBoard,0xF4F1ED},
                   -basis.forward,{i+.001f,0},{i+.999f,1});
        }
        m.finish();
    }
    for(float d:{-78.f,22.f,148.f,292.f,463.f,678.f,853.f,1228.f,1327.f,1450.f,2033.f,
                 2510.f,2695.f,3010.f,3230.f,3815.f,4115.f,4760.f,5068.f,5421.f,5623.f,5980.f}) {
        auto s=t.at(d);
        Basis basis(s);
        V3 r=basis.right,p=s.world(s.rightWall+1.6f);
        m.tube(p-up,p+up*10.8f,.101f,steel,8);
        m.beam(p+up*10.71f,p+up*11.31f-r*4.03f,.21f,.14f,dark);
        m.beam(p+up*8.89f,p+up*11.06f-r*2.67f,.128f,.107f,steel);
        basis.box(m,p+up*11.26f-r*3.92f,1.61f,.251f,.87f,charcoal);
        m.finish();
    }
    bridge(m,t.at(0),Bathurst,blue,true);
    bridge(m,t.at(438),MountainStraight,charcoal);
    bridge(m,t.at(3120),Skyline,blue);
    bridge(m,t.at(4022),Conrod,scarlet);
    bridge(m,t.at(5030),Chase,blue);
    bridge(m,t.at(5868),Bathurst,charcoal);
}

void escarpment(SectorBuilder& m,const Ground& ground) {
    Random rng{0xABA94856u};
    struct Escarpment {float start,end,side,height;};
    constexpr Escarpment banks[]={{1580,1952,-1,7.2f},{1970,2366,1,5.12f},{2390,2500,1,3.56f},
        {2620,2710,1,3.14f},{3160,3417,1,4.18f},{3618,3840,1,5.2f},{3900,4000,-1,3.28f}};
    for(auto [start,end,side,height]:banks) {
        auto ribbon=[&](float s,float layer) {
            auto st=ground.track.at(s);
            float f=saturate(std::min(s-start,end-s)*.049f);
            float relief=std::sin(s*.55f+layer)+.27f*std::cos(2.4f*s+layer*3.4f)+.17f*std::sin(4.6f*s);
            float base=st.boundary(side)+.59f;
            float x=base+layer*(2.81f+relief*.43f+.36f*std::sin(s*.283f+layer*12));
            float z=height*f*(.93f+.041f*relief+.13f*std::sin(.14f*s))*layer;
            auto p=st.world(x*side,z-.69f);
            if(layer>1) {
                float t=saturate((layer-1)*.5f);
                p=st.world((x+t*8.f)*side,z/layer-.69f);
                p.y=std::lerp(p.y,ground.height(horizontal(p))-.55f,t);
            }
            return p;
        };
        int steps=int((end-start)/.483f);
        for(int i=0;i<steps;++i) {
            auto a=start+(end-start)*i/steps,b=start+(end-start)*(i+1)/steps;
            constexpr float layers[]={0,.17f,.29f,.42f,.46f,.64f,.78f,.92f,1.f,1.48f,2.f,3.f};
            for(unsigned k=1;k<std::size(layers);++k) {
                auto v0=layers[k-1],v1=layers[k];
                auto p=ribbon(a,v0),q=ribbon(b,v0),u=ribbon(b,v1),v=ribbon(a,v1);
                auto n=unit(simd_cross(q-p,v-p))*(-side);
                if(n.y<-.1f && v0>=1.f) n=-n;
                auto material=v0<1?SurfaceStyle{Sandstone,0x967B5D}:SurfaceStyle{Pasture,0x7E814B};
                m.quad(p,q,u,v,material,n,{a,v0*height},{b,v1*height});
            }
            auto crest=ribbon(a,1.07f);
            if(rng()<.63f) {
                float h=.51f+rng()*rng()*1.64f;
                shrub(m,crest-up*.18f,h,h*.76f,rng);
            }
            if(i%4==0 && rng()<.67f) {
                auto p=ribbon(a,1.65f+rng());
                float h=1.2f+2.7f*rng();
                shrub(m,p-up*.49f,h,h*.59f,rng);
            }
            if(i%90==89) m.finish(0,910);
        }
        m.finish(0,910);
    }
}

void shelters(SectorBuilder& m,const Track& t) {
    struct Post {float d,side;Legend legend;};
    for(auto post:{Post{256,1,Bathurst},Post{1354,-1,MountainStraight},Post{1770,1,Cutting},
                   Post{2210,-1,Bathurst},Post{3003,1,Skyline},Post{3280,-1,Esses},
                   Post{3848,1,Conrod},Post{4200,1,Conrod},Post{5380,1,Chase},Post{5940,-1,PitLane}}) {
        auto s=t.at(post.d);
        Basis b(s);
        V3 base=s.world(post.side*(s.boundary(post.side)+4.9f));
        // Extend the concrete footing into the slope on either side of Skyline.
        b.box(m,base-up*1.47f,5.58f,6.38f,4.11f,{Matte,0x7D7A71});
        b.box(m,base+up*1.75f,6.33f,.39f,4.7f,canopy);
        for(float r:{-1.f,1.f}) for(float f:{-1.f,1.f}) {
            auto corner=base+b.right*2.8f*r+b.forward*1.98f*f;
            m.beam(corner+up,corner+up*4.85f,.145f,.175f,steel);
        }
        b.box(m,base+up*2.37f,5.97f,.98f,4.35f,blue);
        b.box(m,base+up*2.89f,6.13f,.12f,4.49f,gold);
        b.box(m,base+up*3.77f,5.55f,1.84f,3.91f,window);
        b.box(m,base+up*4.62f,6.41f,.19f,4.97f,dark);
        b.box(m,base+up*4.8f,7.06f,.23f,5.15f,canopy);
        for(float side:{-1.f,1.f}) {
            for(int j=-2;j<3;++j)
                b.box(m,base+up*3.75f+b.forward*1.99f*side+b.right*(1.28f*j),.089f,1.68f,.079f,steel);
            for(int j=-1;j<2;++j)
                b.box(m,base+up*3.75f+b.right*2.79f*side+b.forward*(1.26f*j),.09f,1.68f,.078f,steel);
            sign(m,base+up*2.36f-b.forward*(side*2.183f),b.right*(2.86f*side),
                 up*.443f,-b.forward*side,post.legend,blue.color);
        }
        auto aerial=base+up*4.9f+b.right*2.09f*post.side+b.forward;
        m.tube(aerial,aerial+up*2.65f,.044f,dark,6);
        m.tube(aerial+up*2.24f,aerial+up*2.74f,.063f,canopy,6);
        b.box(m,aerial-b.forward*1.4f+up*.25f,1.46f,.53f,1.07f,steel);
        b.box(m,aerial-b.forward*1.94f+up*.25f,1.23f,.32f,.034f,dark);
        m.finish();
    }
}
}

Scenery bathurst(const Track& track,const std::filesystem::path& assets) {
    SectorBuilder m;
    m.mesh.vertices.reserve(1570000);
    m.mesh.indices.reserve(3750000);
    Ground field(track,assets);
    auto ridges=valley(m,field);
    carriageway(m,track);
    barriers(m,track);
    garages(m,track);
    stands(m,track);
    gridAndSigns(m,track);
    escarpment(m,field);
    shelters(m,track);
    landmarks(m,field);
    bushland(m,field);
    m.finish();
    m.mesh.validate();
    return {std::move(m.mesh),std::move(m.batches),0,ridges,std::move(field.cover)};
}
}
