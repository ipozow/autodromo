#include "Check.hpp"
#include "world/Specular.hpp"
#include "core/Math.hpp"
using namespace autodromo;

// Integrate incident directions directly, without visible-normal sampling.
// The cosine coordinate makes the angular grid uniform in solid angle.
static V2 reference(double nv,double rough) {
    constexpr unsigned rows=400,columns=800;
    double a2=std::pow(rough,4);
    double vx=std::sqrt(1-nv*nv),sv=std::sqrt(a2+(1-a2)*nv*nv);
    double scale=0,bias=0;
    for(unsigned y=0;y<rows;++y) {
        double nl=(y+.5)/rows;
        double sine=std::sqrt(1-nl*nl),sl=std::sqrt(a2+(1-a2)*nl*nl);
        for(unsigned x=0;x<columns;++x) {
            double lx=sine*std::cos((x+.5)*tau/columns);
            double vh=std::sqrt(.5*(1+nv*nl+vx*lx));
            double nh=(nv+nl)/(2*vh);
            double denom=1+(a2-1)*nh*nh;
            double value=a2*nl/(denom*denom*(nl*sv+nv*sl));
            double fc=std::pow(1-vh,5);
            scale+=value*(1-fc);
            bias+=value*fc;
        }
    }
    return V2{float(scale/(rows*columns)),float(bias/(rows*columns))};
}

// For very smooth surfaces a grid over incident directions misses the
// highlight. Instead integrate over all half-vector slopes with density
// D(H) * N.H, discarding backfaces. This includes grazing-angle masking.
static V2 nearMirror(double nv) {
    constexpr unsigned rows=2048,columns=512;
    constexpr double a=.003,a2=a*a;
    double vx=std::sqrt(1-nv*nv),sv=std::sqrt(a2+(1-a2)*nv*nv);
    double scale=0,bias=0;
    for(unsigned i=0;i<rows;++i) {
        double r=(i+.5)/rows;
        double t=a*std::sqrt(r/(1-r));
        double nh=1./std::sqrt(1+t*t);
        for(unsigned j=0;j<columns;++j) {
            double vh=nh*(nv+vx*t*std::cos(tau*(j+.5)/columns));
            double nl=2*vh*nh-nv;
            if(nl<=0.) continue;
            double sl=std::sqrt(a2+(1-a2)*nl*nl);
            double weight=2*nl*vh/(nh*(nv*sl+nl*sv));
            double fc=std::pow(1-vh,5);
            scale+=weight*(1-fc);
            bias+=weight*fc;
        }
    }
    return V2{float(scale/(rows*columns)),float(bias/(rows*columns))};
}

int main() {
    constexpr auto n=SpecularTable::side;
    auto& table=SpecularTable::shared();
    CHECK(&table==&SpecularTable::shared());
    auto read=[&](unsigned x,unsigned y) {
        auto pair=table.texels[y*n+x];
        return V2{float(pair.x),float(pair.y)};
    };
    for(unsigned y=0;y<n;++y) for(unsigned x=0;x<n;++x) {
        V2 value=read(x,y);
        CHECK(simd_reduce_min(value)>=0 && simd_reduce_add(value)<=1.0006f);
    }
    CHECK(read(n-1,0).x>.999f && read(n-1,0).y<.0001f);
    float grazing=simd_reduce_max(simd_abs(nearMirror(.5/n)-read(0,0)));
    std::printf("Near mirror | grazing error %.6f\n",grazing);
    CHECK(grazing<.004f);
    float worst=0;
    for(unsigned x:{9u,28u,46u,73u,94u}) for(unsigned y:{31u,47u,68u,94u}) {
        auto exact=reference((x+.5)/n,(y+.5)/n);
        float e=simd_reduce_max(simd_abs(exact-read(x,y)));
        worst=std::max(worst,e);
    }
    std::printf("GGX factors | maximum error versus solid-angle quadrature %.6f\n",worst);
    CHECK(worst<.004f);
}
