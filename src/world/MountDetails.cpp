#include "BathurstLand.hpp"
#include "Foliage.hpp"

namespace autodromo::landscape {
// Plants are three intersecting sprays with independent inclination. Their
// alpha masks and animation share the last row of the foliage atlas.
void shrub(Builder& m,V3 foot,float height,float spread,Random& rng) {
    constexpr U32 colours[]={0x66713F,0x5C693F,0x3F5238,0x7F804B,0x7C7846,0x505E39};
    auto tint=colours[int(rng()*std::size(colours))];
    float theta=rng()*pi;
    for(int j=0;j<3;++j) {
        float angle=theta+j*2.0943951f;
        auto normal=V3{std::sin(angle),0,std::cos(angle)};
        auto span=V3{normal.z,0,-normal.x}*spread*(.86f+.41f*rng());
        auto top=foot+up*height*(.84f+.29f*rng())+normal*(spread*.59f);
        float variation=rng();
        auto uv=Foliage::spray(variation<.72f?Spray::scrub:Spray::oak,(j&1)!=0);
        m.quad(foot-span,foot+span,top+span,top-span,{Bough,tint},unit(normal+up*.55f),
               uv.root,uv.tip);
    }
}

namespace {
constexpr SurfaceStyle graphite{Matte,0x364048}, wood{Matte,0x837361}, cream{Matte,0xDACBB7};
constexpr SurfaceStyle slate{Matte,0x526475}, zinc{Rail,0x97A1A4};
constexpr SurfaceStyle lowGlass{BuildingGlass,0x234252}, bronze{Matte,0x826958};

struct Plot {
    Basis axes;
    V3 base;
    V3 at(float x,float y,float z) const {return base+axes.right*x+up*y+axes.forward*z;}
    void block(Builder& m,float x,float y,float z,float w,float h,float d,SurfaceStyle surface) const {
        axes.box(m,at(x,y,z),w,h,d,surface);
    }
};
Plot plot(const Ground& field,float station,float across,float turn=0) {
    auto s=field.track.at(station);
    Basis b{s};
    auto p=s.at(across);
    float angle=std::atan2(b.forward.z,b.forward.x)+degrees(turn);
    b.forward={std::cos(angle),0,std::sin(angle)};
    b.right=simd_cross(b.forward,up);
    return {b,xz(p,field.surface(p))};
}

// A stepped hotel facing the track at the exit of The Chase. The balcony
// pattern and plan are original, with no branding or third-party geometry.
void hotel(SectorBuilder& m,const Ground& field) {
    auto p=plot(field,5724,73);
    auto R=p.axes.right,F=p.axes.forward;
    constexpr float bay=5.3f;
    Random rand{0x40FF4301};
    p.block(m,2,-1.73f,0,31.1f,9.1f,135.5f,bronze);
    p.block(m,1,2.91f,0,32.61f,.58f,136.8f,canopy);
    p.block(m,6,6.71f,0,19.5f,9.5f,128.83f,cream);
    for(int i=-12;i<=12;++i) {
        float z=i*bay;
        float x=.105f*std::abs(i)+1.47f*(std::abs(i)/4)-9.1f;
        int floors=std::abs(i)<5?5:4;
        for(int l=0;l<floors;++l) {
            float h=3.25f+l*3.16f;
            p.block(m,x+8,h+1.5f,z,15.99f,3.24f,bay+.02f,cream);
            p.block(m,x-.06f,h+1.44f,z,.19f,2.92f,bay-.59f,lowGlass);
            if(rand()<.62f)
                p.block(m,x-.177f,h+1.44f,z+1.34f,.04f,2.83f,1.91f,rand()<.5f?bronze:cream);
            for(int k=-1;k<=1;++k)
                p.block(m,x-.22f,h+1.5f,z+1.09f*k,.08f,2.87f,.08f,slate);
            p.block(m,x-1.21f,h+1.56f,z+2.52f,2.57f,3.23f,.21f,cream);
            p.block(m,x-2.6f,h+.56f,z,.081f,.9f,bay-.17f,{BuildingGlass,0x576F70});
            p.block(m,x-2.6f,h+1.08f,z,.109f,.091f,bay+.01f,graphite);
            p.block(m,x-1.27f,h,z,3.3f,.26f,bay+.04f,canopy);
        }
        float h=3.25f+floors*3.16f;
        p.block(m,x+6.62f,h,z,19.75f,.47f,bay+.14f,canopy);
        p.block(m,x+7,h+.31f,z,18.51f,.27f,bay+.11f,graphite);
        if(i%4==1) p.block(m,x+8.1f,h+1.3f,z,4.7f,2.3f,4.17f,slate);
        p.block(m,-13.57f,.16f,z,.31f,4.19f,bay-.62f,lowGlass);
        p.block(m,-14.35f,-.64f,z+bay*.5f,.54f,6.35f,.46f,cream);
        if(i%6==0) m.finish(0,3600);
    }
    // Both ends are visible from the circuit. Recessed stair glazing and
    // continuous slab edges follow the same storey heights as the terraces.
    for(float end:{-1.f,1.f}) {
        auto atEnd=[&](float x,float y,float z,float w,float h,float depth,SurfaceStyle style) {
            p.block(m,x,y,end*z,w,h,depth,style);
        };
        atEnd(-1.61f,9.61f,66.42f,2.72f,12.46f,.53f,lowGlass);
        atEnd(-1.61f,15.78f,66.45f,3.13f,.32f,1.21f,canopy);
        for(int k=0;k<4;++k) {
            float h=3.25f+k*3.16f;
            atEnd(6.33f,h+1.64f,66.39f,10.62f,1.68f,.31f,lowGlass);
            atEnd(6.33f,h+2.63f,66.69f,11.07f,.21f,.98f,bronze);
            atEnd(4.07f,h,66.72f,18.4f,.27f,.98f,canopy);
            for(int l=0;l<=5;++l)
                atEnd(1.10f+l*2.09f,h+1.57f,66.63f,.19f,2.28f,.29f,cream);
        }
        for(int j=0;j<=2;++j)
            atEnd(-2.91f+j*1.31f,9.5f,66.76f,.11f,12.35f,.22f,zinc);
        atEnd(-.1f,.81f,68.12f,24.6f,3.91f,1.02f,lowGlass);
        atEnd(-.1f,2.79f,70.55f,26.04f,.47f,6.09f,bronze);
        for(int j=-2;j<=2;++j)
            atEnd(j*5.63f,-.61f,72.44f,.48f,6.7f,.53f,cream);
        m.finish(0,1800);
    }
    for(int i=-11;i<=11;++i) {
        float z=i*bay;
        for(int level=0;level<3;++level) {
            float y=4.45f+level*3.03f;
            p.block(m,15.81f,y,z,.41f,1.61f,bay-.81f,lowGlass);
            p.block(m,15.98f,y+.97f,z,.93f,.19f,bay+.01f,cream);
        }
        p.block(m,16.01f,7.02f,z+2.39f,.51f,8.73f,.24f,slate);
    }
    m.finish(0,1500);
    p.block(m,-13.81f,8.51f,0,3.2f,18.4f,9.86f,bronze);
    p.block(m,-15.76f,11.07f,0,1.1f,17.93f,7.91f,lowGlass);
    p.block(m,-14.98f,20.31f,0,8.72f,.76f,13.51f,canopy);
    for(int i=-3;i<=3;++i)
        p.block(m,-16.41f,10.88f,i*1.18f,.24f,18.55f,.17f,cream);
    for(int j=-6;j<=6;++j) {
        V2 t=horizontal(p.base-R*(21.f+2.8f*rand())+F*(j*10.f));
        float h=field.surface(t)-.15f;
        for(int i=0;i<5;++i)
            shrub(m,xz(t,h)+F*(i-2)*1.7f,2.81f+rand(),1.6f,rand);
    }
    m.finish(0,3500);
}

void farm(SectorBuilder& m,const Ground& field,float distance,float side,float yaw,Random& rng) {
    auto p=plot(field,distance,side,yaw);
    constexpr U32 roofs[]={0x8E6256,0x637479,0x716358,0x6D7970,0xA49E93};
    SurfaceStyle roof{Matte,roofs[int(rng()*std::size(roofs))]};
    auto walls=rng()>.55f?cream:SurfaceStyle{Matte,0xC09E81};
    float face=side<0?1:-1;
    float depth=7+rng()*6,width=4.36f+rng()*1.7f;
    p.block(m,0,-1.8f,0,2*width,10.4f,2*depth,walls);
    for(float sign:{-1.f,1.f}) {
        auto origin=p.at(sign*width*.5f,4.07f,0);
        m.orientedBox(origin,p.axes.right*(width*.5f+.52f)-up*sign*.829f,up*.12f,p.axes.forward*(depth+.72f),roof);
        auto a=p.at(-width,3.33f,sign*depth),b=p.at(width,3.33f,sign*depth);
        auto c=p.at(0,4.96f,sign*depth);
        auto n=p.axes.forward*sign;
        m.tri(m.vertex(a,n,walls),m.vertex(b,n,walls),m.vertex(c,n,walls));
    }
    p.block(m,face*(width+.06f),1.37f,0,.23f,2.92f,1.72f,wood);
    p.block(m,face*(width+1.29f),2.87f,0,3.06f,.19f,depth*1.89f,roof);
    p.block(m,0,2.92f,-depth*.61f,1.22f,5.44f,1.03f,bronze);
    for(int j=-2;j<=2;++j) {
        float z=j*depth*.42f;
        p.block(m,face*(width+2.62f),-.32f,z,.15f,6.31f,.16f,canopy);
        if(j) p.block(m,face*(width+.03f),1.81f,z,.19f,1.41f,2.32f,lowGlass);
    }
    if(rng()<.59f) {
        auto root=p.at(-face*2.1f,0,-depth-3.84f);
        root.y=field.surface(horizontal(root));
        m.tube(root-up*1.24f,root+up*3.63f,2.73f,zinc,13);
        m.tube(root+up*3.59f,root+up*3.79f,2.85f,slate,13);
    }
}

void district(SectorBuilder& m,const Ground& field) {
    Random rng{0x03DC391A};
    struct Address { float station,offset,angle; };
    constexpr Address farms[]={{362,82,27},{517,-72,-6},{581,91,13},{747,39,-4},{872,-84,17},
        {1093,56,6},{1268,-53,-19},{1321,78,12},{1540,-45,-16},{2331,-71,34},
        {2685,-36,-7},{2930,56,21},{4175,86,8},{4232,-38,7},{4321,63,-10},{4473,118,7},
        {4610,-74,24},{4737,53,-23},{4908,-81,3},{5014,65,26},{5168,-93,-2},{5934,95,-11}};
    for(auto [d,offset,angle]:farms) {
        farm(m,field,d,offset,angle,rng);
        m.finish(0,2500);
    }
    // Non-contiguous rows of low vines on the two lower hillsides.
    for(auto [d,offset,angle]:{Address{965,104,13},Address{4662,-142,7},Address{812,-173,-31},
                              Address{4350,125,-19},Address{1336,-136,14}}) {
        auto p=plot(field,d,offset,angle);
        for(int j=-11;j<=11;++j) {
            bool omit=(j==5 || j==-6);
            for(int k=-23;k<=23 && !omit;++k) {
                auto point=horizontal(p.at(j*3.24f,0,k*2.85f));
                float gap;
                field.height(point,&gap);
                auto y=field.surface(point);
                if(gap<16.f) continue;
                auto a=xz(point,y-.17f);
                auto radius=p.axes.forward*1.87f;
                float h=1.56f+.46f*rng();
                auto uv=Foliage::spray(Spray::scrub,rng()<.5f);
                m.quad(a-radius,a+radius,a+radius+up*h,a-radius+up*h,{Bough,0x5D6738},
                       unit(p.axes.right+up*.84f),uv.root,uv.tip);
                if(k%5==2) p.axes.box(m,a+up*.58f,.116f,1.96f,.104f,wood);
            }
        }
        m.finish(0,950);
    }
}
}
namespace {
struct Verge {
    float from,to,side;
};
void wires(SectorBuilder& m,const Ground& field) {
    // Parallel conductors use a parabola per span. Each ribbon has a vertical
    // and a horizontal facet so that the cable is visible from both straights.
    for(auto [a,b,side]:{Verge{431,1418,1},Verge{3989,5080,-1},Verge{5582,5997,-1}}) {
        V3 last{},axis{};
        int spans=int(std::ceil((b-a)/52.f));
        for(int j=0;j<=spans;++j) {
            auto s=field.track.at(std::lerp(a,b,float(j)/spans));
            Basis t(s);
            auto pt=s.at((s.boundary(side)+6.41f)*side);
            auto base=xz(pt,field.surface(pt));
            V3 top=base+up*10.21f;
            m.tube(base-up*1.38f,top+up*.55f,.159f,{Matte,0x776451},7);
            t.box(m,top,3.78f,.224f,.168f,wood);
            for(float d:{-1.62f,-.5f,1.62f}) {
                V3 current=top+t.right*d;
                m.tube(current,current+up*.35f,.11f,slate,6);
                m.tube(current+up*.191f,current+up*.301f,.151f,zinc,6);
                if(j==0) continue;
                V3 prev=last+axis*d;
                auto line=[&](float u) {
                    return prev+(current-prev)*u+up*(.348f-3.67f*u*(1.f-u));
                };
                for(int k=0;k<9;++k) {
                    auto p=line(k/9.f),q=line((k+1)/9.f);
                    V3 ribbon=t.right*.014f,rise=up*.014f;
                    m.quad(p-ribbon,q-ribbon,q+ribbon,p+ribbon,graphite,up);
                    m.quad(p-rise,q-rise,q+rise,p+rise,graphite,-side*t.right);
                }
            }
            last=top;
            axis=t.right;
            if(j%3==2) m.finish(0,820);
        }
        m.finish(0,820);
    }
}

void fences(SectorBuilder& m,const Ground& field) {
    Random rng{0x0041BA34};
    constexpr Verge rows[]={{246,349,-1},{283,436,1},{501,748,-1},{820,1237,-1},{441,947,1},
        {988,1422,1},{1592,1847,1},{2178,2441,-1},{2564,2982,-1},{2813,3150,1},
        {3982,4315,1},{4397,4902,1},{4110,4678,-1},{4722,5063,-1},{5095,5408,1},
        {5622,5918,-1},{5612,5981,1}};
    for(auto [a,b,side]:rows) {
        bool painted=a<450 || a>5100 || (a>2800 && a<4200);
        auto finish=painted?SurfaceStyle{Matte,0xE8E3D6}:wood;
        V3 prior{};
        int count=int((b-a)/4.34f);
        float setback=6.f+rng()*9.f;
        for(int j=0;j<=count;++j) {
            auto st=field.track.at(std::lerp(a,b,float(j)/count));
            Basis t(st);
            auto g=st.at(side*(st.boundary(side)+setback));
            auto p=xz(g,field.surface(g));
            t.box(m,p+up*.21f,.178f,2.39f,.184f,finish);
            if(j>0) {
                for(float h:{.56f,1.11f}) {
                    auto off=up*h-t.right*side*.097f;
                    m.beam(prior+off,p+off,.071f,.13f,finish);
                }
            }
            if(j%24==23) m.finish(0,580);
            prior=p;
        }
        m.finish(0,580);
    }
}

void verges(SectorBuilder& m,const Ground& field) {
    Random rng{0x505121FE};
    for(int j=0;j<78;++j) {
        for(int k=0;k<109;++k) {
            float d=j*79+(k+rng())*(79.f/109);
            if(d<215 || d>6060) continue;
            auto s=field.track.at(d);
            for(float side:{-1.f,1.f}) {
                bool summit=d>3100 && d<3970;
                if(summit && side<0) continue;
                bool thicket=(d>1461 && d<3190);
                float clumps=.5f+.5f*std::sin(.127f*d+4.7f*side)*std::sin(.057f*d);
                if(rng()>(thicket?.39f:.13f)+.55f*clumps) continue;
                auto p=s.at(side*(s.boundary(side)+1.08f+8.8f*rng()));
                float gap;
                field.height(p,&gap);
                if(gap<1.46f) continue;
                auto foot=xz(p,field.surface(p)-.21f);
                auto h=.58f+(.41f+rng()*rng())*clumps*(thicket?4.67f:2.14f);
                float spread=std::min(h*(.62f+rng()*.35f),(gap-.56f)*.52f);
                shrub(m,foot,std::min(h,spread*2.25f),spread,rng);
            }
        }
        m.finish(0,287.f);
    }
    // Alternating tufts lean along the rail, with a few slender stalks
    // crossing in front to give the short grass depth at wheel height.
    for(auto [a,b,side]:{Verge{485,1289,-1},Verge{4225,4998,1}}) {
        constexpr U32 shades[]={0x706437,0x867345,0x796D41,0x605A33,0x85764B};
        float group=a;
        for(float d=a;d<b;d+=.34f+.28f*rng()) {
            auto st=field.track.at(d);
            float strip=st.boundary(side)-st.width-2.2f;
            if(strip<.72f) continue;
            float margin=.36f+rng()*std::min(1.29f,strip-.72f);
            float x=side*(st.boundary(side)-margin);
            V3 foot=st.world(x,Track::elevation(x,st.width)-.026f);
            auto dir=xz(st.forward,st.grade);
            auto across=xz(rightOf(st.forward),st.bank);
            float wave=.5f+.5f*std::sin(.61f*d)*std::sin(.17f*d);
            float height=.092f+wave*(.095f+.175f*rng());
            auto span=(dir+across*(rng()-.5f)*1.49f)*(.23f+.18f*rng());
            auto rise=up*height+dir*(.082f*rng());
            auto uv=Foliage::spray(Spray::grass,rng()<.5f);
            auto normal=unit(up*.76f-side*across);
            m.quad(foot-span,foot+span,foot+span+rise,foot-span+rise,
                   {Bough,shades[int(5*rng())]},normal,uv.root,uv.tip);
            for(int i=0;i<2;++i) {
                float tilt=rng()-.3f;
                auto root=foot+span*(2*rng()-1);
                auto tip=root+dir*tilt*.22f+up*height*(.59f+.49f*rng());
                auto stroke=(dir+across*.48f)*(.008f+.011f*rng());
                auto material=SurfaceStyle{Matte,shades[int(5*rng())]|0xE6000000u};
                auto n=unit(normal+.7f*tilt*dir);
                U32 l=m.vertex(root-stroke,n,material),r=m.vertex(root+stroke,n,material);
                material.color&=0xffffffu;
                m.tri(l,r,m.vertex(tip,n,material));
            }
            if(d-group>=69) {m.finish(0,141);group=d;}
        }
        m.finish(0,141);
    }
}
}
void landmarks(SectorBuilder& m,const Ground& field) {
    hotel(m,field);
    district(m,field);
    wires(m,field);
    fences(m,field);
    verges(m,field);
}
}
