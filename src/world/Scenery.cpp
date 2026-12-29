#include "BathurstLand.hpp"
#include "Foliage.hpp"
#include "sim/PitLane.hpp"
#include <array>

namespace autodromo {
namespace landscape {
void circuit(SectorBuilder& m,const Track& track) {
    auto stations=track.stations();
    int total=int(stations.size());
    for(int i=0;i<total;++i) {
        Station a=stations[i], b=stations[(i+1)%total];
        float sa=a.distance, sb=sa+track.spacing();
        auto band=[&](float x,float y,float h,float h2,SurfaceStyle style) {
            m.quad(xz(a.at(x),h),xz(a.at(y),h2),xz(b.at(y),h2),xz(b.at(x),h),style,up,V2{x,sa},V2{y,sb});
        };
        // Road colour channels carry a continuous lateral shift of the worn
        // line and rubber intensity at the two ends of this strip.
        auto asphalt=[&](Station st,float offset,float distance) {
            float entry=track.at(st.distance+43.f).curvature;
            float exit=track.at(st.distance-43.f).curvature;
            float line=std::tanh(81.f*(st.curvature-.51f*(entry+exit)));
            float rub=saturate(27.f*(std::abs(entry)+std::abs(st.curvature)));
            U32 tint=(U32(128+line*96)<<16)|(U32(65+rub*190)<<8);
            return m.vertex(xz(st.at(offset)),up,{Road,tint},V2{offset,distance});
        };
        U32 startLeft=asphalt(a,-Track::halfWidth,sa),startRight=asphalt(a,Track::halfWidth,sa);
        U32 endRight=asphalt(b,Track::halfWidth,sb),endLeft=asphalt(b,-Track::halfWidth,sb);
        m.tri(startLeft,startRight,endRight);m.tri(startLeft,endRight,endLeft);
        for(float s:{-1.f,1.f}) {
            V3 n=xz(rightOf(a.forward))*s;
            auto A=[&](float x,float y){return xz(a.at(x*s),y);};
            auto B=[&](float x,float y){return xz(b.at(x*s),y);};
            band(s*5.942f,s*6.11f,.009f,.009f,white);
            auto curb = SurfaceStyle{Kerb,i%4<2?0xD63527U:0xECEBE6U};
            constexpr float edge=Track::halfWidth+Track::kerbWidth;
            band(s*Track::halfWidth,s*Track::kerbPeak,0,Track::kerbHeight,curb);
            band(s*Track::kerbPeak,s*edge,Track::kerbHeight,0,curb);
            band(s*edge,s*Track::shoulder,0,0,{Runoff,0x22857E});
            bool lane=s>0 && PitLane::apron(std::remainder(sa,track.length()));
            band(s*Track::shoulder,s*Track::gravelEnd,0,-Track::gravelFall,
                 lane?SurfaceStyle{Runoff,0x4D5A64}:SurfaceStyle{Gravel,0xB59B7C});
            // A physical wall and a regular concrete base at the collision boundary.
            bool pit = sa<115.f || sa>track.length()-125.f;
            bool wall = pit || (sa>640.f && sa<740.f) || (sa>1040.f && sa<1140.f);
            if (wall) {
                m.quad(A(11.8f,-.04f),B(11.8f,-.04f),B(11.8f,1.04f),A(11.8f,1.04f),
                       concrete,-n,V2{sa,0},V2{sb,1});
                band(s*11.8f,s*12.2f,1.04f,1.04f,concrete);
                if (i%18<15) {
                    auto sign=(i/18)%3==0?teal:((i/18)%3==1?dark:red);
                    m.quad(A(11.78f,.18f),B(11.78f,.18f),B(11.78f,.92f),A(11.78f,.92f),
                           sign,-n,V2{sa,0},V2{sb,1});
                    if(i%18<4) {
                        for (int k=0;k<3;++k) {
                            float shift=.25f*k;
                            auto p=[&](float u,float h){return A(11.75f,h)+xz(a.forward)*(u+shift);};
                            m.quad(p(.14f,.27f),p(.29f,.27f),p(.66f,.835f),p(.51f,.835f),white,-n);
                        }
                    }
                }
            } else {
                for(float t:{.295f,.603f}) m.guardPanel(A,B,-n,i,s,11.8f,11.89f,t,.154f,.041f);
                if(i%2==0) m.beam(A(11.95f,-.1f),A(11.95f,.785f),.138f,.124f,dark);
                if(i%8==0) m.marker(A(11.95f,.854f),-n,xz(a.forward),s);
            }
            if ((pit && s>0) || (std::abs(a.curvature)>.009f && a.curvature*s<0)) {
                float lo=wall?1.03f:.72f;
                m.quad(A(12.1f,lo),B(12.1f,lo),B(12.1f,3.4f),A(12.1f,3.4f),
                       {Wire,0x525C60},-n,V2{sa,lo},V2{sb,3.4f});
                m.fenceReturn(A,B,-n,sa,sb,12.1f,3.4f,.43f,.45f,0x525C60);
                if(i%3==0) {
                    m.beam(A(12.1f,.6f),A(12.1f,3.4f),.084f,.077f,dark);
                    m.beam(A(12.1f,3.4f),A(11.67f,3.85f),.072f,.061f,dark);
                }
            }
        }
        if(i%38==37) m.finish();
    }
    m.finish();
    // Start/finish squares and starting boxes, positioned from the same centre line.
    for(int j=0;j<2;++j) for(int k=0;k<32;++k) {
        float left=-5.90f+k*.36875f;
        auto a=track.at(j*.37f),b=track.at((j+1)*.37f);
        m.quad(xz(a.at(left),.011f),xz(a.at(left+.369f),.011f),
               xz(b.at(left+.369f),.011f),xz(b.at(left),.011f),(k+j)%2?white:dark,up);
    }
    for(int i=0;i<22;++i) {
        auto grid=startingGrid(track.id());
        auto a=track.at(grid.bar(i));
        V3 right=xz(rightOf(a.forward)),f=xz(a.forward),center=xz(a.at(grid.offset(i)),.012f);
        m.orientedBox(center,right*1.25f,up*.004f,f*.062f,white);
        for(float s:{-1.f,1.f}) {
            m.orientedBox(center+right*1.19f*s-f*.53f,right*.057f,up*.004f,f*.53f,white);
        }
        m.orientedBox(center-f*1.7f,right*.28f,up*.004f,f*.04f,{Stripe,0xFBB033});
    }
    m.finish();
}

void pit(SectorBuilder& m) {
    // Glazed timing hall and open garage bays on the landward side.
    // Six team colours, an open bay for the car, and a shuttered workshop.
    // Depth behind the pit apron matters at low incidence and in the mirrors.
    constexpr U32 teams[]={0x007A7B,0xCE2B22,0x235F9C,0xF28B24,0x543974,0x213544};
    constexpr SurfaceStyle core{Matte,0x171F28},strip{Luminaire,0xFFF4DF};
    m.box(V3{28.85f,2.1f,0},V3{10.3f,4.3f,147.f},dark);
    m.box(V3{18.22f,-.075f,0},V3{11.88f,.144f,147.f},concrete);
    m.box(V3{13.36f,.004f,0},V3{.13f,.01f,147.f},white);
    for(int k=0;k<22;++k) {
        float z=(k-10.5f)*6.6f;
        SurfaceStyle team{Matte,teams[(k/2)%6]};
        auto block=[&](float x,float y,float offset,float w,float h,float d,SurfaceStyle style) {
            m.box(V3{x,y,z+offset},V3{w,h,d},style);
        };
        block(19.81f,1.94f,-3.28f,8.24f,4.05f,.267f,concrete);
        block(15.68f,1.84f,-3.28f,.27f,3.79f,.41f,core);
        block(15.56f,1.84f,-3.28f,.08f,3.79f,.18f,team);
        block(15.97f,3.78f,0,1.25f,.668f,6.61f,team);
        block(15.31f,3.498f,0,.091f,.11f,6.62f,core);
        block(15.32f,3.68f,0,.089f,.072f,6.62f,strip);
        block(15.01f,3.231f,-2.61f,1.53f,.873f,.15f,core);
        float number=22-k;
        V3 a{15.01f,3.231f,z-2.526f},right{.699f,0,0},dy=up*.385f;
        m.quad(a-right-dy,a+right-dy,a+right+dy,a-right+dy,{PitNumber,0x112638},
               south,{number+.002f,0},{number+.998f,1});
        if(k%3==1) {
            block(16.14f,1.77f,0,.32f,3.63f,6.3f,dark);
            for(int i=0;i<10;++i)
                block(15.94f,.195f+i*.344f,0,.091f,.306f,6.21f,{Rail,0x67737B});
        } else {
            m.finish(0,535);
            teamBay(m,V3{15.865f,0,z},V3{-1,0,0},6.196f,3.47f,unsigned(k));
            m.fixture(V3{16.61f,3.081f,z},V3{-.68f,-1,0},V3{4.15f,3.62f,2.84f},10,2.5f);
        }
        if(k%4==3) m.finish(0,535);
    }
    m.box(V3{19.81f,1.94f,72.6f},V3{8.24f,4.05f,.267f},concrete);
    m.finish(0,535);
    m.box(V3{22,4.24f,0},V3{15,.49f,148},canopy);
    m.box(V3{22.8f,6.19f,0},V3{13.76f,3.6f,142},window);
    for(int i=-35;i<=35;++i) {
        m.beam(V3{15.91f,4.5f,i*2.f},V3{15.28f,7.98f,i*2.f},.103f,.078f,steel);
        m.box(V3{14.68f,4.94f,i*2.f},V3{.042f,.978f,.069f},steel);
        if(i%5==0) m.beam(V3{15.84f,4.4f,i*2.f},V3{13.67f,8.31f,i*2.f},.16f,.15f,canopy);
    }
    for(float h:{4.62f,5.16f,5.43f}) m.box(V3{14.68f,h,0},V3{.071f,.057f,140.14f},steel);
    m.box(V3{15.61f,6.59f,0},V3{.11f,.093f,141.76f},dark);
    m.box(V3{22,8.13f,0},V3{17.8f,.36f,149.f},canopy);
    m.box(V3{13.08f,8.07f,0},V3{.11f,.085f,149.f},red);
    for(int i=-8;i<=8;++i) {
        V3 mast{14.26f,8.2f,i*8.f};
        m.tube(mast,mast+up*3.83f,.034f,steel,6);
        m.patch(10,3,[&](float u,float v){
            return mast+V3{1.98f*u,2.77f+.99f*v-.16f*u,.61f*u+.12f*std::sin(9*u+float(i)+v)};
        },south,{Flag,i%2?red.color:teal.color});
    }
    for(int i=0;i<4;++i) {
        float y=8.8f+i*3.33f, extent=i*.51f;
        m.box(V3{22.f,y+1.38f,-39.f},V3{10+extent,2.92f,16+extent},window);
        m.box(V3{22.f,y+3.06f,-39.f},V3{11.54f+extent,.39f,17.6f+extent},canopy);
        for(int k=-3;k<=3;++k) m.box(V3{16.92f-.5f*extent,y+1.38f,-39.f+k*2.24f},V3{.23f,2.88f,.15f},steel);
    }
    // Trackside timing board and antenna gantry.
    m.box(V3{15.27f,13.52f,-39.f},V3{.79f,2.418f,14.22f},dark);
    m.quad(V3{14.862f,14.493f,-45.88f},V3{14.862f,14.493f,-32.12f},
           V3{14.862f,12.54f,-32.12f},V3{14.862f,12.54f,-45.88f},{TrackClock,0x14202F},{-1,0,0});
    for(int i=0;i<7;++i) {
        float y=21.63f+i*1.02f;
        for(float side:{-1.f,1.f})
            m.beam(V3{22.f,y,-39.f+.52f*side},V3{22.f,y+1.02f,-39.f-.52f*side},.058f,.058f,steel);
    }
    for(float z:{-39.52f,-38.48f}) m.tube(V3{22,21,z},V3{22,29,z},.049f,steel,6);
    m.tube(V3{22,29.46f,-39},V3{22,29.69f,-39},.13f,{Luminaire,0xFF4536},8);
    m.tube(V3{22,21,-39},V3{22,29.5f,-39},.076f,steel,8);
    m.finish();
    // Truss with an original wordmark, drawn from a generated glyph atlas by the banner shader.
    for(float s:{-1.f,1.f}) {
        for(float z:{-.75f,.75f}) m.box(V3{s*12.7f,3.53f,z},V3{.49f,7.3f,.4f},dark);
        for(int i=0;i<6;++i) m.beam(V3{s*12.7f,1.f*i,-.75f},V3{s*12.7f,1.f*i+1,.75f},.153f,.153f,steel);
    }
    m.box(V3{0,6.865f,0},V3{26.1f,2.08f,1.78f},dark);
    for(float s:{-1.f,1.f}) {
        m.quad(V3{-12.96f*s,7.84f,.905f*s},V3{12.96f*s,7.84f,.905f*s},
               V3{12.96f*s,5.89f,.905f*s},V3{-12.96f*s,5.89f,.905f*s},{Banner,0x17212C},s*south);
    }
    m.box(V3{0,5.807f,0},V3{26.2f,.085f,1.89f},red);
    m.box(V3{0,5.39f,0},V3{3.8f,.78f,.46f},dark);
    for(int j=-2;j<=2;++j) for(int i=0;i<2;++i)
        m.startLamp(V3{j*.697f,5.2f+i*.38f,.2f},V3{j*.697f,5.2f+i*.38f,.318f},.149f,i?1+std::abs(j):0);
    m.finish();
}

void markers(SectorBuilder& m,const Track& track) {
    // Curvature peaks in six distinct groups of bends. Every board is positioned
    // by arc length before that reference, on the outside of the bend.
    for(float reference:{179.f,553.f,714.f,931.f,1170.f,1651.f}) {
        float bend=reference;
        for(float s=reference-20;s<=reference+20;s+=.5f)
            if(std::abs(track.at(s).curvature)>std::abs(track.at(bend).curvature)) bend=s;
        float sign=track.at(bend).curvature>0?-1.f:1.f;
        for(int i=1;i<=3;++i) {
            auto a=track.at(bend-i*50.f);
            V3 p=xz(a.at(sign*(Track::wall+1.12f)),1.87f),d=xz(rightOf(a.forward)),f=xz(a.forward);
            m.orientedBox(p,d*.92f,up*.542f,f*.052f,dark);
            m.tube(p-up*2.f,p,.046f,steel,8);
            V3 q=p-f*.056f, dx=d*.875f, dy=up*.498f;
            float tile=float(i-1);
            m.quad(q-dx+dy,q+dx+dy,q+dx-dy,q-dx-dy,{DistanceBoard,0xF9F7F3},-f,
                   V2{tile+.001f,0},V2{tile+.999f,1});
        }
        m.finish();
    }
    for(int i=0;i<42;++i) {
        auto a=track.at(i*(track.length()/42.f)+36);
        V3 p=xz(a.at(13.83f)), n=xz(rightOf(a.forward));
        m.tube(p-up*.27f,p+up*10.8f,.091f,steel,9);
        m.beam(p+up*10.2f,p+up*11.57f-n*4.26f,.194f,.126f,dark);
        m.beam(p+up*9.13f,p+up*11.1f-n*2.7f,.118f,.106f,steel);
        auto head=p+up*11.57f-n*3.94f;
        m.orientedBox(head,n*.748f,up*.124f,xz(a.forward)*.421f,dark);
        m.projector(head-up*.155f,-n,xz(a.forward),i>=3 && i<=22);
        m.finish();
    }
}
float noiseHeight(float x,float z) {
    return .51f*std::sin(.043f*x+.024f*z)+.42f*std::sin(.026f*x-.059f*z)
        +.15f*std::sin(.11f*x+.083f*z);
}
float terrain(float x,float z) {
    // The coast drops away from the flat infield. Keep every road section clear.
    auto smooth=[](float t) { t=saturate(t); return t*t*(3-2*t); };
    float edge=std::max({x-423.f,z-248.f,-z-300.f,0.f});
    float shoreline=-21.f+2.15f*std::sin(z*.048f)+1.3f*std::sin(z*.117f);
    float sea=-smooth((shoreline-x)/16.f)*8.5f;
    float distanceToBorder=std::min({747.f-x,z+633.f,549.f-z});
    float coastal=smooth((x-shoreline)/172.f)*smooth(distanceToBorder/197.f);
    float ridges=saturate(edge/85.f)*(6+noiseHeight(x,z)*5.2f)+edge*.238f;
    return -.052f+sea+coastal*ridges;
}
// An irregular succession of ridges, with finer erosion aligned to the fall
// line. Interpolate across the slope so gullies continue from summit to base.
float profile(float t,int seed) {
    auto value=[&](int j) {
        auto x=U32(j)*0x9E3779B9u+U32(seed)*0xA511E9B3u;
        x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
        return float(x>>8)/8388608.f-1.f;
    };
    int cell=int(std::floor(t));
    float u=t-cell;
    return std::lerp(value(cell),value(cell+1),u*(1.f+.55f*(1.f-u)*(2.f*u-1.f)));
}
// Each band has a different relief scale and a common shoreline. Fold the
// scree fans down the slopes instead of adding horizontal sine waves to
// all four silhouettes. Harbour buildings use this exact surface as well.
V3 baySlope(int j,float u,float v) {
    float a=std::lerp(-1.57f,3.94f,u);
    float coast=saturate(19.f*std::min(u,1.f-u));
    // Broad drainage basins support several smaller spurs. Carry the
    // profile downhill with different erosion on each face. Limiting the
    // amplitude of short wavelengths prevents a row of identical spires.
    float ridge=u+.0052f*profile(19*u+.7f*v,97+j)+.0039f*profile(6*u+v,41+j);
    float valley=profile(6.23f*ridge,4+j);
    float massif=profile(15.1f*ridge,j+31);
    float spur=profile(38.f*ridge+.22f*v,j+27);
    float fold=profile(82.f*ridge+.308f*v,j+82);
    float fan=std::abs(profile(171.f*ridge+.59f*v,j+66));
    float talus=profile(328.f*ridge+v,13+j)+.48f*profile(582.f*ridge,53+j);
    float saddle=.23f*valley+.162f*massif+.085f*spur;
    float rib=fold*.039f+(.54f-fan)*.064f+.014f*talus;
    float base=std::array{64.f,135.f,208.f,304.f}[j];
    float reach=.51f+.49f*saturate(1+.83f*std::sin(a));
    float peak=1.f-std::abs(profile(ridge*9.5f+v*.21f,14+j));
    float edge=.084f*(peak-.52f)+rib*(.32f+.68f*v);
    float tall=base*coast*reach*(1.f+saddle+edge);
    float radius=739.f+365.f*j;
    float r=radius*(.653f+.396f*v-.072f*saddle+.016f*spur+.006f*fold);
    float x=180.f+r*std::sin(a),z=-r*std::cos(a);
    float waves=noiseHeight(x*.67f,z*.63f)+.44f*noiseHeight(x*1.53f,z*1.47f);
    float shoal=saturate((v-.03f)*2.f);
    float ledge=std::sin(v*pi)*base*(.146f*spur+.098f*fold-.047f*fan);
    float height=-18.f+v*(.58f+.42f*v)*tall+coast*shoal*(4.8f*waves+2.5f*fold+ledge);
    return V3{x,height,z};
}

// The entire town is viewed across the bay. At this distance a second crossed
// card produces a bright, identical triangle in the sun. Model the lit rim
// and shadowed underside of each crown, with interpolated outward normals.
void hillsideGrove(SectorBuilder& m,V3 foot,Random& rng) {
    V3 facing=unit(V3{180,0,0}-xz(foot.xz));
    V3 across=simd_cross(up,facing);
    float kind=rng();
    bool narrow=kind<.29f,stonePine=kind>.79f;
    float height=(narrow?8.8f:stonePine?5.2f:2.93f)*(1+rng()*.82f);
    float width=(narrow?.107f:stonePine?.63f:.80f)*height*(.78f+rng()*.33f);
    V3 wind=across*width*(rng()-.62f)*.48f;
    auto base=foot-up*1.46f, peak=foot+up*height+wind;
    auto crown=foot+up*height*(narrow?.32f:stonePine?.79f:.48f);
    if(stonePine) {
        m.quad(base-across*.28f,base+across*.28f,crown+across*.18f,crown-across*.18f,
               {Matte,0x4E3829},facing);
        base=crown-up*.29f*height;
    }
    constexpr U32 olive[]{0x627040u,0x46543Bu,0x3F4D26u,0x556739u};
    constexpr U32 pine[]{0x223927u,0x32492Bu,0x283D30u,0x203B31u};
    auto color=SurfaceStyle{Matte,(narrow || stonePine?pine:olive)[unsigned(rng()*4)]};
    auto top=m.vertex(peak,unit(facing+up*.95f),color);
    auto bottom=m.vertex(base,unit(facing-up*.82f),{Matte,0x202D26});
    // The reverse half of the canopy can never be observed from the circuit.
    // Stagger both shoulders to break the horizon even in silhouette.
    U32 edge=0,shoulder=0;
    for(int j=0;j<5;++j) {
        float a=(j-2)*.89f;
        V3 side=facing*std::cos(a)+across*std::sin(a);
        V3 p=crown+side*width*(.84f+.29f*rng())+up*height*(rng()-.5f)*.17f;
        auto v=m.vertex(p,unit(.84f*side+up*(.09f+.43f*rng())+.22f*facing),color);
        V3 cap=.27f*crown+.73f*peak+side*width*(narrow?.48f:.60f+.24f*rng());
        auto c=m.vertex(cap+up*(.106f*height*(rng()-.5f)),unit(.60f*side+.76f*up+.17f*facing),color);
        if(j) {
            m.tri(shoulder,c,top);
            m.tri(edge,v,c);
            m.tri(edge,c,shoulder);
            m.tri(bottom,v,edge);
        }
        shoulder=c;
        edge=v;
    }
}

// A clock tower and terraced galleries give the harbour a landmark on both
// approaches. All trim has physical depth, down to the cornice shadow.
void bellTower(SectorBuilder& m,V3 base,V3 x,V3 z) {
    constexpr SurfaceStyle ivory{Matte,0xD6C3A2},lightStone{Matte,0xECE4CB};
    constexpr SurfaceStyle shade{Matte,0x40382C},copper{Matte,0x426964};
    auto section=[&](float y,float w,float h,SurfaceStyle style) {
        m.orientedBox(base+up*y,x*w,up*h,z*w,style);
    };
    section(7,4.57f,12,ivory);
    section(15.6f,4.86f,.37f,lightStone);
    section(19,4.91f,.37f,lightStone);
    section(21.8f,3.94f,2.49f,shade);
    for(float sign:{-1.f,1.f}) for(float side:{-1.f,1.f})
        m.orientedBox(base+21.83f*up+3.86f*(x*sign+z*side),x*.61f,up*2.48f,z*.61f,lightStone);
    section(24.61f,4.86f,.48f,ivory);
    auto face=base+up*11.12f+z*4.61f;
    m.tube(face,face+z*.29f,3.16f,shade,18);
    m.tube(face+z*.30f,face+z*.40f,2.69f,{Luminaire,0x835E35},18);
    m.beam(face+z*.52f-x*1.44f+up*.86f,face+z*.52f,.41f,.17f,shade,z);
    m.beam(face+z*.52f,face+z*.52f+x*1.21f+up*1.81f,.38f,.17f,shade,z);
    auto roof=base+up*25;
    for(V3 axis:{z,x,-z,-x}) {
        V3 edge=simd_cross(up,axis);
        V3 lower=roof+axis*4.93f,top=roof+axis*1.35f+up*6;
        m.quad(lower-4.93f*edge,lower+4.93f*edge,top+1.35f*edge,top-1.35f*edge,copper,axis+.6f*up);
    }
    m.tube(roof+up*5.9f,roof+up*7.5f,1.27f,lightStone,8);
    m.tube(roof+up*7.5f,roof+up*8.4f,1.57f,copper,8);
    m.tube(roof+up*8.37f,roof+up*11.2f,.17f,{Matte,0x695739},5);
}

void harbourTown(SectorBuilder& m) {
    Random gardens{0x71977a12},facades{0x9bcb3a61};
    Random random{0x5196a88e};
    constexpr U32 paint[]{0xF2D5A9,0xC0CFCB,0xDFE0D1,0xCC9371,0xD5B987,0xF1ECE4};
    constexpr U32 tile[]{0x95402C,0x6A4140,0x76382C,0xB86543,0x3D5459};
    for(int c=0;c<9;++c) {
        float side=c*.0198f+.047f;
        for(unsigned level=0;level<4;++level) for(int k=0;k<5;++k) {
            auto u=side+(.00345f*k-.0068f)+.0008f*random();
            auto v=.36f+.119f*level+.053f*random();
            auto foot=baySlope(0,u,v);
            if(foot.y<-.7f || foot.y>44.f || foot.x>-67.f) continue;
            V3 radial=unit(V3{180,0,0}-xz(foot.xz));
            V3 tangent=simd_cross(up,radial);
            if(c==4 && level==2 && k==2) {
                bellTower(m,foot,tangent,radial);
                continue;
            }
            bool hotel=(c==2 || c==5 || c==6) && level<=1 && k%2==1;
            bool terrace=!hotel && facades()<.39f;
            float floors=hotel?4+int(random()*5):1+int(random()*3);
            float height=3.2f*floors;
            float w=hotel?9.f:3.2f+random()*2.7f,d=hotel?6.3f:3.62f;
            auto roof=foot+height*up;
            m.orientedBox(foot+(.5f*height-4)*up,tangent*w,up*(.5f*height+4),radial*d,
                          {Matte,paint[int(random()*6)]});
            auto color=SurfaceStyle{Matte,tile[int(random()*5)]};
            if(terrace) {
                m.orientedBox(roof,tangent*(w+.19f),up*.34f,radial*(d+.23f),{Matte,0xEEDCB4});
                if(facades()<.72f) m.orientedBox(roof+up*1.22f+tangent*(w*.26f),
                    tangent*(w*.44f),up*1.06f,radial*2.36f,color);
            } else if(!hotel) {
                if(facades()<.41f)
                    m.orientedBox(roof+up*1.58f+tangent*(w*.48f),tangent*.75f,up*1.48f,radial*.59f,
                                  {Matte,0xE2D1B2});
                for(float sign:{-1.f,1.f}) {
                    auto hip=roof+up*1.85f,edge=roof+radial*sign*(d+.45f);
                    auto a=tangent*(w+.36f);
                    m.quad(hip-a,hip+a,edge+a,edge-a,color,up+sign*.33f*radial);
                    auto end=roof+tangent*(w*sign);
                    constexpr SurfaceStyle stucco{Matte,0xF1DFBC};
                    auto a0=m.vertex(end-radial*d,tangent*sign,stucco);
                    auto a1=m.vertex(end+radial*d,tangent*sign,stucco);
                    auto top=m.vertex(end+up*1.85f,tangent*sign,stucco);
                    m.tri(a0,a1,top);
                }
            } else {
                m.orientedBox(roof,tangent*(w+.43f),up*.33f,radial*(d+.32f),{Matte,0xF1F2EA});
                m.orientedBox(roof+up*1.32f,tangent*4.7f,up*1.4f,radial*2.6f,color);
            }
            for(int row=0;row<int(floors);++row) {
                auto face=foot+up*(row*3.2f+1.85f)+radial*(d+.18f);
                int n=hotel?6:3;
                for(int j=0;j<n;++j) {
                    auto o=face+tangent*(w*(2*(j+.5f)/n-1));
                    auto dx=tangent*(hotel?.98f:.58f),dy=up*(hotel?1.02f:.81f);
                    if(!hotel && !terrace && facades()<.51f)
                        m.quad(o-dx*1.85f-dy,o+dx*1.85f-dy,o+dx*1.85f+dy,o-dx*1.85f+dy,
                               {Matte,k%2?0x316560u:0x784131u},radial);
                    o+=radial*.13f;
                    SurfaceStyle glass{BuildingGlass,hotel?0x234455u:0x2D3C43u};
                    m.quad(o-dx-dy,o+dx-dy,o+dx+dy,o-dx+dy,glass,radial);
                }
                if(hotel || (terrace && row>0)) {
                    V3 ledge=face-up*1.43f;
                    m.orientedBox(ledge,tangent*(w+.25f),up*.17f,radial*.95f,{Matte,0xD9D3B4});
                    V3 panel=ledge+radial*.96f;
                    m.quad(panel-tangent*w,panel+tangent*w,panel+tangent*w+up*.75f,panel-tangent*w+up*.75f,
                           {Matte,hotel?0x779890u:0xD5C5A4u},radial);
                }
                if(row==0 && (terrace || hotel) && facades()<.74f) {
                    auto eave=face+up*1.2f;
                    auto flap=radial*1.82f-up*.9f;
                    m.quad(eave-tangent*w,eave+tangent*w,eave+tangent*w+flap,eave-tangent*w+flap,
                           {Matte,k%2?0xBD472Cu:0xCE923Au},up+radial*.5f);
                }
            }
        }
        // Small pine stands above the roofs. Lower terraces are mostly
        // olive crowns and cypresses, with gaps left around the waterfront.
        for(int i=0;i<78;++i) {
            float u=side+.021f*(gardens()-.5f);
            auto foot=baySlope(0,u,.34f+.625f*gardens());
            if(foot.y<-.7f) continue;
            hillsideGrove(m,foot,gardens);
        }
        m.finish();
    }
}
U32 horizon(SectorBuilder& m) {
    m.patch(164,182,[](float u,float v){
        float x=-47.f+u*794.f,z=-633.f+v*1182.f;
        return V3{x,terrain(x,z),z};
    },up,{Grass,0x918E55});
    m.finish();
    m.patch(48,64,[](float u,float v) {
        return V3{140-3640*u*u,-4.5f,3400-7200*v};
    },up,{Water,0x125063});
    m.finish();
    // Several irregular ridges, each with independent silhouettes and atmospheric depth.
    U32 ridge=U32(m.mesh.indices.size());
    // Short sectors allow the visibility pass to discard the far side.
    // Store a continuous fall-line coordinate across the sector boundaries.
    constexpr int sectors=20;
    for(int j=0;j<4;++j) for(int sector=0;sector<sectors;++sector) {
        auto first=m.mesh.vertices.size();
        m.patch(64,22,[&](float u,float v){
            return baySlope(j,(sector+u)/sectors,v);
        },up,{Rock,j<2?0x546149u:0x887F73u});
        for(auto i=first;i<m.mesh.vertices.size();++i) {
            auto& rock=m.mesh.vertices[i];
            rock.u=4.f+j+(sector+rock.u)*(.92f/sectors);
        }
        m.finish();
    }
    harbourTown(m);
    return ridge;
}
// Variation across a stand is correlated over tens of metres. The tint
// stays identical when the ground or the tree changes its level of detail.
U32 standTint(const Tree& tree) {
    float x=tree.base.x,z=tree.base.z;
    float a=noiseHeight(.68f*x+42.f,.91f*z-18.f);
    float b=noiseHeight(2.28f*x-73.f,2.05f*z);
    auto channel=[](U32 u,float factor) {return U32(std::clamp((u&255)*factor+.5f,0.f,255.f));};
    return channel(tree.tint>>16,.952f+.106f*a+.054f*b)<<16 |
           channel(tree.tint>>8, .982f+.112f*a+.074f*b)<<8 |
           channel(tree.tint,   1.032f-.021f*a+.067f*b);
}

V3 branchSpan(V3 width,V3 root,V3 tip,V3 sight) {
    // Eliminate shear along the limb. Short forks need a smaller fan too.
    const float half=std::min(simd_length(width),.50f*simd_distance(root,tip));
    const auto axis=unit(tip-root);
    auto side=unit(width-axis*simd_dot(axis,width));
    // Turn only the most oblique sprays around the limb. The approach is
    // fixed at load time, so no branch follows the moving camera.
    auto desired=simd_cross(axis,unit(sight,V3{}));
    float facing=simd_dot(side,desired);
    float blend=.70f*saturate(1.f-std::abs(facing)/.57f);
    return unit(side+desired*std::copysign(blend,facing))*half;
}

namespace {
// A crown has a different outline from the side. Pair related silhouettes
// on the existing planes. The horizontal root seeds both levels of detail.
void silhouette(Builder& m,const Tree& t,int kind,int layers,bool cropped=false) {
    constexpr int alternate[8][3]{
        {1,2,7},{0,2,7},{0,1,7},{5,6,6},
        {3,6,6},{3,6,3},{3,5,3},{0,1,2}
    };
    // Occupied widths at a 32-pixel mip and the bare stem fraction of
    // each atlas cell. Cropping higher would cut through the lowest limbs.
    constexpr float spans[]{19,21,17,20,21,15,26,19};
    constexpr float stem[]{.08f,.10f,.05f,.20f,.28f,.13f,.21f,.20f};
    const U32 x=U32(int(t.base.x*8.f)),z=U32(int(t.base.z*8.f));
    Random shape{(0x9e3779b9U*x^0x85ebca6bU*z^0xb09d6ac7U)|1U};
    const int other=alternate[kind][int(shape()*3)];
    const float a=t.seed+.62f*(shape()-.5f);
    const float width=t.radius*(kind>=3 && kind<7?2.04f:1.83f);
    const int flip=shape()<.5f;
    for(int k=0;k<layers;++k) {
        const int cell=(k+flip)%2?other:kind;
        float turn=a+k*pi/layers+(k && shape()<.5f?pi:0.f);
        V3 axis{std::cos(turn),0,std::sin(turn)}, face{axis.z,0,-axis.x};
        float ratio=std::clamp(spans[kind]/spans[cell],.80f,1.22f);
        float halfWidth=width*ratio*(k==0?1.f:.82f+.18f*shape());
        V3 rise=up*t.height*(k==0?1.f:.938f+.048f*shape());
        V2 origin{float(cell%4)*.25f,float(cell/4)/3.f};
        float bottom=cropped?stem[cell]:0;
        V3 root=t.base+rise*bottom;
        m.quad(root-axis*halfWidth,root+axis*halfWidth,t.base+axis*halfWidth+rise,t.base-axis*halfWidth+rise,
               {Leaves,t.tint},face,origin+V2{.0007f,(1-bottom)/3.f-.001f},origin+V2{.2493f,.001f});
    }
}
void boughs(Builder& m,Tree tree,int kind,const Ground* field) {
    V3 observer=field?field->approach(horizontal(tree.base)):V3{};
    const float h=tree.height;
    bool evergreen=kind<3 || kind==7;
    float radius=tree.radius*(kind==5 || kind==3?.68f:kind==2?.84f:1.f);
    int count=evergreen?29:23;
    auto center=[&](float t) {
        auto bend=V3{std::cos(tree.seed),0,std::sin(tree.seed)};
        float drift=(evergreen?.019f:.036f)*t*std::sin(t*4.7f+tree.seed);
        return tree.base+h*(up*t+bend*drift);
    };
    m.patch(7,3,[&](float u,float v) {
        float radius0=(.012f-.009f*v)*h*(1+.095f*std::sin(tree.seed+3*tau*u));
        return center(v*.846f)+V3{radius0*std::cos(tau*u),0,radius0*std::sin(tau*u)};
    },V3{0,0,0},{Trunk,0x534435});
    // Keep two inner layers of the distant silhouette at close range.
    // Crop the lower trunk where real bark geometry is already present.
    Tree core=tree;
    core.radius*=evergreen?.99f:.88f;
    silhouette(m,core,kind,2,true);
    for(int i=0;i<count;++i) {
        float t=(i+.5f)/count;
        float azimuth=tree.seed+i*2.39996323f+.32f*std::sin(tree.seed*7.41f+i*2.08f);
        V3 axis{std::cos(azimuth),0,std::sin(azimuth)};
        V3 out{axis.z,0,-axis.x};
        float twist=std::sin(azimuth*1.61f);
        float tier=evergreen?.153f+.655f*t:.296f+.42f*t;
        V3 root=center(tier+(evergreen?.014f:.022f)*twist);
        float reach=evergreen?1.f-.82f*t:std::sqrt(1.f-.97f*t*t);
        float span=radius*reach*(1.10f+.21f*twist);
        float rise=h*(evergreen?.001f+.078f*t+.026f*twist:.317f-.058f*t+.046f*twist);
        V3 tip=root+out*span+up*rise;
        float bank=std::sin(azimuth*1.15f);
        // Rotate in the plane perpendicular to the limb. Tilting a fixed
        // horizontal spray would shear the steep upper branches into spears.
        V3 down=unit(out*rise-up*span);
        V3 wide=evergreen?
            unit(down+axis*(1.23f*bank))*simd_distance(root,tip)*.46f:
            unit(axis+down*(.61f*bank))*radius*(.49f+.19f*reach);
        wide=branchSpan(wide,root,tip,field?observer-.5f*(root+tip):V3{});
        V3 normal=unit(out+up*(.28f+.59f*t));
        auto species=evergreen?(kind==2 || i%4==0?Spray::fir:Spray::spruce):
                     (kind==4?Spray::gum:kind==5?Spray::birch:Spray::oak);
        auto uv=Foliage::spray(species,!evergreen && (i+kind)%2);
        m.quad(root-wide,root+wide,tip+wide,tip-wide,{Bough,tree.tint},normal,
               uv.root,uv.tip);
    }
}
}
void crown(Builder& m,Tree t,bool near,const Ground* field) {
    t.tint=standTint(t);
    int kind=int(t.seed*31)%8;
    bool detailed=near && t.trackside && t.height>4.2f;
    if(detailed) return boughs(m,t,kind,field);
    if(near) m.tube(t.base,t.base+up*t.height*.36f,t.height*.0087f,{Trunk,0x5A4738},6,false);
    silhouette(m,t,kind,near?3:2);
}
// A distant crown can overlap two ground LODs, which switch independently
// of the trees. Extend its trunk to the lower surface while preserving
// the canopy height. A short shrub must still clear the higher face.
void rootedCrown(SectorBuilder& m,const Ground& field,Tree t) {
    float distant=field.surface(horizontal(t.base),true);
    float bottom=std::min(t.base.y,distant-.41f);
    t.height=std::max(t.base.y+t.height,distant+1.55f)-bottom;
    t.base.y=bottom;
    crown(m,t,false);
}
void vegetation(SectorBuilder& m,const Track& track) {
    Random random;
    for(int x=0;x<10;++x) for(int z=0;z<13;++z) {
        std::vector<Tree> cluster;
        for(int k=0;k<24;++k) {
            float px=52.f*(x+random())-19.f, pz=52.f*(z+random())-338.f;
            if((px<42 && px>0 && std::abs(pz)<93) || px<-18) continue;
            auto closest=track.project(V2{px,pz});
            if(std::abs(closest.offset)<15.8f || (px<0 && std::abs(pz)<126)) continue;
            if((std::sin(px*.046f)+std::sin(pz*.081f)+.8f*random())<-.55f) continue;
            float height=4.3f+9.8f*random();
            if(std::abs(closest.offset)<29 && random()<.5f) height*=.34f;
            constexpr U32 tints[]={0x3A4A36,0x526344,0x617242,0x616537,0x495B3B,0x6A713E};
            cluster.push_back({V3{px,terrain(px,pz)-.05f,pz},height,height*(.217f+.127f*random()),
                               tau*random(),tints[int(random()*6)],std::abs(closest.offset)<44.f});
        }
        if(cluster.empty()) continue;
        for(auto t:cluster) crown(m,t,true);
        m.finish(0,124);
        const auto index=m.batches.size()-1;
        for(auto t:cluster) crown(m,t,false);
        m.finish(124,740);
        // Both LODs must be culled and switched at the same centre. The nearest
        // silhouettes can be narrower than the distant ones even with branches.
        auto a=m.batches[index].sphere,b=m.batches.back().sphere;
        auto center=xyz(a+b)*.5f;
        float radius=std::max(a.w,b.w)+.5f*simd_distance(xyz(a),xyz(b));
        m.batches[index].sphere=m.batches.back().sphere=vec4(center,radius);
    }
    // Sparse trees along the coastal edge preserve views toward the bay.
    for(float z:{-113.f,-109.f,-68.f,-49.f,122.f}) {
        float height=8.f+3.6f*random();
        Tree tree{V3{-16.f-random()*3.f,-.10f,z},height,.27f*height,tau*random(),0x53603A};
        crown(m,tree,true);
    }
    m.finish();
    for(int k=0;k<50;++k) {
        float z=std::lerp(-259.f,245.f,random());
        float x=-23.f-random()*11.5f;
        float size=1.1f+random()*2.69f;
        V3 origin{x,terrain(x,z)-.62f,z};
        float phase=random()*tau;
        m.patch(13,7,[&](float u,float v){
            float a=u*tau,t=v*pi;
            float r=size*(.96f+.13f*std::sin(3*a+phase)*std::sin(t)+.09f*std::sin(5*t-2*a)*std::sin(t));
            return origin+r*V3{std::cos(a)*std::sin(t)+.19f*std::cos(t),.57f*std::cos(t),
                               1.27f*std::sin(a)*std::sin(t)};
        },up,{Rock,0x8A7B62});
    }
    m.finish();
}

void grassVerges(SectorBuilder& m,const Track& track,const Ground* field) {
    // Coarse world-space groups stay on the actual grass strip or beyond
    // the fence. The two leaning sprays share a root, never a camera axis.
    Random rng{0x9d08fe3du+unsigned(track.id())};
    constexpr U32 meadow[]={0x718046,0x65793E,0x819054,0x556C39};
    constexpr U32 dry[]={0x796B41,0x87784D,0x72663C,0x6B6639};
    for(float start=0;start<track.length();start+=128.f) {
        float end=std::min(start+128.f,track.length());
        for(float side:{-1.f,1.f}) {
            for(float s=start+7*rng();s<end;s+=6+8*rng()) {
                auto st=track.at(s);
                float boundary=st.boundary(side);
                bool strip=track.outerSurface(s)==Surface::grass && boundary>st.width+3.65f;
                float x=strip?st.width+2.86f+rng()*(boundary-st.width-3.6f):boundary+2.1f+7*rng();
                V2 p=st.at(side*x);
                auto ground=[&](V2 at) {return field?field->surface(at):terrain(at.x,at.y);};
                if(strip) {
                    if(track.outerSurface(s-1)!=Surface::grass || track.outerSurface(s+1)!=Surface::grass) continue;
                } else if(field) {
                    if(rng()<.39f || s<280 || s>track.length()-320) continue;
                    float clearance=0;
                    field->height(p,&clearance);
                    if(clearance<1.6f || (track.mountain() && s>1590 && s<3900)) continue;
                } else {
                    if(p.x< -16 || (p.x>0 && p.x<43 && std::abs(p.y)<106)) continue;
                    if(std::abs(track.project(p).offset)<Track::wall+1.2f) continue;
                }
                float h=strip?.14f+.18f*rng():.24f+.36f*rng();
                float radius=h*(1.28f+.74f*rng());
                float y=strip?st.world(side*x,Track::elevation(x,st.width)).y:ground(p);
                float phase=rng()*pi;
                auto tint=(track.spa()?meadow:dry)[int(4*rng())];
                for(int j=0;j<2;++j) {
                    float angle=phase+1.33f*j;
                    auto axis=V2{std::cos(angle),std::sin(angle)};
                    auto across=axis*radius*(.71f+.29f*rng());
                    auto left=p-across,right=p+across;
                    float a=strip?y-simd_dot(st.gradient(),across):ground(left);
                    float b=strip?y+simd_dot(st.gradient(),across):ground(right);
                    if(std::abs(a+b-2*y)>.08f || std::abs(a-b)>radius) continue;
                    auto rootA=xz(left,a-.055f),rootB=xz(right,b-.055f);
                    auto direction=xz(rightOf(axis));
                    auto rise=up*h*(.91f+.18f*rng())+direction*h*.14f;
                    auto uv=Foliage::spray(Spray::grass,rng()<.5f);
                    m.quad(rootA,rootB,rootB+rise,rootA+rise,{Bough,tint},unit(direction+up*.87f),uv.root,uv.tip);
                }
            }
        }
        m.finish(0,103.f);
    }
}
}
Scenery buildScenery(const Track& track,const std::filesystem::path& assets) {
    using namespace landscape;
    if(track.mountain()) return bathurst(track,assets);
    if(track.spa()) return spa(track,assets);
    SectorBuilder m;
    m.mesh.vertices.reserve(490000);
    m.mesh.indices.reserve(840000);
    auto ridge=horizon(m);
    auto ridgeSize=U32(m.mesh.indices.size())-ridge;
    circuit(m,track);
    pit(m);
    markers(m,track);
    waterfront(m);
    marshalPosts(m,track);
    vegetation(m,track);
    grassVerges(m,track);
    m.finish();
    m.mesh.validate();
    return {std::move(m.mesh),std::move(m.batches),ridge,ridgeSize,{},std::move(m.audience),{},std::move(m.lights)};
}
}
