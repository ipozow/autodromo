#include "Check.hpp"
#include "render/Irradiance.h"
#include "core/Math.hpp"
using namespace autodromo;
int main() {
    // Independent integrals of constant radiance, a linear gradient and a
    // quadratic lobe. Use a non-axial direction to exercise the cross terms.
    const V4 axis=vec4(unit(V3{.27f,.61f,-.74f}),0);
    Irradiance field{};
    double area=0;
    for(unsigned face=0;face<6;++face) for(unsigned lane=0;lane<ProbeSide*ProbeSide;++lane) {
        V4 d=probeRay(lane,face);
        CHECK(std::abs(simd_length(xyz(d))-1)<1.e-6f && d.w>0);
        area+=d.w;
        float t=simd_dot(d,axis);
        V4 incident{1.f,1+t,t*t,0};
        for(unsigned k=0;k<ProbeTerms;++k)
            field.coefficient[k]+=incident*(d.w*diffuseWeight(k,d));
    }
    CHECK(std::abs(area/(4*pi)-1.)<.0011);
    for(auto& value:field.coefficient) value*=float(4*pi/area);
    float worst=0;
    for(int y=-8;y<=8;++y) for(int x=-8;x<=8;++x) for(int z=-8;z<=8;++z) {
        if(!x && !y && !z) continue;
        auto n=vec4(unit(V3{float(x),float(y),float(z)}),0);
        auto measured=probeLight(field,n)/pi;
        float t=simd_dot(n,axis);
        V4 expected{1,1+(2.f/3.f)*t,.25f*(1.f+t*t),0};
        worst=std::max(worst,simd_reduce_max(simd_abs(measured-expected)));
    }
    std::printf("Irradiance | %.6f sr, worst absolute error %.7f / pi\n",area,worst);
    CHECK(worst<.0004f);
}
