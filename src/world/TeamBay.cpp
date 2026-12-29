#include "SectorBuilder.hpp"

namespace autodromo::landscape {
namespace {
constexpr SurfaceStyle coal{Matte,0x10161F},slate{Matte,0x293543},screen{Matte,0x050C12},
    cabinet{Matte,0x415167},pale{Matte,0xDBE3E8},ice{Luminaire,0xCFE8FF},
    tires{Matte,0x191B20},amber{Matte,0xF7B131},lined{Matte,0x101520};
constexpr U32 colours[]{0x05BDAA,0xF16618,0xCA234A};
constexpr U32 cloth[]{0x123D48,0x263244,0x372033};

// A profile is specified by height and the two horizontal radii. A single
// ring per change of slope keeps small silhouettes cheap in the long views.
struct Band {float h,w,d;};
void engineer(SectorBuilder& m,V3 foot,V3 facing,unsigned team,unsigned seed) {
    V3 side=simd_cross(up,facing);
    float scale=.953f+.022f*(seed%5);
    auto first=m.mesh.vertices.size();
    auto at=[&](float x,float y,float z) {return foot+(x*side+y*up+z*facing)*scale;};
    SurfaceStyle kit{Matte,cloth[team]},trim{Matte,colours[team]};
    auto form=[&](float x,float z,std::initializer_list<Band> shape,SurfaceStyle style,unsigned sides=7) {
        bool start=true;
        for(auto [h,w,d]:shape) {
            for(unsigned j=0;j<=sides;++j) {
                float a=tau*j/sides;
                V3 u=side*std::cos(a),v=facing*std::sin(a);
                U32 k=m.vertex(at(x,h,z)+scale*(u*w+v*d),unit(u*d+v*w),style);
                if(!start && j) {
                    m.tri(k-sides-2,k-sides-1,k);
                    m.tri(k-sides-2,k,k-1);
                }
            }
            start=false;
        }
    };
    // Cuffs are segments of the sleeve itself. Stacking cylinders on
    // the elbow leaves dark holes when the taper intersects the band.
    enum StripePattern { plain,armBand,sock,cuff };
    auto sleeve=[&](V3 from,V3 to,float r0,float r1,StripePattern pattern=plain) {
        V3 axis=unit(to-from),a=unit(simd_cross(axis,side)),b=simd_cross(axis,a);
        constexpr int steps=7;
        auto row=[&](float t,float width,float slope,SurfaceStyle style,bool attach) {
            float r=std::lerp(r0,r1,t)*width;
            auto center=from+(to-from)*t;
            for(int i=0;i<=steps;++i) {
                auto n=std::cos(tau*i/steps)*a+std::sin(tau*i/steps)*b;
                U32 k=m.vertex(center+n*r,unit(n+axis*slope),style);
                if(i && attach) {
                    m.tri(k-steps-2,k-steps-1,k);
                    m.tri(k-steps-2,k,k-1);
                }
            }
        };
        row(-.067f,.76f,-.63f,kit,false);
        row(.074f,1,.06f,kit,true);
        if(pattern==armBand) {
            row(.074f,1,.06f,trim,false);
            row(.347f,1,.06f,trim,true);
            row(.347f,1,.06f,kit,false);
            row(.414f,.971f,.06f,kit,true);
            row(.414f,.971f,.06f,pale,false);
            row(.482f,.99f,.06f,pale,true);
            row(.482f,.99f,.06f,kit,false);
        } else {
            row(.56f,.966f,.06f,kit,true);
        }
        if(pattern==sock || pattern==cuff) {
            row(.666f,1.f,.04f,kit,true);
            row(.666f,1.f,.04f,trim,false);
            row(.756f,1.012f,.03f,trim,true);
            row(.756f,1.012f,.03f,kit,false);
        }
        row(.826f,1.071f,.07f,kit,true);
        row(1.07f,.86f,.53f,kit,true);
    };
    auto block=[&](V3 p,float w,float h,float d,SurfaceStyle style) {
        m.orientedBox(p,side*(w*.5f),up*(h*.5f),facing*(d*.5f),style);
    };
    bool radio=seed%3==0, tablet=seed%3==1;
    float stance=(seed%2?.079f:-.051f);
    for(float s:{-1.f,1.f}) {
        float z=stance*s;
        auto ankle=at(.183f*s,.102f,z), knee=at(.135f*s,.519f,.024f+z*.61f);
        auto hip=at(.095f*s,.931f,0);
        sleeve(hip,knee,.125f,.098f);
        sleeve(knee,ankle,.098f,.075f,sock);
        m.beam(hip+side*(.121f*s),knee+side*(.102f*s),.027f,.016f,trim,facing);
        auto sole=at(.183f*s,.026f,z+.058f);
        block(sole,.167f,.052f,.269f,screen);
        m.tube(sole-.071f*facing+up*.06f,sole+.138f*facing,.082f,coal,8);
        m.tube(sole-.085f*facing,ankle+.058f*up,.083f,coal,8);
        m.tube(knee+.03f*up,knee-.049f*up,.104f,slate,8);
        V3 shoulder=at(.211f*s,1.427f,0);
        V3 elbow=at(.287f*s,1.14f,.056f),hand=at(.143f*s,.965f,.194f);
        if(radio && s>0) {
            elbow=at(.342f,1.313f,.244f);
            hand=at(.153f,1.682f,.086f);
        } else if(tablet) {
            elbow=at(.254f*s,1.132f,.084f);
            hand=at(.177f*s,1.217f,.379f);
        } else if(s<0 || radio) {
            elbow=at(.324f*s,1.179f,-.08f);
            hand=at(.188f*s,.984f,.084f);
        }
        sleeve(shoulder+up*.023f,elbow,.088f,.069f,armBand);
        auto wrist=unit(hand-elbow);
        sleeve(elbow,hand,.073f,.055f,cuff);
        m.tube(elbow-wrist*.037f,elbow+wrist*.031f,.076f,slate,8);
        m.tube(hand-wrist*.063f,hand+wrist*.051f,.067f,coal,7);
        m.tube(hand+up*.042f,hand+.063f*wrist+up*.032f,.038f,slate,6);
        m.tube(at(s*.123f,1.678f,.043f),at(s*.167f,1.678f,.043f),.064f,coal,8);
        m.tube(at(s*.166f,1.678f,.043f),at(s*.174f,1.678f,.043f),.05f,trim,8);
    }
    form(0,0,{{.808f,.173f,.122f},{.942f,.201f,.154f},{1.06f,.178f,.14f},
              {1.37f,.239f,.153f},{1.457f,.243f,.151f}},kit,9);
    form(0,0,{{1.437f,.248f,.156f},{1.494f,.211f,.132f},{1.537f,.094f,.086f}},trim,9);
    form(0,0,{{.957f,.205f,.159f},{1.035f,.199f,.152f}},coal,9);
    form(0,0,{{1.026f,.204f,.153f},{1.043f,.201f,.15f}},pale,9);
    block(at(-.101f,1.355f,.138f),.083f,.044f,.012f,pale);
    block(at(.151f,1.048f,-.117f),.104f,.161f,.058f,coal);
    m.tube(at(.165f,1.111f,-.116f),at(.178f,1.277f,-.138f),.013f,coal,5);
    block(at(-.007f,1.262f,.153f),.011f,.39f,.012f,slate);
    block(at(-.02f,.997f,.157f),.094f,.054f,.028f,slate);
    for(int j=-1;j<=1;++j)
        m.beam(at(.081f+.024f*j,1.329f,.144f),at(.094f+.024f*j,1.374f,.144f),.014f,.012f,pale);
    for(float s:{-1.f,1.f}) {
        m.beam(at(.172f*s,1.095f,.052f),at(.219f*s,1.39f,.047f),.028f,.016f,trim);
        m.beam(at(.152f*s,1.066f,.082f),at(.188f*s,1.331f,.092f),.012f,.008f,pale);
    }
    m.tube(at(0,1.51f,0),at(0,1.622f,.035f),.101f,coal,8,false);
    // Two-tone shell, smoked shield, peak and intercom.
    form(0,.044f,{{1.532f,.093f,.121f},{1.558f,.127f,.162f},{1.608f,.139f,.183f},
                  {1.632f,.144f,.185f}},pale,13);
    form(0,.044f,{{1.565f,.131f,.167f},{1.58f,.135f,.176f}},trim,13);
    auto visor=m.mesh.vertices.size();
    form(0,.044f,{{1.622f,.146f,.192f},{1.673f,.153f,.19f},{1.731f,.144f,.171f}},
         {Matte,0x091D32},16);
    auto trimStart=m.mesh.vertices.size();
    form(0,.044f,{{1.718f,.151f,.19f},{1.741f,.152f,.177f}},trim,14);
    form(0,.044f,{{1.734f,.148f,.179f},{1.774f,.139f,.159f},{1.805f,.116f,.128f},
                  {1.83f,.082f,.093f},{1.842f,.041f,.047f},{1.846f,.001f,.001f}},
         seed%3==2?trim:pale,14);
    block(at(0,1.606f,.225f),.092f,.023f,.019f,coal);
    if(tablet) {
        V3 middle=at(0,1.234f,.379f);
        m.orientedBox(middle,side*.19f,up*.088f+facing*.086f,(up-facing)*.011f,coal);
        m.orientedBox(middle+(up-facing)*.014f,side*.171f,up*.077f+facing*.074f,(up-facing)*.004f,trim);
    }
    // Displacement at the shoulders is measured in metres, with an
    // identical phase on every vertex including patches and the radio.
    for(auto i=first;i<m.mesh.vertices.size();++i) {
        auto& v=m.mesh.vertices[i];
        auto lean=(facing+.47f*side)*(.061f*std::max(0.f,v.y-foot.y-.849f));
        v.tag=PitCrew;
        v.u=float(seed%31)+.5f+lean.x+(i>=visor && i<trimStart?32.f:0.f);
        v.v=lean.z;
    }
}
}

// Local Z points out toward the track. The same service bay works on
// opposite sides of pit lane, including reversed lettering and depth.
void teamBay(SectorBuilder& m,V3 threshold,V3 outward,float width,float lintel,unsigned index) {
    auto right=simd_cross(up,outward);
    float r=width*.5f;
    auto at=[&](float x,float y,float z){return threshold+right*x+up*y+outward*z;};
    auto block=[&](float x,float y,float z,float w,float h,float d,SurfaceStyle style) {
        m.orientedBox(at(x,y,z),right*(.5f*w),up*(.5f*h),outward*(.5f*d),style);
    };
    auto label=[&](float x,float h,float z,float w,float y,SurfaceStyle style,unsigned tile) {
        auto p=at(x,h,z),dx=right*(w*.5f),dy=up*(y*.5f);
        bool badge=style.material==WorkshopBadge;
        m.quad(p-dx-dy,p+dx-dy,p+dx+dy,p-dx+dy,style,outward,
               {tile+.002f,badge?.932f:0.f},{tile+.998f,badge?.068f:1.f});
    };
    unsigned team=(index/2)%3;
    float hand=index%2?1.f:-1.f;
    SurfaceStyle trim{Matte,colours[team]},paint{Matte,cloth[team]};
    // Keep a full landing beneath the forward set of boots. Extra
    // vertices on the slab receive occlusion under tyres and furniture.
    constexpr SurfaceStyle deck{Concrete,0x747F87};
    block(0,-.217f,-3.011f,width+.174f,.39f,8.202f,deck);
    m.patch(18,21,[&](float u,float v){return at(width*(u-.5f),.002f,1.081f-v*8.152f);},
            up,deck,V2{width,8.152f});
    block(0,-.033f,1.083f,width,.072f,.038f,steel);
    for(float s:{-1.f,1.f}) block(s*(r-.239f),.005f,.993f,.393f,.012f,.086f,amber);
    block(0,1.995f,-6.889f,width+.25f,4.44f,.47f,coal);
    block(0,lintel-.017f,-3.58f,width,.16f,7.11f,slate);
    block(0,lintel-.277f,-.114f,width-.02f,.404f,.485f,paint);
    block(0,lintel-.461f,.148f,width-.02f,.061f,.057f,trim);
    label(.16f,lintel-.254f,.136f,1.143f,.343f,{WorkshopBadge,paint.color},team);
    for(float s:{-1.f,1.f}) {
        block(s*(r+.044f),1.91f,-3.53f,.18f,4.133f,7.01f,slate);
        block(s*(r-.097f),1.533f,-3.56f,.088f,2.979f,6.94f,paint);
        block(s*(r-.162f),2.52f,-3.56f,.054f,.209f,6.94f,trim);
        block(s*(r-.164f),2.668f,-3.56f,.056f,.04f,6.94f,pale);
        block(s*(r-.109f),1.416f,-.031f,.155f,2.818f,.11f,trim);
        for(int j=0;j<3;++j) {
            float z=-1.226f-2.129f*j;
            block(s*(r-.161f),1.362f,z,.039f,2.72f,.056f,coal);
            block(s*r*.43f,lintel-.134f,z,width*.405f,.104f,.292f,coal);
            block(s*r*.43f,lintel-.196f,z,width*.391f,.03f,.194f,ice);
        }
        block(s*1.374f,.009f,-3.101f,.069f,.006f,5.914f,trim);
    }
    for(int j=-2;j<=2;++j) {
        block(j*1.062f,1.245f,-6.37f,1.026f,2.444f,.529f,j%2?cabinet:slate);
        block(j*1.062f+.396f,1.176f,-6.07f,.051f,.61f,.089f,steel);
    }
    block(0,2.133f,-6.04f,4.624f,.84f,.123f,coal);
    label(0,2.15f,-5.966f,2.132f,.773f,{WorkshopBadge,coal.color},team);
    // Workbench on the lit side. The small monitor is tied to the same
    // timing line as the large gantry display. Alternate previous / live.
    float cart=hand*(r-1.028f);
    block(cart,.61f,-.547f,1.413f,.982f,.692f,paint);
    block(cart,1.145f,-.547f,1.444f,.073f,.732f,steel);
    block(cart,1.473f,-.719f,.099f,.666f,.08f,slate);
    block(cart,1.743f,-.719f,1.423f,.571f,.118f,screen);
    label(cart,1.746f,-.655f,1.306f,.391f,{TrackClock,0x050910},index%4==3);
    block(cart,1.989f,-.648f,1.301f,.042f,.022f,trim);
    block(-cart,1.627f,-2.485f,1.404f,3.25f,.746f,coal);
    block(-cart,2.904f,-2.06f,1.377f,.086f,.131f,ice);
    block(-cart,2.74f,-2.061f,1.38f,.198f,.162f,trim);
    label(-cart,2.307f,-2.105f,1.15f,.457f,{WorkshopBadge,coal.color},team);
    m.finish(0,329);

    for(int j=0;j<5;++j) {
        block(cart,.256f+j*.177f,-.172f,1.364f,.16f,.073f,j==4?trim:slate);
        block(cart,.313f+j*.177f,-.127f,1.226f,.027f,.046f,steel);
    }
    for(float s:{-1.f,1.f}) {
        auto wheel=at(cart+.579f*s,.107f,-.281f);
        m.tube(wheel-right*.039f,wheel+right*.039f,.107f,screen,7);
    }
    for(int i=0;i<3;++i) {
        auto p=at(cart+hand*(.559f-i*.116f),1.187f,-.382f);
        m.tube(p,p+up*.263f,.048f,i?trim:pale,7);
        m.tube(p+up*.263f,p+up*.347f,.023f,coal,6);
    }
    if(index%3==2) {
        // Bottle cart with safety straps and regulators.
        block(-cart,.129f,-.66f,1.176f,.216f,.631f,coal);
        for(int i=-1;i<=1;++i) {
            auto p=at(-cart+.346f*i,.21f,-.654f);
            m.tube(p,p+up*1.321f,.155f,i?trim:pale,10);
            m.tube(p+up*1.31f,p+up*1.418f,.114f,steel,8);
            m.tube(p+up*1.407f,p+up*1.566f,.043f,coal,7);
            m.tube(p+up*1.472f,p+up*1.506f,.071f,amber,7);
        }
        for(float y:{.449f,1.192f}) block(-cart,y,-.489f,1.127f,.079f,.051f,slate);
    } else {
        for(int j=0;j<4;++j) {
            V3 wheel=at(-cart,.151f+j*.291f,-.658f)+right*(j%2?.03f:0.f);
            m.tube(wheel-up*.144f,wheel+up*.144f,.344f,tires,13);
            m.tube(wheel-up*.103f,wheel-up*.082f,.347f,amber,13,false);
            m.tube(wheel+up*.069f,wheel+up*.126f,.348f,lined,13,false);
        }
        auto p=at(-cart,1.171f,-.658f)+right*.03f;
        m.tube(p,p+up*.011f,.236f,screen,12);
        m.tube(p+up*.016f,p+up*.022f,.218f,slate,12);
    }
    // Cantilever air feed and the weighted, flexible end of the line.
    float hose=hand*(r-.426f);
    block(hose,2.682f,-.21f,.148f,.171f,2.673f,trim);
    m.beam(at(hose,3.063f,-.18f),at(hose,2.713f,1.075f),.059f,.059f,steel);
    auto cord=[&](float t) {
        return at(hose-hand*.105f*std::sin(pi*t),2.61f-1.469f*t,
                  1.056f-.171f*t-.31f*std::sin(pi*t));
    };
    for(int j=0;j<8;++j) m.beam(cord(j*.125f),cord((j+1)*.125f),.033f,.033f,coal);
    m.tube(cord(1),cord(1)-up*.126f,.045f,amber,6);
    // Stations remain clear of the service driving line, even on the
    // compact coastal apron. Crews use the narrow shoulders of the bay.
    float z=index%4==0?.543f:.156f;
    engineer(m,at(.974f*hand,.008f,z),unit(outward-.41f*hand*right),team,index);
    if(index%4!=1) {
        engineer(m,at(-.936f*hand,.008f,-.48f),unit(.726f*outward+hand*right),team,index+13);
        if(index%4==2)
            engineer(m,at(-.129f*hand,.008f,-.153f),unit(.433f*outward-hand*right),team,index+17);
    }
    m.finish(0,127);
}
}
