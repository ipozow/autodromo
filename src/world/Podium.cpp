#include "Podium.hpp"
#include <array>

namespace autodromo::podium {
namespace {
constexpr V3 X{1,0,0},Y{0,1,0},Z{0,0,1};
constexpr SurfaceStyle team{Braid,0xe9431b},white{Suede,0xe2e3df},technical{Suede,0x18202f},
    rubber{Rubber,0x12151b}, edge{Nappa,0x353943}, thread{Nappa,0xd9dde0},metal{Rim,0x98a0aa},
    gold{Polished,0xffba40},shadow{Matte,0x10161d},ink{Matte,0x192234},bright{Lamp,0xfdf8ee},
    red{Lamp,0xff4c16},champagne{Lamp,0xffcc7c},blue{Lamp,0x97dafa};
struct Profile {
    float y,x,z,offset{},side{};
};
struct Sculpture : Builder {
    template<class F> void joint(PodiumJoint joint,F build) {
        size_t first=mesh.vertices.size();
        build();
        for(size_t i=first;i<mesh.vertices.size();++i) mesh.vertices[i].tag|=unsigned(joint)<<16;
    }
    void oval(V3 center,V3 radius,SurfaceStyle surface,int slices=18,int rows=12) {
        for(int i=0;i<=rows;++i) {
            float v=float(i)/rows,angle=pi*(v-.5f);
            for(int j=0;j<=slices;++j) {
                float u=float(j)/slices,lon=tau*(u-.5f);
                V3 d{std::cos(angle)*std::sin(lon),std::sin(angle),std::cos(angle)*std::cos(lon)};
                U32 k=vertex(center+radius*d,unit(d/radius),surface,{u,v});
                if(i && j) {
                    if(i>1) tri(k-slices-2,k-slices-1,k-1);
                    if(i<rows) tri(k-slices-1,k,k-1);
                }
            }
        }
    }
    // Loft a sequence of elliptical sections. The offset of the ankle,
    // knee and hips carries the stance from the boot through the suit.
    void form(V3 base,std::initializer_list<Profile> sections,SurfaceStyle surface,
              float side=1,int resolution=28) {
        auto* row=sections.begin();
        for(unsigned i=0;i<sections.size();++i) {
            auto p=row[i],a=row[i?i-1:0],b=row[i+1<sections.size()?i+1:i];
            for(int j=0;j<=resolution;++j) {
                float u=float(j)/resolution;
                float angle=tau*(u-.5f),s=std::sin(angle),c=std::cos(angle);
                auto at=[&](Profile r){return V3{s*r.x+side*r.side,r.y,c*r.z+r.offset};};
                V3 n=unit(simd_cross(V3{c*p.x,0,-s*p.z},at(b)-at(a)));
                U32 k=vertex(base+at(p),n,surface,{u,float(i)/float(sections.size()-1)});
                if(i && j) {
                    tri(k-resolution-2,k-resolution-1,k-1);
                    tri(k-resolution-1,k,k-1);
                }
            }
        }
    }
    void suit() {
        joint(Boots,[&] {
            for(float side:{-1.f,1.f}) {
                V3 shift{.15f*side,0,side*.043f};
                form(shift,{{.012f,.058f,.14f,.071f},{.036f,.061f,.145f,.072f},
                           {.064f,.055f,.14f,.076f},{.079f,.056f,.12f,.055f},{.103f,.052f,.082f,.012f},
                           {.195f,.052f,.063f,.007f}},technical);
                form(shift,{{0,.062f,.147f,.072f},{.021f,.063f,.15f,.07f},{.027f,.059f,.145f,.07f}},rubber);
                oval(shift+V3{0,.049f,.143f},{.061f,.033f,.073f},team);
                for(int j=0;j<4;++j) {
                    V3 l=shift+V3{0,.082f+.008f*j,.145f-.015f*j};
                    tube(l-X*.031f,l+X*.031f,.0031f,thread,7);
                }
                form(shift,{{.127f,.062f,.076f},{.16f,.061f,.079f},{.173f,.065f,.08f},
                           {.186f,.065f,.076f},{.245f,.062f,.072f},{.346f,.082f,.089f,-.007f,-.005f},
                           {.446f,.077f,.089f,.016f,-.012f},{.473f,.091f,.084f,.014f,-.016f},
                           {.493f,.082f,.088f,.018f,-.018f},{.53f,.084f,.093f,.022f,-.022f},
                           {.585f,.089f,.092f,.021f,-.027f},{.75f,.10f,.116f,.011f,-.042f},
                           {.864f,.104f,.117f,.002f,-.057f},{.919f,.094f,.093f,.001f,-.065f}},technical,side);
                form(shift,{{.49f,.084f,.09f,.018f,-.018f},{.53f,.087f,.095f,.022f,-.022f},
                           {.572f,.09f,.095f,.021f,-.027f}},edge,side);
                for(int j=0;j<2;++j) {
                    auto p=shift+Z*(j*.025f);
                    tube(p+V3{side*.052f,.897f,.002f},p+V3{side*.064f,.765f,.004f},
                        j?.006f:.016f,j?thread:team,9);
                    tube(p+V3{side*.064f,.765f,.004f},p+V3{side*.063f,.588f,.018f},
                        j?.006f:.016f,j?thread:team,9);
                }
                ring(shift+Y*.197f,Y,.064f,.007f,team,18);
            }
            oval({0,.923f,0},{.205f,.132f,.131f},technical);
            form({},{{.902f,.199f,.135f},{.942f,.204f,.144f},{.989f,.185f,.136f},
                     {1.025f,.18f,.124f},{1.059f,.168f,.112f}},technical);
        });
        joint(Jacket,[&] {
            form({},{{1.018f,.169f,.115f},{1.06f,.164f,.113f},
                     {1.09f,.177f,.119f},{1.11f,.17f,.114f},{1.148f,.175f,.12f},{1.24f,.194f,.132f,.006f},
                     {1.345f,.214f,.138f,.009f},{1.435f,.22f,.118f,.006f},{1.478f,.169f,.097f},
                     {1.499f,.099f,.082f}},team);
            form({},{{.98f,.192f,.151f},{1.003f,.19f,.146f},{1.035f,.184f,.136f},
                     {1.055f,.181f,.127f},{1.072f,.176f,.121f}},technical);
            form({},{{1.13f,.177f,.121f},{1.14f,.178f,.122f}},thread);
            form({},{{1.34f,.216f,.141f,.009f},{1.382f,.219f,.135f,.008f},
                     {1.432f,.223f,.121f,.006f},{1.481f,.171f,.101f}},technical);
            tube({0,1.454f,0},{0,1.59f,0},.091f,technical,32);
            ring({0,1.495f,0},Y,.101f,.012f,thread,36);
            for(float side:{-1.f,1.f}) {
                oval(shoulder(side),{.085f,.082f,.10f},technical);
                tube({side*.058f,1.481f,.085f},{side*.207f,1.461f,.081f},.009f,white);
                tube({side*.154f,1.119f,.048f},{side*.188f,1.36f,.072f},.009f,technical);
                tube({side*.146f,1.116f,.067f},{side*.182f,1.36f,.086f},.006f,thread);
            }
            box({0,1.032f,.136f},{.062f,.041f,.012f},metal);
            box({0,1.033f,.143f},{.052f,.031f,.004f},rubber);
            tube({0,1.062f,.117f},{0,1.349f,.15f},.003f,rubber,8);
            tube({0,1.351f,.15f},{0,1.46f,.113f},.003f,rubber,8);
            for(float side:{-1.f,1.f}) {
                V3 o{side*.092f,1.391f,.13f};
                float dx=.061f,dy=.019f;
                V3 across{dx,0,-side*.017f};
                quad(o-across-Y*dy,o+across-Y*dy,o+across+Y*dy,o-across+Y*dy,
                     {WorkshopBadge,0xffffff},Z);
            }
            V3 o{0,1.254f,.143f};
            quad(o-X*.073f-Y*.041f,o+X*.073f-Y*.041f,o+X*.073f+Y*.041f,o-X*.073f+Y*.041f,
                 {Plate,0xf3f2ef},Z);
        });
    }
    void helmet() {
        joint(Lid,[&] {
            // Continuous crown, jaw guard, visor gasket and iridium shield.
            form({},{{1.503f,.096f,.121f,.022f},{1.522f,.126f,.15f,.022f},
                     {1.557f,.14f,.162f,.023f},{1.607f,.148f,.166f,.016f},
                     {1.645f,.149f,.17f,.006f},{1.72f,.143f,.164f},
                     {1.757f,.125f,.144f},{1.791f,.094f,.107f},
                     {1.812f,.052f,.058f},{1.818f,.001f,.001f}}, {HelmetShell,0xf4f6fe},1,48);
            form({},{{1.502f,.098f,.123f,.022f},{1.519f,.128f,.15f,.022f},
                     {1.531f,.135f,.157f,.022f}},rubber,1,40);
            for(int band=0;band<3;++band) {
                patch(40,9,[&](float u,float v){
                    float a=(2*u-1)*(band==1?1.26f:1.34f),corner=std::pow(std::abs(a)/1.36f,3.f);
                    float h=(band==2?.105f:.076f*v)+.003f;
                    if(!band) h=.091f*v;
                    if(band==2) h=.089f+.018f*v;
                    float y=1.609f+.015f*corner+h*(1.f-.23f*corner)+(band==1?.005f:0.f);
                    float r=1.018f+(band==1?.017f:0.f)-.062f*v*v;
                    return V3{.152f*std::sin(a)*r,y,.189f*std::cos(a)*r+.004f};
                },Z,band==1?SurfaceStyle{Visor,0x423b62}:band==2?team:rubber);
            }
            for(float side:{-1.f,1.f}) {
                V3 pivot{side*.144f,1.651f,.04f};
                tube(pivot,pivot+side*X*.017f,.031f,rubber,26);
                tube(pivot,pivot+side*X*.021f,.019f,metal,18);
                tube(pivot,pivot+side*X*.023f,.01f,technical,12);
                for(int n=0;n<3;++n)
                    oval({side*(.052f+.017f*n),1.562f+.003f*n,.178f-.008f*n},{.007f,.017f,.006f},rubber);
                oval({side*.063f,1.774f,.089f},{.027f,.022f,.025f},technical);
            }
            oval({0,1.57f,.181f},{.042f,.024f,.014f},team);
            for(int i=0;i<3;++i)
                box({0,1.56f+.009f*i,.195f},{.049f-.003f*i,.004f,.002f},rubber);
        });
    }
    void arms() {
        for(int i=0;i<2;++i) {
            float s=i?1.f:-1.f;
            joint(i?RightBicep:LeftBicep,[&] {
                form({},{{0,.08f,.083f},{.037f,.085f,.086f},{.085f,.083f,.086f},
                         {.126f,.078f,.079f},{.208f,.07f,.072f},{.245f,.074f,.07f},
                         {.276f,.067f,.065f},{upper,.061f,.065f}},team);
                form({},{{.039f,.087f,.088f},{.058f,.088f,.089f},{.105f,.084f,.085f}},white);
                ring({0,.118f,0},Y,.082f,.005f,technical,20);
                ring({0,.22f,0},Y,.071f,.006f,thread,20);
                oval(Y*upper,{.067f,.066f,.07f},technical);
            });
            joint(i?RightSleeve:LeftSleeve,[&] {
                form({},{{0,.063f,.063f},{.044f,.071f,.07f},{.092f,.066f,.065f},
                         {.159f,.056f,.057f},{.185f,.06f,.057f},{.20f,.055f,.052f},
                         {.243f,.048f,.05f},{lower,.037f,.037f}},technical);
                form({},{{.095f,.067f,.065f},{.133f,.063f,.064f},{.155f,.061f,.062f}},team);
                ring({0,.172f,0},Y,.057f,.006f,thread,22);
                form({},{{.202f,.061f,.063f},{.247f,.056f,.056f},{.29f,.044f,.043f},
                         {lower,.041f,.042f}},rubber);
                ring({0,.215f,0},Y,.06f,.005f,white,24);
            });
            joint(i?RightFist:LeftFist,[&] {
                oval({s*.016f,0,-.009f},{.044f,.055f,.043f},rubber);
                oval({s*.042f,.001f,-.011f},{.021f,.043f,.035f},white);
                for(int k=0;k<4;++k) {
                    V3 knuckle={s*.016f,.032f-.021f*k,.024f};
                    oval(knuckle,{.033f,.0125f,.021f},edge,14,9);
                    oval(knuckle-X*s*.019f,{.022f,.0125f,.018f},technical,14,9);
                    oval(knuckle+Z*.017f,{.013f,.006f,.005f},team,10,6);
                }
                oval({-s*.019f,.036f,-.003f},{.024f,.021f,.036f},rubber);
            });
        }
    }
    void trophy() {
        joint(Cup,[&] {
            tube(-Y*.176f,-Y*.121f,.096f,rubber,48);
            ring(-Y*.13f,Y,.097f,.004f,gold,48);
            ring(-Y*.169f,Y,.097f,.004f,gold,48);
            form({},{{-.122f,.089f,.089f},{-.11f,.086f,.086f},{-.1f,.059f,.059f},
                     {-.092f,.038f,.038f},{-.071f,.024f,.024f},{-.048f,.022f,.022f},
                     {-.034f,.032f,.032f},{-.025f,.052f,.052f},{-.015f,.071f,.071f},
                     {.012f,.101f,.101f},{.04f,.115f,.115f},{.09f,.122f,.122f},
                     {.13f,.119f,.119f},{.157f,.129f,.129f},{.168f,.141f,.141f},
                     {.174f,.14f,.14f},{.174f,.134f,.134f},{.15f,.121f,.121f},
                     {.119f,.114f,.114f},{.071f,.114f,.114f},{.04f,.107f,.107f},
                     {.015f,.087f,.087f},{-.014f,.001f,.001f}},gold,1,72);
            for(int i=0;i<28;++i) {
                float a=tau*i/28;
                V3 ray{std::cos(a),0,std::sin(a)};
                tube(ray*.073f-Y*.015f,ray*.114f+Y*.038f,.0027f,gold,7);
            }
            ring(.042f*Y,Y,.115f,.004f,gold,64);
            ring(.151f*Y,Y,.127f,.0035f,gold,64);
            for(float side:{-1.f,1.f}) {
                V3 a=X*side*grip;
                tube(a-Y*.058f,a+Y*.08f,.013f,gold,16);
                tube(a-Y*.058f,X*side*.094f+Y*.008f,.011f,gold);
                tube(a+Y*.08f,a+X*side*.02f+Y*.136f,.011f,gold);
                tube(a+X*side*.02f+Y*.136f,X*side*.129f+Y*.136f,.012f,gold);
                oval(a+X*side*.02f+Y*.136f,{.015f,.015f,.015f},gold);
                oval(a-Y*.058f,{.014f,.014f,.014f},gold);
            }
            tube(Z*.102f+Y*.094f,Z*.124f+Y*.094f,.042f,rubber,36);
            ring(Z*.123f+Y*.094f,Z,.041f,.004f,gold,36);
            for(int j=-1;j<=1;++j) {
                V3 a=X*(j*.015f)+Y*.094f+Z*.126f;
                beam(a-Y*.016f-X*.006f,a+Y*.016f+X*.006f,.009f,.004f,gold,Z);
            }
        });
    }
};
}
Mesh actor() {
    Sculpture m;
    m.suit();
    m.helmet();
    m.arms();
    m.trophy();
    return std::move(m.mesh);
}

Mesh stage() {
    Sculpture m;
    // LED wall with staggered illuminated fins and a black-glass stage.
    m.quad({-18,-.004f,10},{18,-.004f,10},{18,-.004f,-8},{-18,-.004f,-8},{Carbon,0x161c29},Y);
    m.quad({-18,-1,-1.65f},{18,-1,-1.65f},{18,12,-1.65f},{-18,12,-1.65f},
           {Screen,0x101520},Z);
    for(int j=0;j<3;++j) {
        V3 p=home(j);
        float height=p.y;
        V3 base=p-Y*height;
        m.box(base+Y*(height*.5f),{1.25f,height,1.105f},ink);
        m.box(p-Y*.036f,{1.27f,.072f,1.132f},shadow);
        m.box(p-Y*.058f,{1.273f,.015f,1.138f},j?bright:champagne);
        m.box(base+Y*.025f,{1.252f,.036f,1.111f},j?blue:red);
        auto o=base+Y*(.48f*height)+Z*.555f;
        float dy=std::min(.161f,.28f*height);
        m.quad(o-X*.55f-Y*dy,o+X*.55f-Y*dy,o+X*.55f+Y*dy,o-X*.55f+Y*dy,
               {Plate,0xffffff},Z,{float(2*j),0},{float(2*j+1),1});
        for(float side:{-1.f,1.f}) {
            for(int i=0;i<3;++i) {
                V3 stripe=o+X*(.415f*side+.043f*(i-1));
                m.beam(stripe-Y*dy-X*.034f,stripe+Y*dy+X*.034f,.023f,.008f,j?metal:gold,Z);
            }
        }
    }
    for(float side:{-1.f,1.f}) {
        for(int j=0;j<11;++j) {
            float x=side*(2.75f+.39f*j);
            V3 foot{x,0,-1.35f};
            V3 top{x+1.79f,5,-1.35f};
            m.beam(foot,top,.183f,.165f,shadow,Z);
            m.beam(foot+Z*.096f,top+Z*.096f,.045f,.023f,j%4==0?champagne:j%3==0?blue:metal,Z);
        }
        for(int k=0;k<5;++k) {
            V3 center{side*(2.104f+.45f*k),.12f,-.667f};
            m.box(center,{.342f,.229f,.319f},rubber);
            m.tube(center,center+Y*.18f+Z*.084f,.135f,shadow,24);
            m.tube(center+Y*.175f+Z*.084f,center+Y*.187f+Z*.09f,.105f,k%2?blue:bright,24);
        }
    }
    m.tube({-9,.045f,-.62f},{9,.045f,-.62f},.018f,bright);
    m.tube({-9,.109f,-.81f},{9,.109f,-.81f},.014f,blue);
    // An immutable seed per paper strip. The vertex shader integrates a
    // short launch, drag-limited fall, flutter and spin for each piece.
    for(unsigned i=0;i<1030;++i) {
        auto seed=i*1597334677u+3812015801u;
        V3 p{float(seed&0xffff)/65536.f,float(seed>>16)/65536.f,float(i)};
        std::array tones{0xffb736u,0xeadcbfu,0xf99a17u,0x96d6fdu,0xf7f7f7u,0xf84f15u};
        m.quad(p,p,p,p,{Flag,tones[(seed>>18)%tones.size()]},Z);
    }
    return std::move(m.mesh);
}
}
