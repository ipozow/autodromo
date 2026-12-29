#pragma once
#include "Hud.hpp"
#include <cstdio>
#include <stdexcept>

namespace autodromo::hud {
// The baked atlas covers Latin-1. Consume a full UTF-8 character also
// for controller names and external labels outside this range.
inline unsigned next(std::string_view& s) {
    if(s.empty()) return '?';
    auto pop=[&] {auto b=static_cast<unsigned char>(s.front()); s.remove_prefix(1); return b;};
    unsigned v=pop();
    if(v<128) return v>=32 && v<127?v:' ';
    if(v<194 || v>244) return '?';
    unsigned count=v<224?1:v<240?2:3;
    v&=63u>>count;
    for(unsigned i=0;i<count;++i) {
        if(s.empty() || (static_cast<unsigned char>(s.front())&192)!=128) return '?';
        v=(v<<6)|(pop()&63);
    }
    if(count==1 && v>=160 && v<256) return v;
    if((v>=0x2010 && v<=0x2015) || v==0x2212) return '-';
    if(v==0x2018 || v==0x2019) return 39;
    if(v==0x201c || v==0x201d) return '"';
    return '?';
}
constexpr V4 ice{.965f,.978f,.993f,1}, muted{.72f,.79f,.82f,1};
constexpr V4 orange{1.f,.356f,.119f,1}, aqua{.29f,.925f,.823f,1}, black{.025f,.046f,.065f,.78f};
struct Painter {
    std::span<OverlayVertex> buffer;
    const Atlas& atlas;
    float scale;
    unsigned count{};
    void tri(V2 a,V2 b,V2 c,V4 color,V2 ua=V2{-1,-1},V2 ub=V2{-1,-1},V2 uc=V2{-1,-1}) {
        if(count+3>buffer.size()) throw std::runtime_error("Se excedió la capacidad de la interfaz");
        buffer[count++]={a*scale,ua,color};
        buffer[count++]={b*scale,ub,color};
        buffer[count++]={c*scale,uc,color};
    }
    void quad(V2 a,V2 b,V2 c,V2 d,V4 color) {
        tri(a,b,c,color);tri(a,c,d,color);
    }
    void rect(float x,float y,float w,float h,V4 color) {
        quad(V2{x,y},V2{x+w,y},V2{x+w,y+h},V2{x,y+h},color);
    }
    void gradient(float x,float y,float w,float h,V4 from,V4 to,bool vertical=false) {
        unsigned start=count;
        rect(x,y,w,h,from);
        buffer[start+2].color=buffer[start+4].color=to;
        buffer[start+(vertical?5:1)].color=to;
    }
    void rear(float x,float y,float w,float h,float opacity) {
        V2 a{x,y},b{x+w,y},c{x+w,y+h},d{x,y+h};
        // uv.x >= 0 is the glyph atlas, -1 is solid, [-4,-3] the mirror.
        V4 tint{1,1,1,opacity};
        tri(a,b,c,tint,{-3,0},{-4,0},{-4,1});
        tri(a,c,d,tint,{-3,0},{-4,1},{-3,1});
    }
    void replay(float x,float y,float w,float h,float opacity) {
        V2 a{x,y},b{x+w,y},c{x+w,y+h},d{x,y+h};
        V4 tint{1,1,1,opacity};
        tri(a,b,c,tint,{-6,0},{-5,0},{-5,1});
        tri(a,c,d,tint,{-6,0},{-5,1},{-6,1});
    }
    void line(V2 a,V2 b,float width,V4 color) {
        if(simd_distance_squared(a,b)<.000001f) return;
        // Add half an output pixel to each side, regardless of render scale.
        float halfWidth=.5f*width*scale,edge=halfWidth+.5f;
        V2 d=rightOf(simd_normalize(b-a))*(edge/scale);
        V2 lo{float(OverlayStroke)-halfWidth,-edge},hi{float(OverlayStroke)-halfWidth,edge};
        tri(a-d,a+d,b+d,color,lo,hi,hi);
        tri(a-d,b+d,b-d,color,lo,hi,lo);
    }
    void circle(V2 c,float rad,V4 color) {
        float edge=1.f+std::min(1.f,.56f/(rad*scale));
        V2 a{-edge,-edge},b{edge,-edge},d{edge,edge},e{-edge,edge};
        V2 o{float(OverlayDisc),0};
        tri(c+a*rad,c+b*rad,c+d*rad,color,a+o,b+o,d+o);
        tri(c+a*rad,c+d*rad,c+e*rad,color,a+o,d+o,e+o);
    }
    float measure(std::string_view s,float size,float spacing=.25f,int face=0) const {
        float width=0;
        while(!s.empty()) width+=atlas.fonts[face][next(s)].advance*size+spacing;
        return std::max(0.f,width-spacing);
    }
    void text(std::string_view s,float x,float baseline,float size,V4 color=ice,
              float spacing=.25f,float align=0,int face=0) {
        if(align>0) x-=align*measure(s,size,spacing,face);
        while(!s.empty()) {
            const auto& g=atlas.fonts[face][next(s)];
            V2 a=V2{x,baseline}+g.origin*size;
            V2 c=a+g.size*size, b{c.x,a.y},d{a.x,c.y};
            V2 ub{g.uv1.x,g.uv0.y},ud{g.uv0.x,g.uv1.y};
            tri(a,b,c,color,g.uv0,ub,g.uv1);
            tri(a,c,d,color,g.uv0,g.uv1,ud);
            x+=g.advance*size+spacing;
        }
    }
};
inline void emblem(Painter& ui,float x,float y,float size,V4 color) {
    for(int i=0;i<3;++i) {
        float a=x+i*size*.415f;
        ui.quad(V2{a,y+size},V2{a+.269f*size,y+size},V2{a+.71f*size,y},V2{a+.439f*size,y},color);
    }
}
constexpr V4 cyan{.31f,.893f,1.f,1}, gain{.34f,.976f,.626f,1}, loss{1.f,.477f,.286f,1};
constexpr V4 faint{.81f,.88f,.95f,.29f}, ink{.022f,.039f,.062f,.832f};
inline V4 difference(double delta) {return delta<-.0005?gain:delta>.0005?loss:ice;}
struct Display {
    char buf[32]{};
    const char* stamp(double seconds,bool clock=false) {
        auto ms=std::lround(seconds*1000.);
        if(clock || ms>=60000) std::snprintf(buf,sizeof buf,"%ld:%02ld.%03ld",ms/60000,ms/1000%60,ms%1000);
        else std::snprintf(buf,sizeof buf,"%ld.%03ld",ms/1000,ms%1000);
        return buf;
    }
    const char* change(double delta) {
        if(std::abs(delta)<.0005) delta=0;
        if(std::abs(delta)<60.) std::snprintf(buf,sizeof buf,"%+.3f",delta);
        else std::snprintf(buf,sizeof buf,"%+.1f",delta);
        return buf;
    }
};
}
