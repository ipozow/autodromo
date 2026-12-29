#pragma once
#include "world/Pit.hpp"
#include "sim/Vehicle.hpp"
#include "Frame.h"

namespace autodromo::pit {
static_assert(unsigned(count)<=PartCount && stride>count);
constexpr V3 X{1,0,0},Y{0,1,0},Z{0,0,1};
inline float ramp(float time,float start,float stop) {
    float t=saturate((time-start)/(stop-start));
    return t*t*(3-2*t);
}
inline M4 around(V3 pivot,float angle,V3 axis) {
    return translation(pivot)*rotation(angle,axis)*translation(-pivot);
}
inline V3 point(M4 transform,V3 p) {return xyz(transform*vec4(p,1));}
inline M4 link(V3 start,V3 finish) {
    return translation(start)*simd_matrix4x4(simd_quaternion(Y,unit(finish-start)));
}
struct Change {
    float t,total,lift;
    bool fresh;
    V3 rim,loose;
    float turn,otherTurn;
    Change(float elapsed,float duration)
        :t(elapsed),total(duration),lift(.157f*(ramp(t,.32f,1.35f)-ramp(t,total-2.05f,total-1.18f))),
         fresh(t>=5.85f) {
        float remove=ramp(t,3.02f,4.04f);
        float out=ramp(t,4.07f,5.49f);
        float in=1-ramp(t,6.03f,7.19f);
        float fit=1-ramp(t,7.25f,8.18f);
        auto center=V3{Vehicle::halfAxle,Vehicle::radius+lift,0};
        auto path=[&](float x,float d,float side) {
            return center+V3{.548f*x,-lift*ramp(x,.35f,1.f),side*.977f*d};
        };
        V3 worn=path(remove,out,1.f),incoming=path(fit,in,-1.f);
        // Change sets at a camera cut. The two wheel centres remain
        // stationary, only the old set now uses the detached wheel model.
        rim=fresh?incoming:worn;
        loose=fresh?worn:incoming;
        turn=(fresh?-in:out)*(.977f/Vehicle::radius);
        otherTurn=(fresh?out:-in)*(.977f/Vehicle::radius);
    }
    void rig(FrameData& f) const {
        f.service={t,total,lift,ramp(t,total-.82f,total-.12f)};
        // No motion-vector pass in the box. Reuse its matrix palette to
        // pose a complete crew without growing the per-car uniform buffer.
        auto& bones=f.shutterOpen;
        for(auto& b:bones) b=matrix_identity_float4x4;
        auto swing=[&](float a,float b,float c,float d){return ramp(t,a,b)-ramp(t,c,d);};
        float bolt=swing(.5f,1.61f,2.62f,2.965f)+swing(8.24f,8.55f,9.53f,10.24f);
        float handling=swing(2.64f,3.04f,5.18f,5.66f)+swing(5.87f,6.27f,8.06f,8.42f);
        float follow=handling*rim.z;
        float lean=swing(.13f,1.2f,total-1.87f,total-.55f);
        float recoil=bolt*std::sin(t*157.f);
        float bend=.075f+.257f*lean+.228f*handling*(1-ramp(rim.x,.894f,1.3f));
        bones[body]=translation(V3{-.053f*handling,-.016f*handling,.106f*follow})*
                    around(belt,.84f*follow,X)*around(belt,.52f*follow,Y)*
                    around(belt,bend+.015f*std::sin(3*t),Z);
        bones[head]=bones[body]*around(chin,.42f*follow,Y)*around(chin,.09f*lean+.04f*std::sin(5*t),Z);
        V3 tool{1.77f-.798f*bolt+.004f*recoil,.181f+.319f*bolt,-.42f*(1-bolt)};
        float spin=32.f*(std::clamp(t-1.6f,0.f,1.f)-std::clamp(t-8.54f,0.f,1.f));
        bones[wrench]=translation(tool)*rotation((1-bolt)*.65f,Y);
        bones[socket]=bones[wrench]*rotation(spin,X);
        bones[spare]=translation(loose)*rotation(otherTurn,X);
        bones[jack]=translation(Y*lift);
        bones[signal]=around(V3{-1.93f,2.62f,-2.8f},-1.49f*f.service.w,Z);
        for(unsigned i=0;i<2;++i) {
            float side=i?1.f:-1.f;
            V3 base=point(bones[body],shoulder(side));
            V3 grip=rim+V3{.19f,.048f,side*.283f};
            V3 ready{1.615f,.59f,.217f*side};
            float useTool=swing(.12f,.53f,2.73f,3.04f)+swing(8.09f,8.27f,10.12f,10.66f);
            V3 aim=ready+(point(bones[wrench],V3{.244f,.03f*side,.054f*side})-ready)*useTool;
            aim+=(grip-aim)*handling;
            float distance=std::clamp(simd_distance(aim,base),.135f,upperLength+foreLength-.001f);
            V3 axis=unit(aim-base,-X);
            V3 pole=unit(V3{.35f,-.89f,.51f*side});
            V3 bendAxis=unit(pole-axis*simd_dot(axis,pole),side*Z);
            float projection=(square(upperLength)-square(foreLength)+square(distance))/(2*distance);
            V3 elbow=base+axis*projection+bendAxis*std::sqrt(std::max(0.f,square(upperLength)-square(projection)));
            V3 wrist=base+axis*distance;
            bones[armLeft+i]=link(base,elbow);
            bones[sleeveLeft+i]=link(elbow,wrist);
            bones[gloveLeft+i]=translation(wrist)*rotation(side*handling*.55f,Y);
        }
    }
    void wheels(FrameData& f) const {
        for(int i=0;i<4;++i) {
            float sign=i%2?1.f:-1.f;
            float end=i<2?1.f:-1.f;
            auto offset=Vehicle::wheelOffset(i);
            V3 c{offset.x,Vehicle::radius+lift,-offset.y};
            V3 d{sign*rim.x,rim.y,-offset.y+end*rim.z};
            f.model[FrontLeft+i]=translation(d)*rotation(end*turn,X)*translation(-c)*f.model[FrontLeft+i];
        }
    }
    void camera(FrameData& f,float aspect) const {
        V3 eye,aim;
        float field;
        if(t<2.85f) {
            eye={-3.7f+.28f*t,1.9f-.083f*t,-7.34f};
            aim={0,.77f,-.1f};
            field=34;
        } else if(t<5.85f) {
            eye={-2.59f-.145f*(t-2.85f),.65f+.084f*(t-2.85f),-3.69f};
            aim={-1.23f,.605f,-1.27f+rim.z*.64f};
            field=38;
        } else if(t<8.23f) {
            eye={.35f-.265f*(t-5.85f),4.94f,-1.53f};
            aim={0,.18f,.05f};
            field=62;
        } else if(t<10.27f) {
            eye={2.95f,.845f,-3.71f-.18f*(t-8.23f)};
            aim={1.32f,.644f,-1.38f};
            field=35;
        } else {
            float exit=ramp(t,10.27f,total);
            eye={1.9f-exit,.95f+.32f*exit,-7.94f+.54f*exit};
            aim={0,.72f,-.15f};
            field=34;
        }
        float slope=std::tan(.5f*degrees(field))*std::max(1.f,1.64f/aspect);
        f.vp=reversePerspective(2*std::atan(slope),aspect,.065f,65.f)*lookAt(eye,aim);
        f.eyeTime=vec4(eye,t);
    }
};
}
