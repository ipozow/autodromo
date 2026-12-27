#include "BathurstLand.hpp"
#include "Foliage.hpp"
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
            band(s*Track::shoulder,s*Track::gravelEnd,0,-Track::gravelFall,{Gravel,0xB59B7C});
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
    m.box(V3{25.f,2.1f,0},V3{18.f,4.3f,147.f},dark);
    for(int j=-10;j<=10;++j) {
        float z=j*6.8f;
        m.box(V3{15.84f,1.77f,z},V3{.48f,3.72f,.28f},concrete);
        m.box(V3{16.f,2.08f,z+3.35f},V3{.1f,3.29f,6.23f},j%3?steel:dark);
        for(int i=0;i<8;++i)
            m.box(V3{15.921f,.55f+i*.38f,z+3.35f},V3{.05f,.028f,6.22f},dark);
        m.box(V3{15.71f,3.96f,z+3.3f},V3{.28f,.28f,6.52f},j%3==0?red:teal);
    }
    m.box(V3{22,4.24f,0},V3{15,.49f,148},canopy);
    m.box(V3{22.8f,6.19f,0},V3{13.76f,3.6f,142},window);
    for(int i=-35;i<=35;++i) {
        m.beam(V3{15.91f,4.5f,i*2.f},V3{15.28f,7.98f,i*2.f},.103f,.078f,steel);
        if(i%5==0) m.beam(V3{15.84f,4.4f,i*2.f},V3{13.67f,8.31f,i*2.f},.16f,.15f,canopy);
    }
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
    for(float s=0;s<track.length();s+=138.f) {
        auto a=track.at(s+36);
        V3 p=xz(a.at(13.83f)), n=xz(rightOf(a.forward));
        m.tube(p-up*.27f,p+up*10.8f,.091f,steel,9);
        m.beam(p+up*10.2f,p+up*11.57f-n*4.26f,.194f,.126f,dark);
        m.beam(p+up*9.13f,p+up*11.1f-n*2.7f,.118f,.106f,steel);
        m.orientedBox(p+up*11.57f-n*3.94f,n*.748f,up*.124f,xz(a.forward)*.421f,dark);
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
    for(int j=0;j<4;++j) {
        float radius=730.f+360.f*j;
        m.patch(971,14,[&](float u,float v){
            float a=std::lerp(-1.57f,3.94f,u);
            float f=u+.011f*profile(27*u+1.7f*v,97+j)+.006f*profile(6*u+v,41+j);
            float terrace=profile(f*25,j);
            float irregular=.282f*terrace+.142f*profile(f*73,16+j)
                       +.081f*profile(f*168,31+j)+.036f*profile(f*359,12+j)+.016f*profile(f*811,5+j);
            float coastal=saturate(16.f*std::min(u,1-u));
            float tall=coastal*(72.f+66.f*j)*(1+irregular)*(.49f+.51f*saturate(1+.85f*std::sin(a)));
            float gully=std::abs(profile(f*133.f+.52f*v,77+j));
            float r=radius*(.646f+.39f*v-.04f*irregular+.023f*profile(f*39,63+j));
            float x=180.f+r*std::sin(a),z=-r*std::cos(a);
            float waves=noiseHeight(x*.8f,z*.8f)+.38f*noiseHeight(x*2.1f,z*2.f);
            return V3{x,-23.f+(v*(.81f+.19f*v))*tall+coastal*v*(13.f*waves-10.f*gully),z};
        },up,{Rock,j%2==0?0x807562U:0x8D816BU});
        m.finish();
    }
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
    for(float z:{-113.f,-109.f,-92.f,-68.f,-54.f,-49.f,-6.f,11.f,24.f,71.f,80.f,122.f}) {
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
    vegetation(m,track);
    grassVerges(m,track);
    m.finish();
    m.mesh.validate();
    return {std::move(m.mesh),std::move(m.batches),ridge,ridgeSize,{},{}};
}
}
