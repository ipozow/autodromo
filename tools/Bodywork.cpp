// Original coachwork for the Cala R4 and Filo V8. Wheel centres and the
// safety cell are shared with Bruma. Bumpers, fenders, ducts and aero are
// built directly on each car's continuous parametric skin.
#include "Bodywork.hpp"
#include "sim/Vehicle.hpp"

namespace autodromo {
namespace {
constexpr V3 up{0,1,0},aft{0,0,1},across{1,0,0};
constexpr SurfaceStyle carbon{Carbon,0x20252B,Body},black{Matte,0x0A0E13,Body},
    trim{Polished,0xC9D4D9,Body}, grille{Grille,0x272C31,Body},
    lamp{HeadLight,0xE9F8FF,Body},tail{RearLight,0xFF1A0D,Body},
    stop{StopLight,0xF91004,Body},white{ReverseLight,0xAABBCC,Body};
float lobe(float x) {return std::exp(-x*x);}
void edge(Builder& m,auto point,int n,float radius,SurfaceStyle material) {
    V3 p=point(0.f);
    for(int i=1;i<=n;++i) {
        V3 q=point(float(i)/n);
        m.tube(p,q,radius,material,7,false);
        p=q;
    }
}
void plate(Builder& m,V3 p) {
    m.box(p,{.413f,.108f,.014f},carbon);
    auto a=across*.194f,b=up*.045f;
    p+=aft*.008f;
    m.quad(p-a+b,p+a+b,p+a-b,p-a-b,{Plate,0x0E1319,Body},aft);
    for(float s:{-1.f,1.f}) m.tube(p+s*across*.199f,p+s*across*.199f+aft*.004f,.003f,trim,7);
}
void exhaust(Builder& m,V3 tip,float radius) {
    m.tube(tip-aft*.19f,tip,radius,trim,34,false);
    m.tube(tip-aft*.09f,tip-aft*.011f,radius-.005f,black,34);
    m.ring(tip,aft,radius-.003f,.005f,trim,34,7);
    m.ring(tip-aft*.008f,aft,radius-.011f,.003f,carbon,34,6);
}

struct Skin {
    bool gt;
    SurfaceStyle finish;
    float nose() const {return gt?-2.274f:-2.091f;}
    float stern() const {return gt?2.235f:2.047f;}
    float width(float z) const {
        float front=lobe((z+Vehicle::front)/.61f),rear=lobe((z-Vehicle::rear)/.62f);
        float center=gt?.932f:.899f;
        float shoulders=gt?.079f*front+.108f*rear:.068f*front+.078f*rear;
        float taper=gt?.112f*square(saturate((-z-1.72f)/.56f))+.062f*square(saturate((z-1.78f)/.46f))
                     :.105f*square(saturate((-z-1.53f)/.57f))+.108f*square(saturate((z-1.61f)/.47f));
        return center+shoulders-taper;
    }
    V3 upper(float x,float z) const {
        float u=std::abs(x);
        float f=lobe((z+1.31f)/.65f),r=lobe((z-1.38f)/.71f);
        float sill=.72f+.055f*std::tanh((z+.17f)*1.9f);
        float hood=gt?sill-.208f*square(saturate((-z-1.18f)/1.13f))+.063f*lobe((z-1.67f)/.74f)
                     :sill+.067f*lobe((z+1.47f)/.78f)-.091f*square(saturate((-z-1.58f)/.53f))+.084f*lobe((z-1.84f)/.59f);
        float shoulder=gt?(.239f*f+.16f*r)*lobe((u-.858f)*5.3f)-.052f*lobe((u-.478f)*6)*f
                         :(.121f*f+.087f*r)*lobe((u-.817f)*4.8f)+.031f*lobe(u*3)*f;
        return {width(z)*x,hood+shoulder-.021f*x*x-.049f*std::pow(u,21.f),z};
    }
    V3 flank(float s,float z,float t) const {
        float d=std::min(std::abs(z+Vehicle::front),std::abs(z-Vehicle::rear));
        float bottom=gt?.115f:.164f;
        if(d<.399f) bottom=d<.38f?Vehicle::radius+std::sqrt(std::max(0.f,square(.38f)-d*d)):
            std::lerp(Vehicle::radius,bottom,(d-.38f)/.019f);
        float waist=gt?.129f*lobe((z-.53f)*2.3f)*lobe((t-.62f)*4.f)
                      :.021f*lobe((z+.04f)*1.6f)*lobe((t-.7f)*4.f);
        float x=width(z)+.014f*std::sin(pi*t)-.039f*t*t-waist;
        if(gt) x+=.009f*lobe((t-.294f+.13f*z)*21.f);
        return {s*x,std::lerp(upper(s,z).y,bottom,t),z};
    }
    V3 face(float x,float v,bool rear=false,float lift=0) const {
        float z=rear?stern():nose();
        float curve=(gt?.061f:.045f)*std::sin(pi*v)*(1-.72f*x*x);
        auto side=flank(1,z,1-v);
        float y=std::lerp(gt?.115f:.164f,upper(x,z).y,v);
        return {side.x*x,y,z+(rear?1.f:-1.f)*(curve+lift)};
    }
    void shell(Builder& m) const {
        m.patch(76,154,[&](float u,float v){return upper(2*u-1,std::lerp(nose(),stern(),v));},up,{Deck,finish.color,Body});
        for(bool rear:{false,true}) m.patch(64,22,[&](float u,float v){
            return face(u*2-1,v,rear);
        },rear?aft:-aft,finish);
        m.box({0,gt?.126f:.176f,(nose()+stern())*.5f},{1.48f,.052f,stern()-nose()-.09f},carbon);
        for(float s:{-1.f,1.f}) {
            V3 out=across*s;
            m.patch(260,21,[&](float u,float v){return flank(s,std::lerp(nose(),stern(),u),v);},out,finish);
            for(float z0:{-Vehicle::front,Vehicle::rear}) {
                auto lip=[&](float t){
                    float z=z0+.386f*std::cos(t*pi);
                    return V3{s*(width(z)-.023f),Vehicle::radius+.387f*std::sin(t*pi),z};
                };
                m.patch(72,3,[&](float u,float v){return lip(u)-out*(.21f*v+.014f);},-up,black);
                edge(m,lip,46,gt?.018f:.012f,gt?carbon:finish);
                if(gt) edge(m,[&](float t){return lip(t)+out*.016f+up*.011f;},46,.005f,finish);
            }
            // Door shut lines with returns that follow the waist of the car.
            for(float z:{-.786f,.486f})
                edge(m,[&](float v){return flank(s,z+.065f*v,.01f+.926f*v)+out*.002f;},21,.003f,black);
            edge(m,[&](float u){return flank(s,-.723f+1.267f*u,.936f)+out*.0025f;},28,.003f,black);
            edge(m,[&](float u){return flank(s,.215f+.171f*u,.169f)+out*.009f;},8,.012f,gt?carbon:trim);
            edge(m,[&](float u){
                float z=std::lerp(nose()+.042f,-.982f,u);
                return upper(s*(.567f+.062f*u),z)+up*.0018f;
            },28,.0028f,black);
            edge(m,[&](float u){return flank(s,-.86f+1.82f*u,.961f)+out*.006f;},28,gt?.031f:.016f,carbon);
        }
    }
    void cala(Builder& m) const {
        auto front=[&](float x,float t,float lift=.01f){return face(x,t,false,lift);};
        // A single rounded lower intake and two chrome-rimmed projectors.
        auto mouth=[&](float u,float v){
            float a=u*2-1;
            return front(a*(.612f-.049f*v),.069f+.074f*a*a+v*(.443f-.113f*a*a));
        };
        m.patch(40,10,mouth,-aft,grille);
        for(float side:{0.f,1.f}) edge(m,[&](float t){return mouth(t,side);},32,.009f,carbon);
        for(float v:{.23f,.45f,.67f,.86f}) edge(m,[&](float t){return mouth(t,v)-aft*.006f;},21,.005f,carbon);
        for(float s:{-1.f,1.f}) {
            auto surround=[&](float u,float v) {
                float a=tau*u;
                return front(s*(.763f+.174f*std::cos(a)*v),.702f+.263f*std::sin(a)*v,.012f);
            };
            m.patch(48,7,surround,-aft,black);
            for(auto [r,mat]:{std::pair{1.f,trim},std::pair{.812f,lamp},std::pair{.41f,trim}})
                edge(m,[&](float t){return surround(t,r)-aft*.012f;},40,r>.5f?.011f:.005f,mat);
            m.patch(28,5,[&](float u,float v){return surround(u,v*.361f)-aft*(.025f-.01f*v*v);},-aft,lamp);
            edge(m,[&](float t){return front(s*(.681f+.206f*t),.23f+.021f*t);},10,.013f,lamp);
            // Body-coloured rockers and a narrow aluminium lower trim.
            m.beam({s*.931f,.151f,-.876f},{s*.935f,.149f,.951f},.083f,.055f,finish);
            edge(m,[&](float t){return flank(s,-.827f+1.71f*t,.815f)+across*s*.011f;},24,.006f,trim);
            for(int k=0;k<3;++k)
                edge(m,[&](float t){return flank(s,-.75f+k*.061f+t*.041f,.20f+.256f*t)+across*s*.003f;},7,.013f,carbon);
            // Two ivory bonnet stripes clear the base of the windshield.
            auto stripe=SurfaceStyle{Paint,0xF4F3D9,Body};
            m.patch(5,26,[&](float u,float v){return upper(s*(.028f+.123f*u),std::lerp(nose(),-1.02f,v))+up*.0024f;},up,stripe);
            m.patch(5,7,[&](float u,float v){return front(s*(.028f+.123f*u),.59f+.41f*v,.0024f);},-aft,stripe);
        }
        for(int i=-1;i<=1;++i)
            m.beam(front(.056f*i+.021f,.664f,.011f),front(.056f*i-.021f,.806f,.011f),.017f,.009f,trim,aft);
        auto rear=[&](float x,float t,float lift=.009f){return face(x,t,true,lift);};
        m.patch(48,8,[&](float u,float v){return rear((u*2-1)*.952f,.458f+.416f*v);},aft,carbon);
        for(float s:{-1.f,1.f}) {
            for(float off:{.51f,.772f}) {
                auto ring=[&](float t,float r) {
                    float a=tau*t;
                    return rear(s*(off+.115f*std::cos(a)*r),.67f+.145f*std::sin(a)*r,.031f);
                };
                m.patch(32,4,[&](float u,float v){return ring(u,v)-aft*.007f;},aft,black);
                edge(m,[&](float u){return ring(u,1.064f);},36,.007f,trim);
                edge(m,[&](float u){return ring(u,.837f);},36,.013f,tail);
                edge(m,[&](float u){return ring(u,.472f);},32,.013f,stop);
                if(off<.6f) edge(m,[&](float u){return ring(u,.214f);},25,.008f,white);
            }
            exhaust(m,V3{s*.577f,.253f,stern()+.093f},.065f);
        }
        edge(m,[&](float u){return rear((u*2-1)*.921f,.914f);},44,.008f,trim);
        edge(m,[&](float u){return rear((u*2-1)*.215f,.942f);},14,.009f,stop);
        m.patch(48,4,[&](float u,float v){return upper((u*2-1)*.925f,stern()-.11f*(1-v))+up*.031f*v;},up,finish);
        m.patch(48,2,[&](float u,float v){return upper((u*2-1)*.925f,stern())+up*.031f*v;},aft,finish);
        plate(m,V3{0,.55f,stern()+.067f});
    }
    void filo(Builder& m) const {
        auto front=[&](float x,float t,float lift=.008f){return face(x,t,false,lift);};
        m.patch(56,11,[&](float u,float v){
            float x=(u*2-1)*(.97f-.044f*v);
            return front(x,.034f+.671f*v-.096f*v*x*x);
        },-aft,grille);
        auto lip=[&](float u,float v) {
            float x=u*2-1;
            return V3{1.016f*x,.094f+.014f*x*x,-2.446f+.202f*x*x+.386f*v};
        };
        m.patch(48,6,lip,up,carbon);
        m.patch(48,2,[&](float u,float v){return lip(u,0)-up*.023f*v;},-aft,carbon);
        edge(m,[&](float t){return lip(t,0);},44,.006f,finish);
        for(float s:{-1.f,1.f}) {
            V3 out=across*s;
            // A diagonal bridge splits the cooling mouth into three inlets.
            auto bridge=[&](float u,float v){return front(s*(.468f+.133f*v+.078f*u),.04f+.656f*v,.032f);};
            m.patch(4,14,bridge,-aft,finish);
            edge(m,[&](float t){return bridge(0,t);},10,.008f,carbon);
            m.tube(lip(.5f+.184f*s,.03f),front(.373f*s,.63f,.022f),.009f,trim,9);
            for(int i=0;i<5;++i)
                m.beam(front(s*(.071f+i*.08f),.089f,.014f),front(s*(.071f+i*.09f),.67f,.018f),.013f,.032f,carbon);
            auto lens=[&](float u,float v) {
                float x=s*(.51f+.465f*u);
                return front(x,.724f+.061f*u+v*(.25f-.065f*u),.013f);
            };
            m.patch(26,5,lens,-aft,black);
            for(float v:{.27f,.73f}) edge(m,[&](float t){return lens(.05f+.923f*t,v)-aft*.005f;},22,.008f,lamp);
            edge(m,[&](float t){return front(s*(.93f-.063f*t),.882f-.601f*t,.024f);},17,.012f,lamp);
            for(int i=0;i<2;++i) {
                m.patch(17,4,[&](float u,float v){
                    return V3{s*(.741f+.234f*u+.052f*v),.173f+.116f*i+.096f*u*u,-2.318f+.226f*u+.061f*v};
                },up,carbon);
            }
            // Twin radiators with inset vanes and scalloped fender exits.
            for(int group=0;group<2;++group) {
                auto scoop=[&](float u,float v) {
                    float x=group?.761f+.164f*u:.158f+.341f*u+.055f*v;
                    float z=group?-1.674f+.568f*v:-1.98f+.147f*u+.545f*v;
                    return upper(s*x,z)+up*.004f;
                };
                m.patch(15,18,scoop,up,black);
                for(int i=0;i<7;++i) {
                    m.patch(15,3,[&](float u,float v) {
                        return scoop(.021f+.956f*u,.028f+i*.138f+.089f*v)+up*(.003f+.014f*v);
                    },up,carbon);
                }
            }
            // Carbon blade turns air into the cutaway intake behind the door.
            auto scoop=[&](float u,float v){
                return flank(s,.338f+.603f*u-.063f*v,.861f-v*(.198f+.46f*u))+out*.007f;
            };
            m.patch(32,12,scoop,out,grille);
            for(float v:{0.f,1.f}) edge(m,[&](float t){return scoop(t,v);},26,.022f,carbon);
            for(float v:{.21f,.4f,.59f,.78f}) edge(m,[&](float t){return scoop(t,v);},24,.009f,carbon);
            m.beam({s*.981f,.124f,-.87f},{s*1.012f,.115f,.95f},.15f,.069f,carbon);
            m.beam({s*1.059f,.115f,-.83f},{s*1.09f,.122f,.918f},.011f,.022f,finish);
            m.quad({s*1.033f,.122f,.524f},{s*1.048f,.441f,.887f},
                   {s*1.022f,.482f,.989f},{s*1.04f,.106f,.949f},carbon,out);
        }
        m.patch(12,44,[&](float u,float v) {
            return upper((2*u-1)*.118f,std::lerp(nose(),-.991f,v))+up*.002f;
        },up,carbon);
        auto rear=[&](float x,float t,float lift=.012f){return face(x,t,true,lift);};
        m.patch(55,14,[&](float u,float v){
            float x=.972f*(u*2-1);
            return rear(x,.226f+.678f*v+.042f*x*x);
        },aft,grille);
        for(float s:{-1.f,1.f}) {
            // Segmented flying chevrons and fine secondary brake LEDs.
            for(int i=0;i<9;++i) {
                float x=.284f+.074f*i;
                edge(m,[&](float u){return rear(s*(x+.048f*u),.596f+.233f*u+.044f*x,.035f);},7,.016f,tail);
                edge(m,[&](float u){return rear(s*(x+.036f*u),.521f+.081f*u,.037f);},5,.01f,stop);
            }
            edge(m,[&](float u){return rear(s*(.24f+.712f*u),.894f+.044f*u,.033f);},25,.009f,tail);
            edge(m,[&](float u){return rear(s*(.316f+.144f*u),.415f,.036f);},9,.009f,white);
            exhaust(m,V3{.131f*s,.344f,stern()+.147f},.085f);
            for(float x:{.371f,.59f,.771f}) {
                m.orientedBox({s*x,.182f,2.17f},across*.009f,up*.091f,V3{0,.047f,.225f},carbon);
            }
        }
        m.patch(45,8,[&](float u,float v){
            float x=2*u-1;
            return V3{x*.957f,.077f+.178f*v,.148f*v+2.181f-.058f*x*x};
        },aft,carbon);
        plate(m,V3{0,.566f,stern()+.091f});
        // Twin-element airfoil, swan-neck pylons and separate wing endplates.
        for(float s:{-1.f,1.f}) {
            V3 point=upper(.476f*s,1.764f);
            m.beam(point-up*.014f,{s*.42f,1.295f,1.966f},.033f,.125f,carbon);
            m.beam({s*.42f,1.294f,1.966f},{s*.42f,1.213f,2.193f},.033f,.063f,carbon);
            m.orientedBox({s*1.028f,1.254f,2.099f},across*.009f,{0,.108f,-.014f},{0,.026f,.251f},carbon);
            m.beam({s*1.037f,1.232f,1.879f},{s*1.037f,1.352f,2.301f},.009f,.026f,finish);
        }
        for(int i=0;i<2;++i) {
            auto blade=[&](float u,float v) {
                float x=u*2-1;
                return V3{x*1.028f,1.179f+.077f*i+.038f*v+.013f*x*x-.024f*std::sin(pi*v),
                          1.958f+.223f*i+(i?.146f:.251f)*v-.076f*x*x};
            };
            m.patch(48,9,blade,up,carbon);
            for(float t:{0.f,1.f}) edge(m,[&](float u){return blade(u,t);},35,.012f,carbon);
        }
    }
};
}

void buildSkin(Builder& m,Car model) {
    Skin body{model==Car::filo,{Paint,paintColor(model),Body}};
    body.shell(m);
    if(body.gt) body.filo(m);
    else body.cala(m);
}
}
