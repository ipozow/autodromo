#include "Pit.hpp"

namespace autodromo::pit {
namespace {
constexpr V3 xAxis{1,0,0},up{0,1,0},zAxis{0,0,1};
constexpr SurfaceStyle shell{Matte,0x263340}, charcoal{Matte,0x101720}, trim{Matte,0x667887},
    dark{Anodized,0x243446}, bright{Polished,0x919da6}, copper{Anodized,0xe77224},
    pearl{Matte,0xdfe8ed}, vinyl{Nappa,0x222733}, suit{Suede,0x24384b},
    team{Braid,0xff551b}, band{Matte,0xe4eaed}, glass{BuildingGlass,0x0c273c},
    rubber{Rubber,0x191e24}, iceBar{Lamp,0xc7e5ff}, redBar{Lamp,0xff4116},
    black{Matte,0x0a0e14};
struct Shop : Builder {
    unsigned station{};
    template<class Fn> void bone(unsigned joint,Fn&& build) {
        auto start=mesh.vertices.size();
        build();
        for(auto i=start;i<mesh.vertices.size();++i) mesh.vertices[i].u=float(station*stride+joint);
    }
    // A rounded set of closed profiles for soft goods. Analytic ellipsoid
    // normals avoid a hard seam at the gloves, shoulders and helmet.
    void oval(V3 center,V3 size,SurfaceStyle style,int slices=12,int rings=8) {
        for(int j=0;j<=rings;++j) {
            float a=pi*(float(j)/rings-.5f);
            for(int i=0;i<=slices;++i) {
                float b=tau*i/slices;
                V3 d{std::cos(a)*std::cos(b),std::sin(a),std::cos(a)*std::sin(b)};
                U32 k=vertex(center+size*d,unit(d/size),style);
                if(i && j) {
                    if(j>1) tri(k-slices-2,k-1,k-slices-1);
                    if(j<rings) tri(k-1,k,k-slices-1);
                }
            }
        }
    }
    void coverall(V3 from,V3 to,float a,float b,SurfaceStyle style,unsigned detail=12) {
        V3 axis=unit(to-from);
        V3 right=unit(simd_cross(axis,zAxis),xAxis),across=simd_cross(axis,right);
        auto first=U32(mesh.vertices.size());
        constexpr float width[]{.77f,1.f,.923f,1.016f,.966f,1.043f,.9f,.74f};
        constexpr float along[]{0,.082f,.23f,.42f,.526f,.744f,.861f,1.f};
        for(unsigned j=0;j<8;++j) {
            float t=along[j],size=std::lerp(a,b,t)*width[j];
            for(unsigned i=0;i<=detail;++i) {
                float angle=tau*i/detail;
                V3 outward=right*std::cos(angle)+across*std::sin(angle);
                V3 p=from+(to-from)*t+outward*(size*(1.f+.036f*std::sin(j+angle*4)));
                U32 k=vertex(p,unit(outward+axis*(j==0?-.5f:j==7?.5f:0.f)),style);
                if(i && j) {
                    tri(k-detail-2,k-detail-1,k);
                    tri(k-detail-2,k,k-1);
                }
            }
        }
        for(unsigned i=1;i<detail;++i) {
            tri(first,first+i+1,first+i);
            U32 end=first+7*(detail+1);
            tri(end,end+i,end+i+1);
        }
    }
    void wheel(V3 center,int detail) {
        tube(center-xAxis*.122f,center+xAxis*.122f,.325f,rubber,detail);
        for(float side:{-1.f,1.f}) {
            auto p=center+xAxis*(side*.12f);
            auto d=xAxis*side;
            ring(p,d,.282f,.058f,rubber,detail,8);
            ring(p+d*.06f,d,.282f,.005f,detail==36?SurfaceStyle{Stripe,0x243442}:trim,detail,6);
            tube(p-d*.01f,p+d*.026f,.237f,black,detail);
            ring(p+d*.028f,d,.228f,.01f,bright,detail,5);
            for(int i=0;i<10;++i) {
                auto t=tau*i/10;
                auto ray=up*std::cos(t)+zAxis*std::sin(t);
                beam(p+d*.041f+.046f*ray,p+.22f*ray+.038f*d,.026f,.018f,trim,xAxis);
            }
            tube(p,p+d*.053f,.056f,dark,16);
            ring(p+d*.056f,d,.031f,.006f,copper,16,5);
        }
        tube(center-.096f*xAxis,center+.096f*xAxis,.342f,rubber,detail,false);
    }
    void mechanic() {
        // A kneeling stance, one boot planted under the raised knee and
        // the opposite shin and toe flat on the concrete.
        bone(floor,[&] {
            V3 knee{1.766f,.117f,-.182f},hip=belt-zAxis*.106f;
            V3 ankle{2.154f,.108f,-.244f};
            coverall(hip,knee,.123f,.1f,suit);
            coverall(knee,ankle,.103f,.076f,suit);
            oval(knee,{.114f,.111f,.113f},vinyl);
            coverall(ankle,ankle+.195f*xAxis,.084f,.066f,vinyl);
            oval(ankle+V3{.102f,-.046f,.0f},{.157f,.059f,.088f},vinyl,16);
            oval(ankle+V3{.11f,-.081f,.0f},{.151f,.026f,.08f},black,16);
            for(int i=0;i<4;++i)
                beam(ankle+V3{.062f+i*.031f,-.007f,-.041f},ankle+V3{.065f+i*.031f,-.007f,.041f},.008f,.009f,trim);
            for(float s:{-1.f,1.f})
                beam(knee+V3{.016f,.044f,.097f*s},ankle+V3{.004f,.037f,.077f*s},.011f,.01f,team);
            V3 bent{1.65f,.388f,.278f};
            V3 foot{1.918f,.117f,.33f};
            coverall(belt+zAxis*.096f,bent,.127f,.115f,suit);
            coverall(bent,foot,.109f,.092f,suit);
            oval(bent,{.111f,.101f,.116f},vinyl);
            oval(foot-V3{.048f,.031f,0},{.172f,.071f,.077f},vinyl);
            oval(foot-V3{.055f,.09f,0},{.168f,.026f,.075f},black,18);
            for(float side:{-1.f,1.f}) {
                beam(bent+V3{.025f,.055f,side*.066f},foot+V3{0,.056f,side*.075f},.025f,.016f,team);
                oval(foot+V3{-.075f,-.027f,.066f*side},{.075f,.017f,.008f},trim,9,6);
            }
            tube(bent+V3{.073f,-.083f,.013f},bent+V3{.097f,-.103f,.019f},.111f,vinyl);
            oval(bent-xAxis*.105f,{.022f,.084f,.083f},charcoal);
            beam(foot-V3{.096f,.008f,-.069f},foot+V3{.054f,0,.069f},.018f,.016f,team);
            oval(belt,{.161f,.14f,.208f},suit);
        });
        bone(body,[&] {
            oval({1.942f,.689f,0},{.152f,.299f,.196f},suit,18,11);
            oval({1.881f,.857f,0},{.147f,.126f,.246f},team,22,12);
            oval({1.924f,.837f,0},{.158f,.13f,.189f},suit,18,12);
            tube({1.859f,.9f,0},{1.848f,.969f,0},.124f,dark,19);
            tube({1.855f,.939f,0},{1.854f,.946f,0},.127f,band,19);
            beam({1.729f,.845f,0},{1.828f,.554f,0},.011f,.016f,black);
            beam({1.728f,.837f,.054f},{1.735f,.828f,.132f},.024f,.049f,pearl);
            for(float z:{-.084f,.084f})
                beam({2.057f,.573f,z},{2.084f,.783f,z},.006f,.008f,trim);
            for(float side:{-1.f,1.f}) {
                oval(shoulder(side),{.096f,.086f,.091f},suit);
                beam({1.977f,.525f,.162f*side},{1.873f,.889f,side*.219f},.016f,.018f,band);
            }
            tube({1.998f,.502f,0},{1.991f,.557f,0},.189f,vinyl,22);
            box({2.136f,.619f,-.04f},{.075f,.142f,.097f},dark);
            tube({2.134f,.669f,-.06f},{2.058f,.81f,-.06f},.008f,black);
            for(int j=-2;j<=2;++j)
                beam({2.075f,.72f,.039f*j-.019f},{2.03f,.811f,.039f*j+.016f},.023f,.018f,pearl,zAxis);
            tube({1.864f,.916f,0},chin,.084f,vinyl);
        });
        bone(head,[&] {
            V3 center=chin+V3{-.026f,.083f,0};
            oval(center,{.153f,.166f,.138f},pearl,32,20);
            // A curved visor seated inside a bevelled, ventilated chin guard.
            auto shellBand=[&](float bottom,float top,float length,float width,SurfaceStyle style) {
                constexpr unsigned sections=28;
                for(int j=0;j<=4;++j) for(unsigned i=0;i<=sections;++i) {
                    float a=(i/float(sections)-.5f)*2.84f;
                    float y=std::lerp(bottom,top,j*.25f);
                    float taper=std::sqrt(std::max(.13f,1.f-square(y/.178f)));
                    V3 n=unit(V3{-std::cos(a),y*7.4f,std::sin(a)});
                    V3 p=center+V3{-length*std::cos(a)*taper,y,width*std::sin(a)*taper};
                    U32 k=vertex(p,n,style);
                    if(j && i) {
                        tri(k-sections-2,k-sections-1,k);
                        tri(k-sections-2,k,k-1);
                    }
                }
            };
            shellBand(-.124f,-.05f,.191f,.149f,pearl);
            shellBand(-.115f,-.101f,.196f,.152f,team);
            shellBand(-.064f,.073f,.167f,.147f,charcoal);
            shellBand(-.054f,.059f,.172f,.15f,glass);
            shellBand(.064f,.082f,.174f,.155f,team);
            for(int j=-1;j<=1;++j) {
                float z=j*.032f;
                beam(center+V3{-.083f,.141f,z},center+V3{.085f,.141f,z},.012f,.014f,dark);
            }
            ring(center-.071f*up,up,.125f,.005f,dark,24,6);
            for(float s:{-1.f,1.f}) {
                tube(center+zAxis*(s*.115f),center+zAxis*(s*.152f),.059f,dark,16);
                tube(center+zAxis*(s*.151f),center+zAxis*(s*.154f),.045f,team,16);
                tube(center+zAxis*(s*.153f),center+zAxis*(s*.158f),.016f,bright,12);
            }
            beam(center+V3{-.151f,.067f,-.058f},center+V3{-.151f,.067f,.058f},.012f,.01f,black);
            for(int i=-1;i<=1;++i)
                box(center+V3{-.168f,-.078f,.026f*i},{.014f,.017f,.014f},black);
        });
        for(unsigned side=0;side<2;++side) {
            bone(armLeft+side,[&] {
                coverall(V3{},up*upperLength,.087f,.075f,suit);
                tube(.088f*up,.125f*up,.086f,team);
                tube(.136f*up,.145f*up,.084f,band);
                tube(.225f*up,.261f*up,.084f,vinyl);
                for(float s:{-1.f,1.f})
                    beam({.083f*s,.154f,-.014f},{.073f*s,.306f,-.014f},.012f,.008f,team);
                oval(up*upperLength,{.082f,.083f,.082f},vinyl);
            });
            bone(sleeveLeft+side,[&] {
                coverall(V3{},up*foreLength,.079f,.053f,suit);
                tube(.19f*up,.25f*up,.067f,team);
                tube(.25f*up,.269f*up,.059f,band);
                tube(.269f*up,.319f*up,.059f,black);
                for(float y:{.283f,.301f})
                    ring(y*up,up,.059f,.002f,trim,12,4);
            });
            bone(gloveLeft+side,[&] {
                oval({-.032f,0,0},{.086f,.044f,.058f},vinyl,12,7);
                for(int k=-1;k<=2;++k)
                    oval({-.099f,.005f,(k-.5f)*.021f},{.044f,.022f,.0136f},charcoal,7,5);
                oval({-.043f,.012f,(side?-.055f:.055f)},{.046f,.021f,.02f},team,9,5);
            });
        }
        bone(wrench,[&] {
            tube({.082f,0,0},{.294f,0,0},.065f,copper,18);
            tube({.13f,0,0},{.19f,0,0},.069f,black,18);
            tube({.232f,0,0},{.25f,0,0},.067f,bright,18);
            beam({.163f,0,0},{.202f,-.125f,0},.042f,.055f,black);
            box({.212f,-.125f,0},{.145f,.056f,.121f},shell);
            box({.212f,-.149f,0},{.148f,.013f,.124f},team);
            for(float s:{-1.f,1.f}) {
                for(int j=0;j<5;++j)
                    box({.171f+.019f*j,-.114f,s*.061f},{.012f,.022f,.005f},black);
                tube({.132f,.009f,s*.062f},{.132f,.009f,s*.071f},.012f,bright,8);
            }
            for(int i=0;i<10;++i) {
                V3 p{0,.042f*std::cos(tau*i/10),.042f*std::sin(tau*i/10)};
                tube(p+.293f*xAxis,p+.296f*xAxis,.009f,black,7);
            }
        });
        bone(socket,[&] {
            tube({-.028f,0,0},{.086f,0,0},.036f,bright,8);
            tube({.018f,0,0},{.055f,0,0},.043f,dark,12);
        });
        bone(spare,[&] {wheel({},36);});
    }
    void bay() {
        bone(floor,[&] {
            box({0,2.15f,5.06f},{13.8f,4.3f,.25f},shell);
            for(int j=-6;j<=6;++j) {
                float x=j*.97f;
                box({x,1.568f,4.86f},{.95f,2.98f,.14f},j%2?vinyl:charcoal);
                box({x,2.88f,4.77f},{.89f,.034f,.025f},iceBar);
                box({x,.15f,4.75f},{.87f,.029f,.04f},trim);
                box({x+.36f,1.43f,4.74f},{.043f,.54f,.038f},bright);
                for(int k=0;k<4;++k)
                    box({x,2.27f+.043f*k,4.768f},{.41f,.016f,.024f},black);
            }
            box({0,1.9875f,4.603f},{4.91f,1.585f,.212f},black);
            box({0,1.9875f,4.487f},{4.75f,1.455f,.026f},{PitNumber,0x36414f});
            box({0,3.36f,4.26f},{13.6f,.42f,1.35f},charcoal);
            box({0,3.11f,4.24f},{13.55f,.064f,1.35f},team);
            box({0,3.064f,3.73f},{13.48f,.022f,.14f},iceBar);
            for(float side:{-1.f,1.f}) {
                box({side*5.62f,2.03f,0},{.168f,4.25f,10.15f},shell);
                for(int j=-4;j<=4;++j) {
                    box({side*5.46f,1.58f,float(j)},{.19f,3.18f,.974f},vinyl);
                    box({side*5.342f,2.64f,float(j)},{.035f,.22f,.98f},j%2?pearl:team);
                    box({side*5.316f,2.92f,float(j)},{.033f,.043f,.96f},iceBar);
                }
                // Paint-lined bottles, tool drawers, brakes and wheel stands.
                for(int j=0;j<3;++j) {
                    V3 p{side*(2.54f+.337f*j),0,3.78f};
                    tube(p+.16f*up,p+1.324f*up,.146f,j?pearl:copper,16);
                    oval(p+1.33f*up,{.146f,.11f,.146f},j?pearl:copper);
                    tube(p+1.398f*up,p+1.52f*up,.045f,dark,10);
                    tube(p+1.503f*up,p+1.542f*up,.066f,bright,12);
                    for(float h:{.22f,.904f,1.08f}) tube(p+h*up,p+(h+.052f)*up,.149f,dark,16);
                }
                V3 cart{side*3.997f,0,2.03f};
                box(cart+.623f*up,{1.51f,.92f,.72f},dark);
                box(cart+1.09f*up,{1.56f,.064f,.776f},bright);
                for(float s:{-1.f,1.f}) for(float z:{-.272f,.272f}) {
                    auto p=cart+V3{s*.59f,.106f,z};
                    tube(p-.047f*xAxis,p+.047f*xAxis,.106f,black);
                }
                for(int j=0;j<6;++j) {
                    auto p=cart+V3{0,.271f+j*.137f,-.376f};
                    box(p,{1.441f,.127f,.045f},j==5?team:shell);
                    box(p+.035f*up-.032f*zAxis,{1.326f,.022f,.043f},bright);
                }
                box(cart+1.42f*up,{.08f,.64f,.088f},dark);
                box(cart+1.85f*up,{1.536f,.863f,.098f},black);
                box(cart+V3{0,1.85f,-.053f},{1.45f,.781f,.01f},{Screen,0x445563});
                for(int j=0;j<4;++j) wheel({side*(3.66f+j*.369f),.35f,-.49f},22);
                for(int k=0;k<6;++k) {
                    auto p=V3{side*(4.65f-.114f*k),1.241f,1.937f};
                    tube(p-.126f*up,p+.063f*up,.039f,k%3?pearl:team,10);
                    tube(p+.059f*up,p+.11f*up,.022f,bright,10);
                }
                auto post=V3{side*3.48f,0,-2.85f};
                box(post+1.356f*up,{.095f,2.712f,.108f},bright);
                box(post+V3{-.81f*side,2.653f,0},{1.695f,.112f,.108f},charcoal);
                box(post+V3{-.81f*side,2.58f,0},{1.676f,.021f,.075f},iceBar);
            }
            // Small hydraulic platforms located just inboard of the sills.
            for(float x:{-.679f,.679f}) for(float z:{-1.f,1.f}) {
                V3 p{x,0,z};
                tube(p,p+.076f*up,.097f,black,18);
                tube(p,p+.201f*up,.049f,bright,14);
            }
            for(int i=-3;i<=3;++i) {
                box({i*1.46f,3.727f,3.92f},{1.365f,.063f,2.11f},vinyl);
                if(i) box({i*1.46f,3.68f,3.92f},{.27f,.038f,2.04f},iceBar);
            }
        });
        bone(jack,[&] {
            for(float x:{-.679f,.679f}) for(float z:{-1.f,1.f}) {
                V3 p{x,0,z};
                tube(p+.022f*up,p+.139f*up,.063f,dark);
                tube(p+.095f*up,p+.161f*up,.099f,copper);
            }
        });
        bone(signal,[&] {
            box({-1.908f,2.39f,-2.8f},{.071f,.471f,.079f},trim);
            box({-1.908f,2.148f,-2.8f},{.53f,.223f,.094f},black);
            for(int j=-1;j<=1;++j) {
                V3 p{-1.908f+j*.145f,2.148f,-2.8f};
                tube(p-.076f*zAxis,p+.076f*zAxis,.067f,redBar,18);
            }
        });
    }
};
}
Mesh buildBox() {
    Shop builder;
    builder.bay();
    for(unsigned i=1;i<=4;++i) {
        builder.station=i;
        builder.mechanic();
    }
    builder.mesh.validate();
    return std::move(builder.mesh);
}
}
