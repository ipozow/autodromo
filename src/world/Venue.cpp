#include "SectorBuilder.hpp"
#include "Foliage.hpp"
#include "sim/PitLane.hpp"

namespace autodromo::landscape {
namespace {
constexpr V3 east{1,0,0};
constexpr SurfaceStyle ivory{Matte,0xF2EEE2},navy{Matte,0x183446};
constexpr SurfaceStyle seaGreen{Matte,0x008884},sunset{Matte,0xF25037},lemon{Matte,0xF6BA3E};
constexpr SurfaceStyle lights{Luminaire,0xF6F2DF};

// A low seaside grandstand, with a tensile fabric canopy suspended from
// alternate high and low corners. Leave a gap for the view across the bay.
void terrace(SectorBuilder& m) {
    constexpr int bays=6, rows=7;
    constexpr float run=.79f,rise=.447f,length=9.5f,begin=32.f;
    auto p=[](float x,float y,float z) {return V3{-14.6f-x,y,begin+z};};
    for(int i=0;i<bays;++i) {
        float z=(i+.5f)*length;
        auto color=i%3?seaGreen:navy;
        m.box(p(2.67f,.41f,z),V3{5.91f,1.42f,length},concrete);
        m.box(p(5.48f,1.65f,z),V3{.26f,5.22f,length},navy);
        for(int k=0;k<rows;++k) {
            float y=1.18f+k*rise;
            m.box(p(k*run+.22f,y-.24f,z),V3{run,.48f,length},concrete);
            m.box(p(k*run+.24f,y+.121f,z),V3{.46f,.236f,length-1},color);
            m.box(p(k*run+.428f,y+.33f,z),V3{.107f,.37f,length-1},color);
        }
        m.audience.fill(p(.092f,1.41f,z),up*rise-east*run,south*.58f,east,rows,14);
        m.box(p(-.226f,1.1f,z),V3{.116f,.63f,length},i%2?navy:seaGreen);
        m.box(p(-.251f,2.064f,z),V3{.054f,.054f,length},steel);
        for(int j=-4;j<=4;++j) m.box(p(-.251f,1.63f,z+j*1.04f),V3{.062f,.88f,.062f},steel);
        auto roof=[&](float u,float v) {
            // Shared ridgelines at bay boundaries, with drainage to the rear.
            float end=i%2?1-v:v;
            float sag=1.54f*(u-.5f)*(end-.5f)*4-.35f*std::sin(pi*v);
            return p(-1.42f+u*7.77f,7.65f+sag,(i+v)*length);
        };
        m.patch(9,11,roof,up,i%2?ivory:canopy);
        for(float x:{0.f,1.f}) {
            for(int j=0;j<9;++j) {
                V3 a=roof(x,j/9.f),b=roof(x,(j+1)/9.f);
                m.quad(a,b,b-up*.18f,a-up*.18f,seaGreen,east*(1-2*x));
            }
        }
        for(int j=0;j<(i==bays-1?2:1);++j) {
            float here=(i+j)*length;
            V3 rear=roof(1,float(j)),lip=roof(0,float(j));
            m.beam(p(5.43f,-.44f,here),rear+up*.31f,.183f,.208f,navy);
            m.beam(p(.036f,1.1f,here),lip,.116f,.137f,steel);
            m.beam(lip,rear,.097f,.137f,steel);
            m.beam(p(5.9f,4.45f,here),lip,.038f,.038f,steel);
            m.beam(p(0,2.04f,here),p(5,4.89f,here),.062f,.062f,steel);
        }
        V3 rack=p(.96f,6.41f,z);
        for(float t:{-.12f,.12f})
            m.beam(roof(.306f,.5f+t),rack+south*(t*length),.028f,.028f,steel);
        m.box(rack,V3{.14f,.071f,2.71f},lights);
        m.fixture(rack-up*.041f,-up-east*.38f,V3{3.51f,3.16f,2.59f},10,1.66f);
        m.finish(0,520);
    }
    // Catch net in front of the spectators. Posts sit outside the collision wall.
    for(int j=0;j<=18;++j) {
        float z=j*(length/3.f);
        m.beam(p(-1.83f,-.11f,z),p(-1.83f,3.27f,z),.067f,.076f,navy);
        if(!j) continue;
        float a=(j-1)*(length/3.f);
        m.quad(p(-1.83f,.46f,a),p(-1.83f,.46f,z),p(-1.83f,3.27f,z),p(-1.83f,3.27f,a),
               {Wire,0x727E81},east,{a,.46f},{z,3.27f});
    }
    m.finish(0,155);
}

// The arch of each frond carries its own leaflets. A split midrib gives
// the far LOD the same silhouette without hundreds of sub-pixel triangles.
void palm(SectorBuilder& m,V3 base,float h,Random& r) {
    float seed=r()*tau;
    V3 lean=V3{-.66f*r(),0,r()-.5f};
    auto trunk=[&](float t) {
        return base+up*(t*h)+lean*(t*(1.6f-.77f*t))+.087f*t*east*std::sin(3.9f*t);
    };
    m.patch(10,27,[&](float u,float v) {
        float radius=(.226f-.118f*v)*(.94f+.06f*std::cos(27.f*pi*v));
        return trunk(v)+radius*V3{std::sin(u*tau),0,std::cos(u*tau)};
    },east,{Trunk,0x826851});
    m.finish(0,440);
    struct Frond {V3 root,reach,across;float lift,fall;SurfaceStyle shade;};
    std::array<Frond,21> fronds;
    constexpr U32 leaves[]{0x476937,0x708336,0x50662D,0x294D3B,0x395D31,0x899048};
    for(unsigned i=0;i<fronds.size();++i) {
        float angle=seed+i*2.39996f;
        float age=i/float(fronds.size());
        V3 out{std::cos(angle),0,std::sin(angle)};
        fronds[i]={trunk(1-.061f*age),out*(1.35f+1.87f*std::sin(pi*age)+.39f*r()),
                   simd_cross(up,out),2.64f-.95f*age+.41f*r(),.86f+3.34f*age,
                   {Matte,leaves[int(r()*6)]}};
    }
    for(bool near:{true,false}) {
        for(auto& f:fronds) {
            auto tip=[&](float u) {return f.root+u*f.reach+up*(f.lift-f.fall*u)*u;};
            if(near) {
                for(int j=0;j<7;++j) m.beam(tip(j/7.f),tip((j+1)/7.f),.037f,.034f,{Trunk,0x635A34});
            }
            for(float s:{-1.f,1.f}) {
                int count=near?22:5;
                for(int j=0;j<count;++j) {
                    float u=float(j)/count,v=(j+(near?.82f:1.f))/count;
                    auto leaf=[&](float t) {
                        float width=.477f*std::sin(pi*(.075f+.925f*t));
                        return tip(t)+width*(f.across*s+.224f*f.reach-up*(.72f+.13f*std::sin(j*4.f)));
                    };
                    m.quad(tip(u),leaf(u),leaf(v),tip(v),f.shade,up+.64f*f.across*s);
                }
            }
        }
        m.finish(near?0.f:82.f,near?82.f:440.f);
    }
    unify(m.batches[m.batches.size()-2],m.batches.back());
}

void cove(SectorBuilder& m) {
    // Keep the water height shared by the breakwater and every hull.
    constexpr float sea=-4.5f;
    Random rng{0x34d16e21};
    V3 foot{-82,sea,-61};
    m.box(foot-up*.27f,V3{12,2.31f,93},concrete);
    for(int i=0;i<46;++i) {
        float a=rng()*tau,r=.82f+rng()*1.15f;
        V3 d{std::cos(a),0,std::sin(a)};
        m.orientedBox(foot+east*6.f+south*(i*2.f-45),r*d,r*up,simd_cross(up,d)*1.43f,{Rock,0x756D5D});
    }
    V3 base=foot+south*39.f;
    constexpr SurfaceStyle colors[]{ivory,sunset,ivory,sunset,ivory};
    for(unsigned k=0;k<5;++k) {
        m.patch(24,2,[&](float u,float v) {
            float h=(k+v)*3.4f;
            return base+up*h+(3.22f-h*.087f)*V3{std::cos(tau*u),0,std::sin(tau*u)};
        },V3{},colors[k]);
        m.box(base+east*(3.11f- .298f*k)+up*(1.53f+3.4f*k),V3{.21f,1.05f,.54f},window);
    }
    auto deck=base+up*17.f;
    m.tube(deck,deck+up*.43f,2.73f,navy,24);
    m.tube(deck+up*.41f,deck+up*2.39f,1.57f,{Luminaire,0xF6DB89},16);
    m.tube(deck+up*2.38f,deck+up*2.67f,1.99f,sunset,20);
    m.tube(deck+up*2.63f,deck+up*4.82f,.092f,steel,8);
    for(int i=0;i<12;++i) {
        V3 ray{std::cos(i*tau/12),0,std::sin(i*tau/12)};
        m.beam(deck+ray*1.58f,deck+ray*1.58f+up*2.45f,.125f,.123f,navy);
        m.beam(deck+ray*2.61f,deck+ray*2.61f+up*1.45f,.069f,.069f,steel);
    }
    m.ring(deck+up*1.45f,up,2.61f,.063f,steel,24,5);
    m.finish(0,910);
    // Moored sailing fleet in the lee of the harbour. Two cut and cambered
    // sails share the mast. Their different edges leave a visible slot.
    for(int i=0;i<17;++i) {
        float a=.45f+rng()*.93f,h=8.8f+7.7f*rng();
        V3 d{std::cos(a),0,std::sin(a)},cross=simd_cross(d,up);
        V3 o{-54.f-33.f*(i%3)-7.f*rng(),sea,32.f+i*13.5f};
        if(i>10) o.z-=327.f;
        SurfaceStyle colour=i%3==0?sunset:i%3==1?seaGreen:lemon;
        m.patch(14,5,[&](float u,float v) {
            float width=std::sin(pi*u)*1.68f;
            return o+(u-.5f)*d*11+cross*width*std::cos(pi*v)+up*(.81f-1.63f*std::sin(pi*v));
        },-up,navy);
        m.orientedBox(o+up*.771f,d*3.82f,up*.109f,cross*1.09f,ivory);
        m.orientedBox(o+up*1.12f,d*1.44f,up*.38f,cross,window);
        m.beam(o,o+up*h,.099f,.098f,steel);
        // Alternate racing pennants and warm anchor lights above the fleet.
        // The pole is fixed and cloth motion grows towards the free point.
        m.beam(o+up*h,o+up*(h+.79f),.069f,.067f,steel);
        if(i%4!=2) m.patch(5,1,[&](float u,float v) {
            return o+up*(h+.42f+.71f*(v-.5f)*(1.f-.90f*u))+u*(east*1.44f+south*.84f);
        },south,{Flag,colour.color});
        if(i%3!=1) m.box(o+up*(h+.86f),V3{.168f,.196f,.168f},lights);
        for(float side:{-1.f,1.f}) {
            float span=side>0?3.75f:4.89f;
            auto sail=[&](float u,float v) {
                float reach=span*(1.f-.982f*v);
                return o+up*(1.93f+v*(h*(side>0?.969f:.81f)-1.93f)+.61f*u*(1-v))+
                    d*side*(.12f+u*reach)+cross*(.18f*std::sin(pi*u)*reach);
            };
            m.patch(4,5,sail,cross,side<0 || i%3?ivory:colour);
            m.patch(4,1,[&](float u,float v){return sail(u,.46f+.079f*v)+cross*.018f;},cross,colour);
        }
        m.finish(0,760);
    }
}
}

void waterfront(SectorBuilder& m) {
    terrace(m);
    cove(m);
    Random rng{0x2c79c41u};
    for(float z:{-98.f,-91.f,-63.f,-56.f,-18.f,9.f,21.f,98.f,103.f,112.f}) {
        palm(m,V3{-16.2f-1.82f*rng(),-.15f,z},7.2f+3.69f*rng(),rng);
    }
}

// Paint on the actual sloped apron. Short strokes follow its changing
// grade and banking without cutting through the surface at either end.
static void pitMarkings(SectorBuilder& m,const Track& track) {
    const PitLane lane(track);
    constexpr SurfaceStyle amber{Stripe,0xF5B922};
    auto point=[&](float station,float across) {
        auto r=track.at(station);
        float x=lane.center(r)+across;
        return r.world(x,Track::elevation(x,r.width)+.015f);
    };
    auto stroke=[&](float a,float x,float b,float y,float width,SurfaceStyle color) {
        V2 delta=simd_normalize(V2{b-a,y-x})*(width*.5f);
        float s=-delta.y,r=delta.x;
        m.quad(point(a+s,x+r),point(b+s,y+r),point(b-s,y-r),point(a-s,x-r),
               color,track.at(a).normal());
    };
    auto digit=[&](float at,float cx,unsigned n,float size) {
        constexpr unsigned masks[]{0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d};
        constexpr V2 corners[]{{-1,1},{1,1},{1,0},{1,-1},{-1,-1},{-1,0},{-1,1}};
        for(int i=0;i<7;++i) if(masks[n]&(1u<<i)) {
            auto a=corners[i==6?5:i],b=corners[i==6?2:i+1];
            stroke(at+a.y*size,cx+.41f*size*a.x,at+b.y*size,cx+.41f*size*b.x,.148f*size,white);
        }
    };
    for(int s=-94;s<58;s+=2) {
        if((s<-68 || s>=16) && s%4) continue;
        float line=-1.39f*lane.side;
        stroke(s,line,s+2,line,.144f,white);
    }
    for(float s:{-85.f,-81.f,-77.f,-4.f,3.f,10.f,17.f,24.f,31.f}) {
        for(float side:{-.85f,.85f}) stroke(s,side,s+1.34f,0,.21f,white);
    }
    for(float s:{-72.f,15.f}) stroke(s,-1.36f,s,1.36f,.23f,amber);
    digit(-68.f,-.59f,6,1.09f);
    digit(-68.f,.59f,0,1.09f);
    for(unsigned i=0;i<PitLane::boxes;++i) {
        float stall=PitLane::box(i);
        for(float end:{-1.f,1.f}) {
            float s=stall+end*2.71f;
            stroke(s,-1.16f,s,1.16f,.105f,amber);
            for(float side:{-1.1f,1.1f}) {
                stroke(s,side,s-end*1.32f,side,.112f,amber);
                stroke(s-end*1.32f,side,s-end*1.32f,side*.59f,.112f,amber);
            }
        }
        digit(stall,0,i+1,.9f);
    }
    m.finish(0,258);
}

void marshalPosts(SectorBuilder& m,const Track& track) {
    pitMarkings(m,track);
    // The board always faces approaching cars, outside the collision rail.
    // Integer metres in U avoid discontinuities when a caution wraps at zero.
    int count=int(std::ceil(track.length()/168.f));
    for(int i=0;i<count;++i) {
        float distance=std::floor((i+.48f)*track.length()/count);
        Station s=track.at(distance);
        float side=s.curvature>0?-1.f:1.f;
        float wall=side>0?s.rightWall:s.leftWall;
        V3 foot=s.world(side*(wall+.72f));
        V3 face=unit(-xz(s.forward)-.4f*side*xz(rightOf(s.forward)));
        V3 across=simd_cross(up,face);
        V3 center=foot+up*3.32f;
        m.beam(foot-up*1.2f,center,.127f,.123f,steel);
        m.orientedBox(center,across*.756f,up*.487f,face*.083f,navy);
        m.orientedBox(center+up*.472f,across*.797f,up*.047f,face*.174f,dark);
        V3 a=center+face*.085f,x=across*.672f,y=up*.383f;
        m.quad(a-x-y,a+x-y,a+x+y,a-x+y,{MarshalBoard,0x181E22},face,
               {distance+.003f,0},{distance+.997f,1});
        m.finish(0,332);
    }
}
}
