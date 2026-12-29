#include "Course.hpp"
#include "Foliage.hpp"

namespace autodromo::landscape {
namespace {
constexpr SurfaceStyle slate{WallPaint,0x212731},roof{WallPaint,0xA82A21};
constexpr SurfaceStyle whiteMetal{WallPaint,0xE7E7E0},ruby{WallPaint,0xBC1827},yellow{WallPaint,0xF4CB20};
constexpr SurfaceStyle glass{BuildingGlass,0x375466},bars{Rail,0x83898F};
constexpr U32 racingBlack=0x1E2530;
void edgeProtection(SectorBuilder& m,const Track& t) {
    auto st=t.stations();
    for(unsigned i=0;i<st.size();++i) {
        auto& a=st[i];
        auto& b=st[(i+1)%st.size()];
        float s=a.distance,end=s+t.spacing();
        bool pits=(s>6740 || s<160);
        bool historic=s>355 && s<781;
        bool straight=(s>1320 && s<2060) || (s>5100 && s<5600) || (s>6150 && s<6410);
        for(float side:{-1.f,1.f}) {
            auto A=[&](float x,float y){return a.world(side*(a.boundary(side)+x),y);};
            auto B=[&](float x,float y){return b.world(side*(b.boundary(side)+x),y);};
            V3 n=xz(-side*rightOf(a.forward));
            auto band=[&](float x0,float y0,float x1,float y1,SurfaceStyle style) {
                m.quad(A(x0,y0),B(x0,y0),B(x1,y1),A(x1,y1),style,
                       unit(n*(y1-y0)+up*(x1-x0)),{s,y0},{end,y1});
            };
            bool wall=(pits || historic) && side>0;
            if(wall || (pits && side<0)) {
                band(.025f,-1.62f,.025f,1.05f,concrete);
                band(.025f,1.05f,.49f,1.05f,whiteMetal);
                band(.49f,1.05f,.49f,-.67f,concrete);
                if(side<0 || (i/10)%5!=0) {
                    band(.01f,.26f,.01f,1.02f,slate);
                    band(.01f,.12f,.01f,.25f,i/7%2?ruby:yellow);
                }
            } else if(straight) {
                // Folded steel cross section. The broad flanges remain
                // visible below the mesh as the view approaches the rail.
                band(.26f,-1.7f,.26f,.22f,concrete);
                for(int row=0;row<3;++row)
                    m.guardPanel(A,B,n,i,side,.023f,.145f,.271f+.3f*row,.15f,.068f);
                band(.145f,1.022f,.31f,1.022f,steel);
                if(i%12==0) m.marker(A(.247f,1.13f),n,xz(a.forward),side);
            } else {
                auto safety=i/7%2?ruby:yellow;
                band(.055f,-1.8f,.055f,.08f,dark);
                band(.045f,.08f,.045f,1.035f,{Barrier,safety.color});
                band(.045f,1.035f,.194f,1.164f,safety);
                band(.194f,1.164f,1.20f,1.164f,safety);
                band(1.20f,1.164f,1.20f,-.67f,slate);
                if(i%2==0) {
                    V3 seam=(B(0,0)-A(0,0))*.011f;
                    m.quad(A(.03f,.08f),A(.03f,1.04f),A(.03f,1.04f)+seam,A(.03f,.08f)+seam,dark,n);
                }
            }
            float top=wall?2.3f:3.8f;
            float x=wall || pits?.32f:straight?.34f:.97f;
            if(!wall || i%9>2) {
                band(x,1.01f,x,top,{Wire,0x354149});
                band(x-.018f,top-.045f,x-.018f,top,steel);
                if(!wall) m.fenceReturn(A,B,n,s,end,x,top,.62f,.59f,0x354149);
                if(i%3==0) {
                    m.beam(A(x,-.25f),A(x,top+.01f),.082f,.094f,bars);
                    if(!wall) m.beam(A(x,top),A(x-.62f,top+.59f),.059f,.074f,steel);
                }
            }
            if((s>802 && s<1100) || (s>2070 && s<2320) || s>6330) {
                if(i%7==0) band(x-.035f,1.73f,x-.035f,1.932f,whiteMetal);
            }
        }
        if(i%52==51) m.finish();
    }
    m.finish();
}
void grid(SectorBuilder& m,const Track& t) {
    for(unsigned row=0;row<2;++row) {
        auto a=t.at(row*.37f),b=t.at((row+1)*.37f);
        for(int col=-18;col<18;++col) {
            float x=col*.37f;
            m.quad(a.world(x,.016f),a.world(x+.37f,.016f),b.world(x+.37f,.016f),b.world(x,.016f),
                   (col+row)%2?white:slate,a.normal());
        }
    }
    for(unsigned i=0;i<21;++i) {
        auto slots=startingGrid(t.id());
        float at=slots.bar(i),x=slots.offset(i);
        auto stripe=[&](float dx,float w,float along,float length,SurfaceStyle style) {
            auto a=t.at(at-along),b=t.at(at-along-length);
            m.quad(a.world(x+dx,.012f),a.world(x+dx+w,.012f),b.world(x+dx+w,.012f),b.world(x+dx,.012f),
                   style,a.normal());
        };
        stripe(-1.45f,2.9f,0,.13f,white);
        for(float side:{-1.f,1.f}) stripe(side*1.398f-.052f,.104f,.13f,1.92f,white);
        stripe(-.344f,.688f,.561f,.105f,{Stripe,0xFFD340});
    }
    m.finish();
    for(int bend:{0,4,7,9,11,13,15,17}) {
        float apex=t.turns()[bend].apex;
        float side=t.at(apex).curvature>0?-1.f:1.f;
        for(int i=0;i<3;++i) {
            auto s=t.at(apex-(i+1)*50.f);
            Basis b(s);
            auto p=s.world(side*(s.boundary(side)+.248f),2.36f);
            b.box(m,p,1.86f,1.13f,.13f,slate);
            m.tube(p-2.71f*up,p,.061f,bars,6);
            V3 x=b.right*.87f,y=up*.512f,f=p-b.forward*.074f;
            m.quad(f-x+y,f+x+y,f+x-y,f-x-y,{DistanceBoard,0xF3F1EC},-b.forward,{i+.001f,0},{i+.999f,1});
        }
        m.finish();
    }
    // Place the trusses in the approach to each major sector.
    bridge(m,t.at(0),Francorchamps,slate,true);
    bridge(m,t.at(685),EauRouge,ruby);
    bridge(m,t.at(1780),Kemmel,slate);
    bridge(m,t.at(2147),LesCombes,ruby);
    bridge(m,t.at(3410),Pouhon,slate);
    bridge(m,t.at(5597),Blanchimont,ruby);
    bridge(m,t.at(6386),Francorchamps,slate);
}
void pits(SectorBuilder& m,const Track& t) {
    // Two off-track service lanes step down into the valley. Follow the
    // actual longitudinal grade at the face of each numbered garage.
    for(bool historic:{false,true}) {
        float start=historic?412.f:-258.f;
        float size=historic?9.6f:8.35f;
        int bays=historic?32:43;
        for(int i=0;i<bays;++i) {
            auto s=t.at(start+size*i);
            Basis b(s);
            float x=historic?20.3f:24.2f,r=size*.5f;
            float rise=historic?3.6f:4.34f,deck=historic?6.24f:9.98f;
            V3 base=s.world(x);
            auto at=[&](float offset,float h,float z) {return base+b.right*offset+up*h+b.forward*z;};
            auto box=[&](float offset,float h,float z,float width,float height,float length,SurfaceStyle style) {
                b.box(m,at(offset,h,z),width,height,length,style);
            };
            auto near=t.at(start+size*i-r),far=t.at(start+size*i+r);
            m.quad(near.world(near.rightWall+.26f),far.world(far.rightWall+.26f),
                   far.world(x+4),near.world(x+4),{Runoff,0x717578},s.normal(),{0,0},{size,15});
            // Dark interior, lintel, ribbed shutter and painted pit markings.
            bool open=!historic && i>=11 && i<40 && i%4!=0;
            if(open) {
                box(12.386f,deck*.5f-2,0,11.828f,deck+4,size+.48f,whiteMetal);
                box(2.988f,(rise+deck)*.5f,0,7.143f,deck-rise,size+.34f,whiteMetal);
                box(2.988f,-2.097f,0,7.143f,4.f,size+.34f,slate);
                m.finish();
                float step=std::abs(s.grade)*r+.019f;
                teamBay(m,at(-.736f,step,0),-b.right,size-.58f,rise-.113f-step,unsigned(bays-i));
            } else {
                box(9.7f,deck*.5f-2,0,17.2f,deck+4,size+.48f,whiteMetal);
                box(.24f,rise*.5f-.43f,0,2.04f,rise+.88f,size-.22f,slate);
            }
            box(-.86f,rise+.03f,0,.8f,.65f,size+.25f,whiteMetal);
            box(-.85f,1.65f,-r,.74f,5.06f,.51f,concrete);
            box(-1.32f,rise-.067f,0,.14f,.37f,size-.31f,i%5==0?yellow:ruby);
            if(open) {
                m.fixture(at(-.956f,3.716f,0),-b.right*.25f-up,V3{4.88f,5.06f,5.81f},10,2.31f);
            } else if(i%5!=2) {
                for(int j=0;j<7;++j) box(-.828f,.39f+.43f*j,0,.083f,.368f,size-.86f,bars);
            } else {
                box(-.968f,2.87f,0,.32f,.088f,size-1.44f,{Luminaire,0xF3EFEB});
                m.fixture(at(-1.1f,2.79f,0),-b.right-up,V3{3.29f,3.32f,3.11f},11,2.6f);
                box(-.894f,.57f,-1.4f,.23f,1.3f,.94f,ruby);
            }
            V3 label=at(-1.408f,rise-.11f,-r+1.04f),dx=-b.forward*.68f,dy=up*.401f;
            float number=float(bays-i);
            m.quad(label-dx+dy,label+dx+dy,label+dx-dy,label-dx-dy,
                   {PitNumber,0x1C2530},-b.right,{number+.001f,1},{number+.999f,0});
            for(int k=0;k<(historic?1:2);++k) {
                float h=rise+1.68f+k*2.86f;
                box(.20f,h,0,2.6f,2.43f,size+.05f,glass);
                box(.17f,h-1.28f,0,3.06f,.30f,size+.14f,whiteMetal);
                for(int j=-2;j<=2;++j) box(-1.169f,h,j*size*.20f,.12f,2.58f,.104f,steel);
            }
            box(7.83f,deck+.095f,0,19.32f,.43f,size+.46f,canopy);
            box(-1.83f,deck+.4f,0,.13f,.85f,size+.47f,whiteMetal);
            if(!historic && i%2==0) {
                // Repeating canopy with a metal lip and braced supports.
                box(3.07f,deck+2.97f,0,11.12f,.238f,size*1.93f,canopy);
                box(-2.51f,deck+2.95f,0,.193f,.452f,size*1.93f,whiteMetal);
                for(float side:{-1.f,1.f}) {
                    m.beam(at(.93f,deck,side*r),at(-1.51f,deck+2.87f,side*r),.138f,.138f,bars);
                    m.beam(at(.93f,deck,side*r),at(5.3f,deck+2.87f,side*r),.138f,.138f,bars);
                }
                if(i%6==0) {
                    auto pole=at(-1.17f,deck,0);
                    m.tube(pole,pole+up*6.39f,.06f,steel,7);
                    m.patch(9,4,[&](float u,float v){
                        return pole+up*(4.8f+1.4f*v-u*.15f)+b.forward*u*2.03f;
                    },-b.right,{Flag,i%12==0?0xCB2233u:0xEBCE39u});
                }
            }
            if(i%4==3) m.finish();
        }
        m.finish();
    }
}

// A cantilever roof, rake, seat banks and stair aisles. The structural
// members use the local track frame, while the roof stays level.
void grandstand(SectorBuilder& m,const Track& t,float station,float side,float distance,
                int bays,int rows,SurfaceStyle finish,Legend legend) {
    auto s=t.at(station);
    Basis b(s);
    float rise=rows*.483f+2.25f,depth=rows*.832f,length=10.5f*bays;
    V3 base=s.world(side*distance);
    auto at=[&](float x,float h,float z) {return base+b.right*(side*x)+up*h+b.forward*z;};
    auto box=[&](float x,float h,float z,float w,float height,float d,SurfaceStyle style) {
        b.box(m,at(x,h,z),w,height,d,style);
    };
    box(depth*.5f,-2.84f,0,depth,9.3f,length,concrete);
    // The end returns of the rear wall, rake and plinth band sit proud
    // of the foundation. Keep the same ordering at both ends.
    box(depth,1.86f,0,.46f,2*rise-2.5f,length+.032f,whiteMetal);
    box(depth*.5f,1.21f,0,depth+.4f,.65f,length+.14f,slate);
    const V3 front=-side*b.right;
    float end=length*.5f+.034f;
    auto span=[&](float x,float y,float x1,float y1,V3 n) {
        m.quad(at(x,y,-end),at(x,y,end),at(x1,y1,end),at(x1,y1,-end),concrete,n);
    };
    // Continuous raked slab. Each tread shares an edge with the next
    // riser. The old interlocking blocks left the underside unsupported.
    constexpr float run=.832f,step=.483f,lip=-.018f;
    for(int i=0;i<rows;++i) {
        float a=lip+i*run,next=lip+(i+1)*run;
        float h=2.20f+i*step,low=1.51f+i*step;
        span(a,i?2.20f+(i-1)*step:low,a,h,front);
        span(a,h,next,h,up);
        for(float k:{-1.f,1.f}) {
            float z=end*k;
            m.quad(at(a,low,z),at(a,h,z),at(next,h,z),at(next,1.51f+(i+1)*step,z),concrete,b.forward*k);
        }
    }
    span(lip,1.51f,depth+lip,1.51f+rows*step,-front*step-up*run);
    span(depth+lip,1.51f+rows*step,depth+lip,2.20f+(rows-1)*step,-front);
    float top=rise+4.45f;
    box(depth*.5f-.47f,top,0,depth+4.84f,.35f,length+.06f,finish);
    box(-2.829f,top-.372f,0,.21f,1.057f,length+.03f,slate);
    box(-.114f,2.946f,0,.081f,.075f,length+.01f,steel);
    m.finish();
    // One frame per aisle, including the two outer ends. Interior
    // frames carry both neighbouring roof panels.
    for(int k=0;k<=bays;++k) {
        float j=k*10.5f-length*.5f;
        m.beam(at(depth-.7f,1,j),at(depth-.7f,top,j),.39f,.339f,bars);
        m.beam(at(depth-.7f,rise-.51f,j),at(depth*.24f,top,j),.26f,.25f,bars);
        m.beam(at(-2.19f,top-.54f,j),at(depth+1.7f,top-.54f,j),.356f,.32f,whiteMetal);
        m.beam(at(-.1f,2.82f,j),at(depth,rise+.7f,j),.068f,.066f,steel);
    }
    m.finish();
    for(int k=0;k<bays;++k) {
        float z=(k+.5f)*10.5f-length*.5f;
        m.audience.fill(at(.262f,2.368f,z),b.right*(side*.832f)+up*.483f,
                        b.forward*.56f,-side*b.right,rows,16);
        for(int i=0;i<rows;++i) {
            float x=.58f+i*.832f,h=2.42f+i*.483f;
            auto seats=(i/4+k/2)%3==0?slate:finish;
            box(x,h,z,.424f,.36f,9.40f,seats);
            box(x-.23f,h-.11f,z,.29f,.085f,9.34f,seats);
        }
        sign(m,at(-2.948f,top-.381f,z),b.forward*(-side*3.31f),up*.477f,front,legend,racingBlack);
        for(int j=-4;j<=4;++j) box(-.116f,2.41f,z+j*1.11f,.068f,1.12f,.042f,steel);
        if(k%3==2) m.finish();
    }
    m.finish();
}
struct Stand {
    float station,distance;
    int bays,rows;
    SurfaceStyle finish;
    Legend name;
};
constexpr std::array stands{
    Stand{-115,26,12,14,roof,Francorchamps},Stand{498,30,8,12,slate,Francorchamps},
    Stand{741,36,11,19,whiteMetal,EauRouge},Stand{1104,39,7,13,roof,Raidillon},
    Stand{2209,32,8,12,slate,LesCombes},Stand{6556,27,7,12,roof,Francorchamps}
};
// The canopy data covers entire 10 m cells. Cut out the footprint of
// each building and the space between spectators and the catch fence
// in the same horizontal frame used to construct the stand.
struct Sightlines {
    std::array<Station,stands.size()> frames;
    explicit Sightlines(const Track& track) {
        for(unsigned i=0;i<stands.size();++i) frames[i]=track.at(stands[i].station);
    }
    bool clear(V2 p,float radius) const {
        for(unsigned i=0;i<stands.size();++i) {
            auto& s=frames[i];
            V2 delta=p-s.point;
            if(std::abs(simd_dot(s.forward,delta))>5.25f*stands[i].bays+radius+1.f) continue;
            float depth=-simd_dot(rightOf(s.forward),delta);
            if(depth>.5f && depth<stands[i].distance+.832f*stands[i].rows+radius+3.2f) return false;
        }
        return true;
    }
};
void facilities(SectorBuilder& m,const Track& track) {
    for(auto s:stands) grandstand(m,track,s.station,-1,s.distance,s.bays,s.rows,s.finish,s.name);
    auto s=track.at(-29);
    Basis b(s);
    // Glazed timing tower above the pit lane fence.
    auto point=[&](float x,float h,float z){return s.world(17)+b.right*x+up*h+b.forward*z;};
    b.box(m,point(0,7,0),4.8f,18.f,6.2f,concrete);
    for(int i=0;i<4;++i) {
        float h=7.f+i*3.21f;
        b.box(m,point(0,h,0),8.42f,3.21f,11.1f,glass);
        b.box(m,point(0,h+1.57f,0),9.2f,.415f,11.86f,whiteMetal);
        for(float side:{-1.f,1.f}) {
            for(int j=-4;j<=4;++j) b.box(m,point(side*4.25f,h,j*1.25f),.122f,3.19f,.11f,bars);
            for(int j=-3;j<=3;++j) b.box(m,point(j*1.17f,h,side*5.62f),.14f,3.19f,.15f,bars);
        }
    }
    m.tube(point(0,17,0),point(0,25.6f,0),.103f,steel,7);
    m.tube(point(0,25.52f,0),point(0,25.93f,0),.173f,ruby,7);
    sign(m,point(0,15,-5.77f),b.right*3.68f,up*.68f,-b.forward,Francorchamps,racingBlack);
    m.finish();
    for(float at:{-196.f,-132.f,-65.f,27.f,109.f,332.f,470.f,611.f,739.f,810.f,
                  872.f,1240.f,1412.f,2130.f,2463.f,3212.f,3780.f,4339.f,4745.f,5261.f,6023.f,6495.f}) {
        auto here=track.at(at);
        Basis f(here);
        V3 p=here.world(-here.leftWall-1.68f);
        m.tube(p-up*1.34f,p+up*10.9f,.099f,bars,7);
        m.beam(p+up*10.72f,p+up*11.71f+f.right*3.38f,.19f,.125f,bars);
        m.beam(p+up*9.21f,p+up*11.38f+f.right*2.33f,.112f,.111f,bars);
        f.box(m,p+up*11.62f+f.right*3.25f,1.14f,.294f,.712f,dark);
        m.projector(p+up*11.45f+f.right*3.25f,f.right,f.forward);
        m.finish(0,920);
    }
}
void undergrowth(SectorBuilder& m,const Ground& field,const Sightlines& seating) {
    // Low, irregular clumps along the sunlit margin of the forest. Keep
    // the roadside clear at service buildings, the stands and the chicane.
    Random rng{0xd1b54a35};
    for(float start=1134;start<6470;start+=92) {
        for(float side:{-1.f,1.f}) for(float d=start;d<start+92;d+=7+13*rng()) {
            auto st=field.track.at(d);
            V2 center=st.at(side*(st.boundary(side)+5.5f+13*rng()));
            if(field.track.canopy(center)<.16f || (side<0 && d>2130 && d<2290)) continue;
            int count=3+int(6*rng());
            for(int k=0;k<count;++k) {
                V2 p=center+V2{rng()-.5f,rng()-.5f}*9.f;
                float gap{};
                field.height(p,&gap);
                if(gap<3.6f || !seating.clear(p,3.5f)) continue;
                float spread=1+1.5f*rng();
                shrub(m,xz(p,field.surface(p)-.36f),spread*(.66f+1.29f*rng()),spread,rng);
            }
        }
        m.finish(0,263.f);
    }
}
void forest(SectorBuilder& m,const Ground& field,const Sightlines& seating) {
    // Cluster candidates in world space. The 10 m masks are a density
    // estimate, not individual surveyed trees. Keep sightlines and pits open.
    constexpr U32 needles[]={0x40533D,0x3F5445,0x41583E,0x4D5C3E,0x384F39};
    constexpr U32 leaves[]={0x54673C,0x5A6B3C,0x506638,0x576F41,0x4F653F};
    constexpr unsigned conifers[]={0,1,2,0,7},deciduous[]={3,3,5,6,6};
    Random rng{0x7a4d122};
    std::vector<Tree> border;
    border.reserve(256);
    for(int j=-10;j<10;++j) for(int i=-8;i<9;++i) {
        border.clear();
        // Vary the proportion and maturity of spruce per stand. The
        // short, wider deciduous crowns fill gaps below the conifers.
        float spruce=.36f+.53f*rng(),maturity=.79f+.33f*rng();
        for(int k=0;k<276;++k) {
            V2 p{(i+rng())*144,(j+rng())*144};
            float canopy=field.track.canopy(p);
            if(canopy<.1f || rng()>canopy*.949f) continue;
            float clearance{};
            field.height(p,&clearance);
            if(clearance<6.8f) continue;
            if(p.y<-624 && p.x<421 && clearance<46) continue;
            bool close=clearance<26;
            float y=field.surface(p);
            bool conifer=rng()<spruce;
            float height=maturity*(conifer?12.3f+15.1f*rng():7.2f+12.9f*rng());
            float radius=height*(conifer?.143f+.099f*rng():.226f+.14f*rng());
            unsigned species=(conifer?conifers:deciduous)[int(5*rng())];
            float seed=(std::floor(rng()*24.f)*8.f+species+.5f)/31.f;
            U32 color=(conifer?needles:leaves)[int(5*rng())];
            if(!seating.clear(p,radius*1.15f)) continue;
            Tree tree{xz(p,y-1.27f),height,radius,seed,color,close};
            if(close) border.push_back(tree);
            else rootedCrown(m,field,tree);
        }
        m.finish(0,1720);
        if(border.empty()) continue;
        for(auto t:border) crown(m,t,true,&field);
        m.finish(0,168);
        for(auto t:border) rootedCrown(m,field,t);
        m.finish(168,1400);
        unify(m.batches[m.batches.size()-2],m.batches.back());
    }
}
}

Scenery spa(const Track& track,const std::filesystem::path& assets) {
    SectorBuilder m;
    m.mesh.vertices.reserve(2000000);
    m.mesh.indices.reserve(3400000);
    Ground ground(track,assets);
    TerrainCover terrain;
    auto ridges=valley(m,ground,terrain);
    carriageway(m,track);
    edgeProtection(m,track);
    grid(m,track);
    pits(m,track);
    facilities(m,track);
    marshalPosts(m,track);
    Sightlines seating(track);
    forest(m,ground,seating);
    undergrowth(m,ground,seating);
    grassVerges(m,track,&ground);
    m.finish();
    m.mesh.validate();
    return {std::move(m.mesh),std::move(m.batches),0,ridges,{},std::move(m.audience),std::move(terrain),std::move(m.lights)};
}
}
