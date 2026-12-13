#pragma once
#include "core/Math.hpp"
#include "Materials.h"

namespace autodromo::pilot {
// Local cockpit coordinates in metres. Hands are authored in a frame at the
// grip centre, forearms and sleeves in frames extending along their local +Z.
constexpr V3 wheel{-.345f,.755f,-.112f};
constexpr V3 helmet{-.345f,1.047f,.369f};
constexpr float upperLength=.298f, foreLength=.274f;
inline V3 column() {return unit(V3{0,.25f,1});}
inline V3 shoulder(float side) {return {wheel.x+side*.174f,.824f,.386f};}
inline V3 cuff(float side) {return {side*.022f,-.031f,.072f};}
inline float rimRadius(float sine) {
    return .172f-.031f*square(saturate((-sine-.73f)/.27f));
}
struct Arm {
    M4 hand, upper, fore;
    V3 wrist, elbow;
    float release;
};
inline Arm solve(float angle,float side) {
    float a=std::abs(angle),direction=std::copysign(1.f,angle);
    float reset=0,release=0;
    // In hairpins one glove briefly lifts, then regrips on a different
    // portion of the rim. Never force both wrists through a full revolution.
    for(int i=0;i<2;++i) {
        float start=.94f+1.73f*i+(side*direction>0?0.f:.68f);
        float t=saturate((a-start)/.67f);
        float ease=t*t*(3.f-2.f*t);
        reset+=1.73f*ease;
        release+=4*ease*(1-ease);
    }
    float gripped=angle-direction*reset;
    V3 x{1,0,0},z=column(),y=simd_cross(z,x);
    auto rotate=rotation(gripped,z);
    V3 radial=xyz(rotate*vec4(x*side,0));
    float radius=rimRadius(std::sin(gripped-angle)*side)-.003f;
    V3 origin=wheel+radial*(radius+.027f*release)+z*(.018f*release);
    M4 hand=simd_matrix(vec4(radial*side,0),rotate*vec4(y,0),vec4(z,0),vec4(origin,1));
    V3 wrist=xyz(hand*vec4(cuff(side),1)),root=shoulder(side);
    V3 axis=unit(wrist-root);
    float d=simd_distance(wrist,root);
    float along=(square(upperLength)-square(foreLength)+d*d)/(2*d);
    float bend=std::sqrt(std::max(0.f,square(upperLength)-square(along)));
    V3 pole{.324f*side,-1,.42f};
    V3 down=unit(pole-axis*simd_dot(axis,pole));
    V3 elbow=root+along*axis+down*bend;
    V3 transverse=unit(simd_cross(axis,down));
    auto segment=[&](V3 p,V3 q,float size){
        V3 alongArm=(q-p)/size;
        V3 outside=unit(simd_cross(alongArm,transverse));
        return simd_matrix(vec4(transverse,0),vec4(outside,0),vec4(alongArm,0),vec4(p,1));
    };
    return {hand,segment(root,elbow,upperLength),segment(elbow,wrist,foreLength),wrist,elbow,release};
}
}
