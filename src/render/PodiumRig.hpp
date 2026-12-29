#pragma once
#include "View.hpp"
#include "world/Podium.hpp"

namespace autodromo::podium {
inline constexpr V3 ex{1,0,0},ey{0,1,0},ez{0,0,1};
inline float glide(float a,float b,float t) {
    float x=saturate((t-a)/(b-a));
    return x*x*(3-2*x);
}
inline M4 around(V3 at,V3 axis,float angle) {
    return translation(at)*rotation(angle,axis)*translation(-at);
}
inline V3 apply(M4 transform,V3 p) {return xyz(transform*vec4(p,1));}
inline M4 link(V3 a,V3 b) {
    V3 y=unit(b-a),x=unit(simd_cross(y,ez),ex),z=simd_cross(x,y);
    return simd_matrix(vec4(x,0),vec4(y,0),vec4(z,0),vec4(a,1));
}
// All joints reach the same handles independently. The trophy is the
// constraint, so the hands do not slide when the winner lifts it.
inline void salute(Float4x4 (&pose)[PodiumJoints],int place,float t) {
    float seed=place*2.71f;
    float breath=std::sin(t*3.f+seed);
    float move=glide(2.4f,3.78f,t),down=glide(6.83f,8.71f,t);
    float lift=place==0?move-.92f*down:
        -.025f+.056f*std::sin(t*1.9f+seed)+.98f*(glide(4.61f+.26f*place,5.71f+.32f*place,t)-glide(7.f+.31f*place,8.32f+.19f*place,t));
    float tilt=place==0?0:place==1?.195f:-.195f;
    float lean=.057f-.133f*lift+.009f*breath;
    auto& foot=pose[Boots];
    auto& body=pose[Jacket];
    auto& cup=pose[Cup];
    foot=translation(home(place))*rotation(tilt,ey);
    body=foot*around(V3{0,1,0},ex,lean)*around(V3{0,1,0},ey,.094f*std::sin(.87f*t+seed))*
          around(V3{0,1,0},ez,.038f*breath);
    float turn=.22f*std::sin(t*1.73f+seed)+tilt*glide(1,3.5f,t);
    pose[Lid]=body*around(V3{0,1.5f,0},ey,turn)*around(V3{0,1.5f,0},ex,.113f-.23f*lift+.059f*std::sin(t*4.1f+seed));
    float height=1.273f+.718f*lift+.016f*breath;
    float reach=.304f-.107f*lift+.111f*std::sin(pi*lift);
    cup=body*translation(V3{0,height,reach})*rotation(.046f*std::sin(3.2f*t+seed),ez)*
        rotation(-.046f+.057f*std::sin(1.33f*t),ex);
    for(int arm=0;arm<2;++arm) {
        float side=arm?1.f:-1.f;
        V3 start=apply(body,shoulder(side));
        auto hand=cup*translation(ex*(side*grip));
        V3 wrist=xyz(hand.columns[3]);
        V3 ray=unit(wrist-start);
        V3 pole=xyz(body*vec4(V3{side*.65f,-.93f,-.51f},0));
        V3 bend=unit(pole-ray*simd_dot(ray,pole),ex);
        float d=simd_distance(wrist,start);
        float a=(square(upper)+d*d-square(lower))/(2*d);
        V3 elbow=start+a*ray+std::sqrt(std::max(0.f,square(upper)-a*a))*bend;
        pose[LeftBicep+arm]=link(start,elbow);
        pose[LeftSleeve+arm]=link(elbow,wrist);
        pose[LeftFist+arm]=hand;
    }
}
inline V3 pigment(unsigned rgb) {
    V3 c=V3{float(rgb>>16),float((rgb>>8)&255),float(rgb&255)}/255.f;
    return c*(c*(c*.305306f+.682171f)+.012523f);
}
inline PodiumData scene(const Request& req) {
    PodiumData p{};
    float t=req.ceremony;
    for(unsigned i=0;i<3;++i) {
        salute(p.joint[i],i,t);
        unsigned id=req.race.order[i];
        auto paint=req.session.paint;
        unsigned color=id?entrants.at(id).paint:paint.color?paints.at(paint.color).rgb:0xf55712;
        unsigned number=id?entrants.at(id).number:paint.number;
        p.colour[i]=vec4(pigment(color),float(number));
        p.badge[i]=float(id?(id-1)%3+1:req.session.sponsor);
    }
    p.badge.w=float(req.selected);
    float aspect=float(req.width)/req.height;
    float fov;
    V3 eye,aim;
    if(t<2.46f) {
        float a=t/2.46f;
        eye={-.99f+.67f*a,1.925f+.32f*a,2.16f+.42f*a};
        aim={0,2.04f+.182f*a,.155f};
        fov=27.f+.65f*a;
    } else if(t<5.63f) {
        float a=(t-2.46f)/3.17f;
        eye={1.52f-1.17f*a,1.433f-.36f*a,3.65f+.93f*a};
        aim={0,2.033f+.19f*glide(2.5f,3.95f,t),.108f};
        fov=28.75f+.73f*a;
    } else {
        float a=glide(5.55f,11.f,t);
        eye={-1.65f+2.01f*a,1.25f+.52f*a,5.82f-.25f*a};
        aim={0,1.145f-.13f*a,0};
        fov=40.8f-.67f*a;
    }
    float wide=std::min(1.f,aspect/(t<5.63f?1.12f:1.41f));
    auto lens=reversePerspective(2*std::atan(std::tan(.5f*degrees(fov))/wide),aspect,.042f,48.f);
    p.vp=lens*lookAt(eye,aim);
    p.eyeTime=vec4(eye,t);
    p.focus=vec4(aim,simd_distance(aim,eye));
    V3 key=unit(V3{-.537f,.899f,.862f});
    V3 at{0,1.43f,0};
    p.lightVP=ortho(3.05f,3.05f,.1f,13.1f)*lookAt(at+key*6.2f,at);
    return p;
}
}
