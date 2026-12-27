#pragma once
#include "Ink.hpp"
#include "Edit.hpp"

namespace spot {
inline void wordmark(Art& g,double cx,double baseline,double width,double k=1.) {
    double x=cx-width*.5, rise=width*.103;
    g.mark(x,baseline-rise,rise,k);
    g.type("AUTÓDROMO",heavy,x+width*.143,baseline,rise*1.38,white,0,-.024*rise,0,width*.857);
}
inline void hookTitle(Art& g,bool wide,int i) {
    double cx=wide?446:540,y=wide?599:390;
    double a=ease((wheel-i)/8.f),slip=1-ease(i/15.f);
    g.save();
    g.alpha(a);
    if(wide) g.shade(0,0,1030,80,ink.alpha(.92),ink.alpha(0));
    else g.shade(0,140,0,676,ink.alpha(.90),ink.alpha(0));
    if(wide) {
        g.offset(365,547);
        CGContextScaleCTM(g.ctx,.79,.79);
        g.offset(-cx,-y+58);
    }
    g.offset(-52*(1-a),0);
    wordmark(g,cx,y-271,340);
    // A second, converging silhouette echoes the paired cars on the track.
    char time[24];
    std::snprintf(time,sizeof time,"%.3f",exitGapMs/1000.);
    if(slip>0)
        g.type(time,numeric,cx-54+slip*18,y,306,aqua.alpha(.39*slip),.5,-6,.19,625);
    g.type(time,numeric,cx-54,y,306,white,.5,-6,.19,625);
    g.type("s",heavy,cx+299,y,185,aqua,.5,0,0,100);
    g.type("LOST IN ONE CORNER",bold,cx,y+82,45,white,.5,4.2);
    g.bar(cx-65-50*slip,y+124,130,7,3,flame);
    g.restore();
}
inline void trackDrawing(Art& g,const Track& track,double cx,double cy,double extent,float u) {
    auto map=track.mapSize();
    float units=extent/std::max(map.x,map.y);
    auto point=[&](float k) {return (track.at(track.length()*k).point-track.mapCenter())*units;};
    g.save();
    g.offset(cx,cy);
    CGContextSetLineCap(g.ctx,kCGLineCapRound);
    auto stroke=[&](float finish,Color c,double width) {
        CGContextSetRGBStrokeColor(g.ctx,c.r,c.g,c.b,c.a);
        CGContextSetLineWidth(g.ctx,width);
        CGContextBeginPath(g.ctx);
        auto p=point(0.f);
        CGContextMoveToPoint(g.ctx,p.x,p.y);
        for(int j=1;j<=320;++j) {
            p=point(j*finish/320.f);
            CGContextAddLineToPoint(g.ctx,p.x,p.y);
        }
        CGContextStrokePath(g.ctx);
    };
    stroke(1,white.alpha(.39),4);
    stroke(u,white,5);
    auto dot=point(u);
    g.circle(dot.x,dot.y,13,flame.alpha(.31));g.circle(dot.x,dot.y,7.5,flame);
    g.restore();
}
inline void circuit(Art& g,bool wide,int i,const Track& track) {
    double entrance=ease((i-grid+1)/8.f),exit=ease((mountain-i)/7.f);
    double left=wide?119:83,base=wide?257:298;
    g.save();
    g.alpha(entrance*exit);
    if(wide) g.shade(0,12,1020,498,ink.alpha(.93),ink.alpha(0));
    else g.shade(0,60,0,516,ink.alpha(.91),ink.alpha(0));
    g.offset(-74*(1-entrance)-39*(1-exit),0);
    g.type("BATHURST    /    AUSTRALIA",bold,left+7,base-118,wide?33:35,ice,0,3.4);
    g.type("MOUNT PANORAMA",title,left,base,wide?122:126,white,0,-1,0,wide?802:747);
    g.bar(left,base+35,112,8,4,flame);
    trackDrawing(g,track,wide?1060:936,base-86,wide?163:149,ease((i-grid)/34.f));
    g.restore();
}
inline void lapTitle(Art& g,bool wide,int i) {
    double t=ease((i-pass+1)/8.f),out=ease((cockpit-i)/9.f),x=wide?115:83,y=wide?230:315;
    g.save();
    g.alpha(t*out);
    g.shade(0,0,0,wide?461:580,ink.alpha(.96),ink.alpha(0));
    g.offset(-78*(1-t),-25*(1-out));
    g.bar(x+8,y-144,69,9,4,aqua);
    g.type("LAP 02    /    TIME TRIAL",bold,x+106,y-126,35,aqua,0,3.);
    g.type("RACE YOUR BEST LAP",title,x,y,wide?123:118,white,0,-1,0,875);
    g.restore();
}
inline void comparison(Art& g,bool wide,int i,const Take& s) {
    const auto& clip=s.frame.clip;
    const auto& trace=clip.trace.value();
    double intro=ease((i-sync+1)/10.f);
    g.save();
    g.alpha(intro);
    double left=wide?109:74,top=wide?139:169;
    g.shade(0,0,0,wide?328:428,ink.alpha(.92),ink.alpha(0));
    g.save();
    g.offset(-43*(1-intro),0);
    g.type("T14",heavy,left,top,wide?82:93,flame);
    g.rect(left+209,top-65,3,68,white.alpha(.47));
    g.type("THE DIPPER",heavy,left+239,top,wide?82:90,white,0,-2.2);
    g.type("BOTH LAPS SYNCED AT ENTRY",bold,left,top+60,wide?32:36,ice,0,2.6);
    g.restore();
    // The two recordings use distance along the road, independent of the
    // current frame. Elapsed time is reset on crossing the same entry line.
    double lo=wide?280:182,hi=g.w-lo;
    double floor=g.h-(wide?196:242),dy=wide?74:99;
    float p=saturate((s.frame.trial.distance-trace.start)/trace.length);
    auto project=[&](double k){return std::lerp(lo,hi,k);};
    auto v=[&](double gap){return floor-dy*gap/.15;};
    g.shade(0,floor-dy-122,0,floor+47,ink.alpha(0),ink.alpha(.95));
    g.line(lo,floor,hi,floor,3,aqua.alpha(.84));
    for(unsigned j=1;j<TurnTrace::count;++j) {
        double a=double(j-1)/(TurnTrace::count-1),b=double(j)/(TurnTrace::count-1);
        double am=v(trace.gap[j-1]),bm=v(trace.gap[j]);
        auto x=project(a),y=project(b);
        g.line(x,am,y,bm,4,white.alpha(.29));
        if(p>a) {
            double t=std::min(1.,(p-a)/(b-a));
            g.line(x,am,std::lerp(x,y,t),std::lerp(am,bm,t),6,flame);
        }
    }
    double apexAt=(trace.apex-trace.start)/trace.length;
    constexpr std::array legend{"ENTRY","APEX","EXIT"};
    std::array<double,3> pos={0,apexAt,1},gaps={0,trace.apexGap,clip.turnTime-clip.comparison};
    for(int k=0;k<3;++k) {
        double x=project(pos[k]),gap=gaps[k],y=v(gap);
        bool reached=clip.position>=clip.leadIn && p>=pos[k]-1.e-5;
        if(k>0) g.line(x,y,x,floor+1,2,white.alpha(.35));
        g.circle(x,y,8,reached?flame:ice.alpha(.72));
        double anchor=wide?x:std::array<double,3>{lo,g.w*.5,hi}[k];
        g.type(legend[k],bold,anchor,floor+(wide?48:58),wide?30:33,reached?white:ice.alpha(.71),.5,3);
        if(reached) {
            char value[32]; std::snprintf(value,sizeof value,k==0?"%.3fs":"%+.3fs",gap);
            g.type(value,heavy,anchor,floor+(wide?117:134),wide?68:64,k==0?aqua:(k==2?flame:white),.5,-1.5);
        } else {
            g.bar(anchor-34,floor+93,68,5,2,white.alpha(.39));
        }
    }
    if(clip.position>=clip.leadIn) {
        auto x=project(p),y=v(clip.delta);
        g.circle(x,y,19,flame.alpha(.29));g.circle(x,y,10,flame);g.circle(x,y,5,white);
    }
    g.restore();
}
inline void lockup(Art& g,bool wide,int i) {
    double u=ease((i-logo+1)/10.f);
    g.save();
    g.alpha(u);
    g.shade(0,wide?133:184,0,wide?514:675,ink.alpha(.944),ink.alpha(0));
    g.shade(0,g.h-(wide?214:260),0,g.h-22,ink.alpha(0),ink.alpha(.9));
    double x=g.w/2,base=wide?200:267;
    g.offset(-57*(1-u),0);
    wordmark(g,x,base,wide?1070:930,u);
    g.type("NATIVE ON APPLE SILICON",bold,x,base+76,wide?43:45,white,.5,4.8);
    g.type("METAL 4     /     240 Hz PHYSICS",book,x,base+135,wide?35:36,aqua,.5,2.4);
    double h=g.h;
    if(wide) {
        g.type("Track adapted from © State of NSW (Spatial Services), CC BY 4.0    •    Contains modified Copernicus Sentinel data 2025.",
               book,x,h-48,24,ice,.5,.3);
    } else {
        g.type("Track adapted from © State of NSW (Spatial Services), CC BY 4.0",book,x,h-96,26,ice,.5);
        g.type("Contains modified Copernicus Sentinel data 2025.",book,x,h-61,26,ice,.5);
    }
    g.restore();
}
inline void lettering(void* data,unsigned width,unsigned height,bool wide,int n,const Take& s,const Track& track) {
    Art g(data,width,height,wide);
    if(n<wheel) hookTitle(g,wide,n);
    if(n>=grid && n<mountain) circuit(g,wide,n,track);
    if(n>=pass && n<cockpit) lapTitle(g,wide,n);
    if(n>=sync && n<sprint) comparison(g,wide,n,s);
    if(n>=logo) lockup(g,wide,n);
}
} // namespace spot
