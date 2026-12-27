#pragma once
#include "BladePath.h"
#ifndef __METAL_VERSION__
namespace autodromo {
#endif
namespace rearGlass {
using Point=bladePath::Point;
using Pair=bladePath::Arc;
#ifdef __METAL_VERSION__
using metal::min;
using metal::max;
using metal::abs;
using metal::clamp;
using metal::normalize;
using metal::dot;
using metal::cross;
#else
using std::min;
using std::max;
using std::abs;
using std::clamp;
inline Point normalize(Point p) {return simd_normalize(p);}
inline float dot(Point a,Point b) {return simd_dot(a,b);}
inline Point cross(Point a,Point b) {return simd_cross(a,b);}
#endif

// Mirror mount, virtual camera and lens projection in chassis coordinates.
inline constexpr Point centre() {return {0,1.119f,-.272f};}
inline constexpr Point eye() {return {-.345f,1.039f,.397f};}
inline constexpr float setback() {return .36f;}
inline constexpr float slope() {return .112f;}
inline constexpr float aspect() {return 3.5f;}
inline Point normal() {
    return normalize(normalize(Point{0,-.04f,1})+normalize(eye()-centre()));
}
inline float edge(float x,float v) {
    return min(1.f-abs(x),min(v-.662f,.959f-v-.057f*x*x)*2.21f);
}
struct Hit {
    Point point;
    float border,v;
};
inline Hit intersect(Point observer,Pair at,bool tall) {
    Point n=normal(),incident=centre()-observer;
    Point back=normalize(incident-2.f*dot(n,incident)*n);
    Point right=normalize(Point{-back.z,0,back.x});
    Point up=cross(right,back);
    Point origin=centre()-back*setback();
    Point ray=back+slope()*((2.f*at.x-1.f)*aspect()*right+(1.f-2.f*at.y)*up);
    ray/=ray.z;
    Point mid=origin+ray*(1.05f-origin.z);
    if(tall) {
        mid.y=.76f+(mid.y-.76f)/1.205f;
        ray.y/=1.205f;
    }
    // Fit windscreen::surface over the exposed rear pane. The crown is
    // quartic in q = z - 1.05. The coefficient of x² accounts for the
    // changing half-width. Refine the tangent-plane hit twice.
    float q=(1.05179f-.099797f*mid.x*mid.x-mid.y)/
            (.5f+ray.y+.19959f*mid.x*ray.x-.037586f*mid.x*mid.x);
    for(int i=0;i<2;++i) {
        q=clamp(q,-.51f,.53f);
        float x=mid.x+ray.x*q;
        float crown=1.05179f+q*(-.499725f+q*(-.15137f+q*(.048524f-.033058f*q)));
        float c=.099797f+q*(-.037586f+q*(-.001618f+.008076f*q));
        float dc=-.037586f+q*(-.003236f+.024228f*q);
        float dz=-.499725f+q*(-.30274f+q*(.145572f-.132232f*q));
        q+=(crown-c*x*x-mid.y-ray.y*q)/max(.08f,ray.y-dz+dc*x*x+2.f*c*x*ray.x);
    }
    Point p=mid+q*ray;
    if(tall) p.y+=.205f*max(0.f,p.y-.76f);
    float w=.732f-.125f*clamp(2.f*(1.05179f+q*(-.499725f-.15137f*q)-.78f),0.f,1.f);
    float v=(p.z+1.09f)/2.63f;
    return {p,edge(p.x/w,v),v};
}
}
#ifndef __METAL_VERSION__
}
#endif
