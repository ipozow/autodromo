#include "Atmosphere.hpp"
#include "sim/RoadFilm.h"
#include <dispatch/dispatch.h>
#include <array>

namespace autodromo {
namespace {
constexpr V3 rayleigh{.005802f,.013558f,.0331f}; // extinction / km
constexpr float mie=.0048f, hr=8.f, hm=1.2f, earth=6360.f;
constexpr V3 solar{1.27f,1.24f,1.212f}; // engineering exposure reference 100 klx
V3 transmittance(float r,float m) {
    V3 t=-r*rayleigh-m*mie;
    return {std::exp(t.x),std::exp(t.y),std::exp(t.z)};
}
static_assert(int(Noise::size)==roadFilm::size);
using roadFilm::noiseHash;
float field(float u,float v,int period=1024) {
    int i=int(std::floor(u)),j=int(std::floor(v));
    float a=u-i,b=v-j;
    a=a*a*(3-2*a); b=b*b*(3-2*b);
    return std::lerp(std::lerp(noiseHash(i,j,period),noiseHash(i+1,j,period),a),
                     std::lerp(noiseHash(i,j+1,period),noiseHash(i+1,j+1,period),a),b);
}
}
Atmosphere buildAtmosphere(float elevation,float azimuth) {
    Atmosphere a;
    float angle=degrees(std::clamp(elevation,2.f,88.f));
    a.sun=xz(direction(degrees(azimuth))*std::cos(angle),std::sin(angle));
    float invY=1.f/a.sun.y;
    a.direct=solar*transmittance(hr*invY,hm*invY);
    constexpr int w=Atmosphere::width,h=Atmosphere::height;
    a.sky.resize(w*h);
    std::array<V3,h> irradiance{};
    auto* texels=a.sky.data();
    auto* sums=irradiance.data();
    V3 sun=a.sun;
    dispatch_apply(h,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t y) {
        // Integrate optical depth once per elevation. The phase terms vary by azimuth.
        float v=(float(y)+.5f)/h, mu=v*v;
        float maxRay=std::sqrt(square(earth*mu)+(2*earth+60)*60)-earth*mu;
        float depthR=0,depthM=0;
        V3 rSum{},mSum{};
        constexpr int steps=64;
        for(int i=0;i<steps;++i) {
            float t0=maxRay*square(float(i)/steps),t1=maxRay*square(float(i+1)/steps);
            float t=.5f*(t0+t1);
            float altitude=std::sqrt(square(earth)+2*earth*mu*t+t*t)-earth;
            float rhoR=std::exp(-altitude/hr),rhoM=std::exp(-altitude/hm);
            float dr=rhoR*(t1-t0),dm=rhoM*(t1-t0);
            V3 path=transmittance(depthR+dr*.5f+hr*rhoR*invY,depthM+dm*.5f+hm*rhoM*invY);
            rSum+=path*dr; mSum+=path*dm;
            depthR+=dr; depthM+=dm;
        }
        V3 sum{};
        for(int x=0;x<w;++x) {
            float az=tau*((x+.5f)/w-.5f),c=std::sqrt(1-mu*mu);
            V3 ray{c*std::cos(az),mu,c*std::sin(az)};
            float cosTheta=simd_dot(ray,sun);
            constexpr float g=.765f;
            float phaseR=3.f/(16*pi)*(1+cosTheta*cosTheta);
            float phaseM=(1-g*g)/(4*pi*std::pow(1+g*g-2*g*cosTheta,1.5f));
            V3 color=solar*(rSum*rayleigh*phaseR+mSum*(mie*.90f*phaseM));
            color+=V3{.008f,.013f,.022f}*(1.3f-mu); // approximate higher orders
            texels[y*w+x]=simd_half4{static_cast<_Float16>(color.x),static_cast<_Float16>(color.y),static_cast<_Float16>(color.z),1};
            sum+=color;
        }
        sums[y]=sum*(mu*2*v*tau/(w*h));
    });
    a.diffuse=V3{};
    for(auto sum:irradiance) a.diffuse+=sum;
    return a;
}

