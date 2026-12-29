#pragma once
// Shared by tire contact and the wet-road shader. The red channel of the
// existing road texture holds the same quantized lattice used here. Work
// in world metres so the field is continuous across the timing line, paint
// boundaries, camera cuts and changes of rendering resolution.
#ifndef __METAL_VERSION__
#include "core/Math.hpp"
#include <cstdint>
namespace autodromo {
#endif
namespace roadFilm {
enum : int { size=512 };
#ifdef __METAL_VERSION__
using Point=metal::float2;
#else
using Point=V2;
#endif
// Free water displaced by the contact patch and mist available to the
// air stream. The latter retains a contribution from damp aggregate.
inline float standing(float swept) {return 1.f-.88f*swept;}
inline float ejected(float swept) {return 1.f-.51f*swept;}
inline Point basin(Point p) {return Point{.157f*p.x-.090f*p.y,.090f*p.x+.157f*p.y};}
inline Point detail(Point p) {return Point{.469f*p.x+.379f*p.y,.469f*p.y-.379f*p.x}+71.5f;}
inline float coverage(float basin,float detail,float rain) {
    float t=saturate((.70f*basin+.30f*detail+.594f*rain-.86f)/.33f);
    return rain>0.f?t*t*(3.f-2.f*t):0.f;
}
inline Point smooth(Point q) {return q*q*(3.f-2.f*q);}
inline Point texel(Point p) {
#ifdef __METAL_VERSION__
    Point cell=floor(p);
#else
    Point cell{std::floor(p.x),std::floor(p.y)};
#endif
    return (cell+smooth(p-cell)+.5f)/float(size);
}
#ifndef __METAL_VERSION__
inline float noiseHash(int x,int y,int period) {
    std::uint32_t v=std::uint32_t(x&(period-1))*0x31938fa9u ^ std::uint32_t(y&(period-1))*0x5bc838cdu;
    v^=v>>16; v*=0x7feb352du;
    v^=v>>15; v*=0x846ca68bu;
    return float((v^(v>>16))>>8)/16777216.f;
}
inline float sample(Point p) {
    int x=int(std::floor(p.x)),y=int(std::floor(p.y));
    auto q=smooth(p-Point{float(x),float(y)});
    auto at=[](int i,int j){return float(int(noiseHash(i,j,size)*255.f+.5f));};
    float a=at(x,y),b=at(x,y+1);
    a+=(at(x+1,y)-a)*q.x;
    b+=(at(x+1,y+1)-b)*q.x;
    return (a+(b-a)*q.y)*(1.f/255.f);
}
#endif
}
#ifdef __METAL_VERSION__
inline float ponding(float2 p,float rain,texture2d<half> noise) {
    constexpr sampler waterTex(coord::normalized,address::repeat,filter::linear);
    float a=float(noise.sample(waterTex,roadFilm::texel(roadFilm::basin(p)),level(0)).r);
    float b=float(noise.sample(waterTex,roadFilm::texel(roadFilm::detail(p)),level(0)).r);
    return roadFilm::coverage(a,b,rain);
}
#else
inline float ponding(V2 p,float rain) {
    if(rain<=0.f) return 0;
    return roadFilm::coverage(roadFilm::sample(roadFilm::basin(p)),roadFilm::sample(roadFilm::detail(p)),rain);
}
}
#endif
