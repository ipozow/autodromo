#pragma once
#include "core/Math.hpp"
#include "Materials.h"
#include "RearGlass.h"

namespace autodromo::pilot {
// Local cockpit coordinates in metres. Hands are authored in a frame at the
// grip centre, forearms and sleeves in frames extending along their local +Z.
constexpr V3 wheel{-.345f,.755f,-.112f};
constexpr V3 helmet{-.345f,1.047f,.369f};
constexpr V3 eye=rearGlass::eye(),mirror=rearGlass::centre();
inline V3 mirrorNormal() {return rearGlass::normal();}
// Small, restrained motion relative to the harness. The suspension
// already filters the force impulses. Its angles survive a lap replay
// and exclude the grade and banking of the road.
inline V3 headTravel(float pitch,float roll) {
    constexpr float reach=.210f,limit=.010f;
    V2 shift{-.23f*roll,.48f*pitch};
    shift*=limit/std::sqrt(limit*limit+simd_length_squared(shift));
    float drop=std::sqrt(reach*reach-simd_length_squared(shift))-reach;
    return {shift.x,drop,shift.y};
}
// Anticipate turn-in from the rack, then follow chassis rotation. A spin
// must not turn the driver through the seat. The pivot stays inside the
// harness envelope used by the shared first-person eye and mirror tests.
inline M4 headPose(float rack,float yawRate,float pitch,float roll,float speed) {
    auto limit=[](float angle,float peak) {
        return angle*peak/std::sqrt(peak*peak+angle*angle);
    };
    float running=saturate(std::abs(speed)*.16f);
    float yaw=limit(-.20f*yawRate-.49f*rack*running,.44f);
    float tilt=limit(-.68f*roll,.091f);
    float nod=limit(-.55f*pitch,.064f);
    return translation(helmet+headTravel(pitch,roll))*rotation(yaw,V3{0,1,0})*
           rotation(tilt,V3{0,0,1})*rotation(nod,V3{1,0,0})*translation(-helmet);
}
constexpr float upperLength=.298f, foreLength=.274f;
inline V3 column() {return unit(V3{0,.25f,1});}
inline V3 shoulder(float side) {return {wheel.x+side*.166f,.824f,.352f};}
inline V3 cuff(float side) {return {side*.022f,-.031f,.072f};}
inline V3 knuckles(float side) {return {side*.027f,0,.025f};}
inline V3 thumbBase(float side) {return {-side*.009f,.004f,.049f};}
inline float rimRadius(float sine) {
    return .172f-.031f*square(saturate((-sine-.73f)/.27f));
}
struct RimSection {
    float center,radial,axial;
};
inline RimSection rimSection(float sine) {
    auto bell=[](float x){return std::exp(-x*x);};
    float r=.0201f+.0051f*bell((sine-.037f)*3.91f)+.0081f*bell((sine-.313f)*10);
    return {rimRadius(sine)+.0205f-r,r,.0208f+.0019f*bell(sine*3.2f)};
}
struct Arm {
    M4 hand, upper, fore, digits, thumb;
    V3 wrist, elbow;
    float release;
};
inline Arm solve(float angle,float side) {
    float a=std::abs(angle),direction=std::copysign(1.f,angle);
    constexpr float stroke=1.73f;
    float reset=0,release=0,second=0;
    bool leading=side*direction>0;
    // In hairpins one glove briefly lifts, then regrips on a different
    // portion of the rim. Never force both wrists through a full revolution.
    for(int i=0;i<2;++i) {
        float start=.94f+stroke*i+(leading?0.f:.68f);
        float t=saturate((a-start)/.67f);
        float ease=t*t*(3.f-2.f*t);
        reset+=stroke*ease;
        if(i==1) second=ease;
        release+=4*ease*(1-ease);
    }
    float gripped=angle-direction*reset;
    V3 x{1,0,0},z=column(),y=simd_cross(z,x);
    auto rotate=rotation(gripped,z);
    V3 radial=xyz(rotate*vec4(x*side,0));
    float sector=gripped-angle,level=std::sin(sector)*side;
    float radius=rimRadius(level)-.003f+.003f*square(level);
    // Withdraw towards the driver before slipping the hand around the
    // rim. Roll the wrist so the thumb unhooks during the transfer.
    V3 origin=wheel+radial*(radius+.019f*release)+z*(.036f*release);
    M4 hand=simd_matrix(vec4(radial*side,0),rotate*vec4(y,0),vec4(z,0),vec4(origin,1));
    if(level<-.73f) {
        // Align the knuckle row with the tangent of the flat-bottomed
        // section. Its radius derivative is nonzero at the handover.
        float slope=.062f/.27f*saturate((-level-.73f)/.27f)*side*std::cos(sector);
        hand=hand*rotation(-std::atan2(slope,radius)*(1-release),V3{0,0,1});
    }
    M4 digits=hand,thumb=hand;
    if(release>0 || level!=0.f) {
        V3 hinge{0,1,0};
        hand=hand*rotation(side*.16f*release,hinge);
        // Loosen before the hand lifts and close last on the return.
        float open=side*release*(2.f-release);
        V3 row=knuckles(side),base=thumbBase(side);
        digits=hand*translation(row)*rotation(-.84f*open,hinge)*translation(-row);
        float reach=0,roll=0;
        float pinch=std::max(0.f,-.43f*level)+std::max(0.f,.14f*(level-.37f));
        if(leading) {
            // Reach along the lower rail, then lift the thumb over the far
            // spoke and rotary selector during the second transfer.
            float bottom=reset/stroke-2*second;
            reach=.28f*bottom+.32f*second;
            roll=-side*(.32f*bottom+.16f*second);
            pinch=.32f*bottom;
        }
        float flex=.34f*open-side*pinch*square(1-release);
        thumb=hand*translation(base)*rotation(reach,x)*rotation(flex,hinge)
             *rotation(roll,V3{0,0,1})*translation(-base);
    }
    V3 wrist=xyz(hand*vec4(cuff(side),1)),root=shoulder(side);
    V3 axis=unit(wrist-root);
    float d=simd_distance(wrist,root);
    float along=(square(upperLength)-square(foreLength)+d*d)/(2*d);
    float bend=std::sqrt(std::max(0.f,square(upperLength)-square(along)));
    V3 pole{.262f*side,-1,.08f};
    V3 down=unit(pole-axis*simd_dot(axis,pole));
    V3 elbow=root+along*axis+down*bend;
    V3 transverse=unit(simd_cross(axis,down));
    auto segment=[&](V3 p,V3 q,float size){
        V3 alongArm=(q-p)/size;
        V3 outside=unit(simd_cross(alongArm,transverse));
        return simd_matrix(vec4(transverse,0),vec4(outside,0),vec4(alongArm,0),vec4(p,1));
    };
    return {hand,segment(root,elbow,upperLength),segment(elbow,wrist,foreLength),digits,thumb,wrist,elbow,release};
}
}