Noise buildNoise() {
    Noise map;
    constexpr int side=Noise::size;
    map.data.resize(side*side);
    auto* data=map.data.data();
    dispatch_apply(side,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t y) {
        auto byte=[](float f){return static_cast<unsigned char>(saturate(f)*255.f+.5f);};
        for(int x=0;x<side;++x) {
            float u=float(x)/side,v=float(y)/side;
            float sum=0,w=.47f;
            for(int k=8;k<=512;k*=2) {
                sum+=w*field(u*k,v*k,k); w*=.54f;
            }
            float fine=noiseHash(x,int(y),side),medium=field(u*128,v*128,128);
            float elongated=field(u*256,v*16,256);
            data[y*side+x]=simd_uchar4{byte(fine),byte(sum),byte(medium),byte(elongated)};
        }
    });
    return map;
}
// The periodic density field is shared by the main view, mirrors and
// irradiance probe. Five octaves cost one trilinear fetch at runtime.
const std::vector<std::uint8_t>& cloudField() {
    static const auto field=[] {
        constexpr unsigned size=cloudSize;
        std::vector<std::uint8_t> data(size*size*size);
        auto cell=[&](unsigned x,unsigned y,unsigned z,unsigned mask) {
            unsigned h=0x4e65ebc1u+(x&mask)*423329u+(y&mask)*143119u+(z&mask)*8054591u;
            h^=h>>16;
            h*=0x39ac52e3u;
            h^=h>>16;
            return float(h&65535u)/65535;
        };
        // Rounded convection cells erode the edges of a broad humidity
        // field. Repeat the positions of the nuclei across the texture
        // boundary, measuring distance before wrapping the lookup.
        struct Nuclei {
            unsigned n;
            std::vector<V3> points;
            float density(V3 uv) const {
                V3 p=uv*float(n);
                V3 q=simd_fract(p);
                V3 low=p-q;
                auto key=[&](float j,int delta){return unsigned(int(j)+delta)&(n-1);};
                float d=1.f;
                for(int z=-1;z<=1;++z) for(int y=-1;y<=1;++y) {
                    unsigned start=(key(low.z,z)*n+key(low.y,y))*n;
                    for(int x=-1;x<=1;++x) {
                        V3 center=points[start+key(low.x,x)]+V3{float(x),float(y),float(z)};
                        d=std::min(d,simd_distance_squared(center,q));
                    }
                }
                return std::sqrt(d);
            }
        };
        auto nuclei=[&](unsigned side,unsigned seed) {
            Nuclei cells{side,{}};
            cells.points.reserve(side*side*side);
            for(unsigned i=0;i<side*side*side;++i) {
                auto channel=[&](unsigned k){return .064f+.872f*cell(i,seed,k,0xffff);};
                cells.points.push_back(V3{channel(0),channel(1),channel(2)});
            }
            return cells;
        };
        const auto coarse=nuclei(8,1923),fine=nuclei(16,5227);
        auto* out=data.data();
        dispatch_apply(size,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t z) {
            for(unsigned y=0;y<size;++y) for(unsigned x=0;x<size;++x) {
                V3 uv=V3{float(x),float(y),float(z)}/float(size);
                float sum=0;
                float weight=.45f;
                for(unsigned count=4;count<=64;count*=2) {
                    V3 p=uv*float(count);
                    unsigned a=unsigned(p.x),b=unsigned(p.y),c=unsigned(p.z);
                    V3 v=simd_fract(p);
                    v=v*v*(3.f-2.f*v);
                    auto layer=[&](unsigned k) {
                        auto row=[&](unsigned j) {
                            float t=cell(a,j,k,count-1);
                            return t+(cell(a+1,j,k,count-1)-t)*v.x;
                        };
                        float s=row(b);
                        return s+(row(b+1)-s)*v.y;
                    };
                    float s=layer(c);
                    sum+=weight*(s+(layer(c+1)-s)*v.z);
                    weight*=.56f;
                }
                float rolls=.51f-coarse.density(uv);
                float fray=.51f-fine.density(uv);
                float value=.49f+1.28f*(sum-.485f)+.51f*rolls+.22f*fray;
                out[(z*size+y)*size+x]=std::uint8_t(saturate(value)*255.f+.5f);
            }
        });
        return data;
    }();
    return field;
}
}
