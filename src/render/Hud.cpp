#include "Hud.hpp"
#include "ClockDisplay.hpp"
#include "CornerPlan.hpp"
#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <cstdio>
#include <stdexcept>

namespace autodromo {
namespace {
class Canvas {
public:
    Mask mask;
    CGContextRef cg;
    Canvas(int w,int h) : mask{w,h,std::vector<unsigned char>(w*h)} {
        auto space=CGColorSpaceCreateDeviceGray();
        cg=CGBitmapContextCreate(mask.pixels.data(),w,h,8,w,space,kCGImageAlphaNone);
        CGColorSpaceRelease(space);
        if (!cg) throw std::runtime_error("No se pudo crear el atlas tipográfico");
        CGContextSetGrayFillColor(cg,1,1);
        CGContextSetShouldAntialias(cg,true);
        CGContextSetShouldSmoothFonts(cg,false);
        CGContextSetTextMatrix(cg,CGAffineTransformIdentity);
    }
    ~Canvas() { CGContextRelease(cg); }
    Canvas(const Canvas&)=delete;
    Canvas& operator=(const Canvas&)=delete;
};

unsigned next(std::string_view& s) {
    unsigned v=static_cast<unsigned char>(s.front()); s.remove_prefix(1);
    if(v==0xC2 && !s.empty()) { v=static_cast<unsigned char>(s.front()); s.remove_prefix(1); }
    else if(v==0xC3 && !s.empty()) {
        v=static_cast<unsigned char>(s.front())+64; s.remove_prefix(1);
    }
    return v;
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
    void text(std::string_view s,float x,float baseline,float size,V4 color=ice,
              float spacing=.25f,float align=0,int face=0) {
        if(align>0) {
            auto p=s;
            float width=0;
            while(!p.empty()) width+=atlas.fonts[face][next(p)].advance*size+spacing;
            x-=align*(width-spacing);
        }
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
void emblem(Painter& ui,float x,float y,float size,V4 color) {
    for(int i=0;i<3;++i) {
        float a=x+i*size*.415f;
        ui.quad(V2{a,y+size},V2{a+.269f*size,y+size},V2{a+.71f*size,y},V2{a+.439f*size,y},color);
    }
}
constexpr V4 cyan{.31f,.893f,1.f,1}, gain{.34f,.976f,.626f,1}, loss{1.f,.477f,.286f,1};
constexpr V4 faint{.81f,.88f,.95f,.29f}, ink{.022f,.039f,.062f,.832f};
V4 difference(double delta) {return delta<-.0005?gain:delta>.0005?loss:ice;}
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
const char* nameOf(GhostMode mode) {
    if(mode==GhostMode::hidden) return "OCULTO";
    return mode==GhostMode::best?"MEJOR PERSONAL":"VUELTA ANTERIOR";
}
void map(Painter& ui,const Track& track,const Request& request,float h) {
    const auto& car=request.pose;
    auto& trial=request.trial;
    float zoom=std::min(128.f/track.mapSize().x,161.f/track.mapSize().y);
    float side=track.mountain()?-1.f:1.f;
    auto point=[&](V2 p){return V2{100.f,h-118.f}+(p-track.mapCenter())*(side*zoom);};
    constexpr int n=238;
    V2 path[n+1];
    auto stations=track.stations();
    for(int i=0;i<=n;++i) path[i]=point(stations[(i*stations.size()/n)%stations.size()].point);
    auto splits=track.sectors();
    for(int pass=0;pass<2;++pass) {
        for(int i=1;i<=n;++i) {
            auto a=path[i-1],b=path[i];
            V2 tail=simd_normalize(b-a)*.62f;
            auto tint=ice;
            if(trial.phase==TrialPhase::timed) {
                float s=(i-.5f)*track.length()/n;
                if(s<trial.distance) tint=aqua;
                if(s>splits[trial.sector]) tint=V4{.78f,.85f,.91f,1};
            }
            ui.line(a-tail,b+tail,pass?2.57f:5.71f,pass?tint:V4{.012f,.033f,.051f,.63f});
        }
    }
    for(float s:splits) {
        auto st=track.at(s);
        auto p=point(st.point),dx=rightOf(st.forward)*4.8f;
        ui.line(p-dx,p+dx,3.7f,black);
        ui.line(p-dx,p+dx,1.9f,s<track.length()?ice:orange);
    }
    if(trial.hasGhost) {
        auto p=point(trial.ghost.position);
        ui.circle(p,7.25f,black);
        ui.circle(p,5.89f,cyan);
        ui.circle(p,2.5f,ink);
    }
    V2 c=point(car.position);
    V2 f=direction(car.heading)*side,r=rightOf(f);
    ui.tri(c+f*11,c-f*8+r*8.5f,c-f*8-r*8.5f,ink);
    ui.tri(c+f*8.6f,c-f*5.9f+r*6.1f,c-f*5.9f-r*6.1f,orange);
}
void timings(Painter& ui,const Track& track,const Request& req,float w,float h) {
    auto& t=req.trial;
    if(t.phase==TrialPhase::practice) return;
    constexpr float x=27.f,y=84.f,side=256.f;
    Display d;
    char temp[96];
    bool live=t.phase==TrialPhase::timed;
    bool aborted=t.phase==TrialPhase::invalid;
    bool recording=t.mode!=GhostMode::hidden && !t.reference;
    float height=live?166.f:(t.best>0?92.f:66.f)+(recording?21:0);
    ui.rect(x,y,side,height,ink);
    ui.rect(x,y,2.6f,height,aborted?loss:aqua);
    ui.text("CONTRARRELOJ",x+14,y+20,10.9f,aqua,1.17f);
    if(!live) {
        ui.text(aborted?"ANULADA":"SALIDA",x+side-13,y+20,11,aborted?loss:muted,.7f,1);
        if(t.toLine<1000) std::snprintf(temp,sizeof temp,"A %.0f m de la línea",t.toLine);
        else std::snprintf(temp,sizeof temp,"A %.2f km de la línea",t.toLine*.001f);
        ui.text(temp,x+14,y+49,19,ice,-.4f);
        if(t.best>0) {
            ui.text("MEJOR PERSONAL",x+14,y+76,10.4f,muted,.73f);
            ui.text(d.stamp(t.best,true),x+side-13,y+76,15,ice,0,1);
        }
        if(recording)
            ui.text("FANTASMA TRAS UNA VUELTA",x+14,y+height-13,10.35f,cyan,.71f);
        return;
    }
    std::snprintf(temp,sizeof temp,"VUELTA  %02u",t.lap);
    ui.text(temp,x+side-13,y+20,11,ice,.75f,1);
    ui.text(d.stamp(t.elapsed,true),x+13,y+56,t.elapsed>=600?26.f:30.8f,ice,-.65f,0,1);
    if(t.reference>0) {
        auto tint=difference(t.delta);
        ui.rect(x+161,y+30,side-172,31,V4{tint.x,tint.y,tint.z,.126f});
        ui.text(d.change(t.delta),x+side-18,y+52,17,tint,-.26f,1);
    } else {
        ui.circle({x+201,y+45},3.12f,orange);
        ui.text("REC",x+212,y+49,11,ice,.86f);
    }
    SectorClock splitsNow(t.sectorTimes),splitsThen(t.referenceTimes);
    for(unsigned i=0;i<3;++i) {
        auto value=splitsNow[i],reference=splitsThen[i];
        bool active=i==t.sector;
        float left=x+14+i*78.f;
        V4 tone=active?ice:muted;
        if(value>0) tone=reference>0?difference(shownGap(value,reference)):aqua;
        ui.rect(left,y+71,72.f,active?3.f:2.1f,value>0 || active?tone:faint);
        if(active) {
            auto splits=track.sectors();
            auto start=i?splits[i-1]:0.f;
            float progress=saturate((t.distance-start)/(splits[i]-start));
            ui.rect(left,y+71,72.f*progress,3.f,orange);
        }
        std::snprintf(temp,sizeof temp,"S%u",i+1);
        ui.text(temp,left,y+91,10,active?ice:muted,.25f);
        // Never put a lap from another run in an unfinished sector cell.
        double display=value;
        if(active && !value) display=splitsNow.running(i,t.elapsed);
        ui.text(active || value?d.stamp(std::max(0.,display)):"-",left+70,y+91,
                display>=600?10.1f:11.28f,active?ice:tone,-.24f,1);
    }
    ui.text("ANTERIOR",x+14,y+114,10.8f,muted,.64f);
    ui.text(t.last?d.stamp(t.last,true):"-",x+side-13,y+114,14.2f,ice,0,1);
    bool failed=t.storage==RecordStatus::failed;
    ui.text(failed?"RÉCORD SIN GUARDAR":t.storage==RecordStatus::saving?"GUARDANDO RÉCORD":"MEJOR PERSONAL",
            x+14,y+134,10.8f,failed?loss:muted,.64f);
    ui.text(t.best?d.stamp(t.best,true):"-",x+side-13,y+134,14.2f,t.best?aqua:muted,0,1);
    ui.rect(x+14,y+142,side-27,1,V4{1,1,1,.17f});
    ui.text(req.padHints?"Y   FANTASMA":"G   FANTASMA",x+14,y+158,9.6f,muted,.62f);
    ui.text(recording?"PRÓXIMA VUELTA":nameOf(t.mode),x+side-13,y+158,9.6f,t.mode==GhostMode::hidden?muted:cyan,.32f,1);
    if(t.corner && t.corner<=track.turns().size() && !req.details) {
        auto name=track.turns()[t.corner-1].name;
        float left=w-260;
        float top=req.performance?66:25;
        ui.rect(left,top,233,86,ink);
        ui.rect(left,top,2.6f,86,t.cornerAge<4.f?aqua:faint);
        std::snprintf(temp,sizeof temp,"C%02u",t.corner);
        ui.text(temp,left+13,top+19,12,muted,.4f);
        ui.text(name,w-40,top+19,14.5f,ice,.11f,1);
        if(t.reference) {
            const auto& reference=t.mode==GhostMode::best?t.bestCorners:t.lastCorners;
            double other=reference[t.corner-1];
            double gap=shownGap(t.cornerTime,other);
            auto size=[](double sec){return sec>=599.9995?11.2f:sec>=59.9995?12.6f:16.3f;};
            ui.text("TU CURVA",left+13,top+35,9.2f,muted,.51f);
            ui.text(t.mode==GhostMode::best?"RÉCORD":"ANTERIOR",left+117,top+35,9.2f,cyan,.49f,.5f);
            ui.text("DIF.",w-40,top+35,9.2f,muted,.51f,1);
            ui.text(d.stamp(t.cornerTime),left+13,top+54,size(t.cornerTime),ice,-.3f);
            ui.text(d.stamp(other),left+117,top+54,size(other),cyan,-.3f,.5f);
            ui.text(d.change(gap),w-40,top+54,std::abs(gap)>=10?14.2f:16.8f,difference(gap),-.23f,1);
        } else {
            std::snprintf(temp,sizeof temp,"%s%s",d.stamp(t.cornerTime),t.cornerTime<60.?" s":"");
            ui.text(temp,left+13,top+50,18.3f,ice,-.12f);
            ui.text("REGISTRO",w-40,top+50,10.8f,aqua,.14f,1);
        }
        ui.text(req.padHints?"ARRIBA   REPETIR":"E    REPETIR",left+13,top+73,10.3f,aqua,.53f);
        ui.text(req.padHints?"X   TIEMPOS":"F    TIEMPOS",w-40,top+73,10.3f,muted,.53f,1);
        if(showCorner(req)) {
            // The actual mirror sits below the right-hand timing card in the
            // cockpit. Reserve the space above the windscreen for the inset.
            if(req.camera==Camera::cabin) left=.5f*w-116.5f;
            float y0=req.camera==Camera::cabin?17.f:top+90.f;
            float age=float(t.cornerAge),duration=float(t.inset->duration);
            float a=saturate(std::min(age,duration-age)*8.5f);
            auto fade=[&](V4 c) {c.w*=a;return c;};
            ui.rect(left,y0,233,138,fade(ink));
            ui.tri({left+10,y0+6},{left+10,y0+14},{left+16,y0+10},fade(aqua));
            ui.text("REPETICIÓN",left+23,y0+14,10.1f,fade(ice),.81f);
            ui.text(req.padHints?"DER.   OCULTAR":"I    OCULTAR",left+222,y0+14,9.4f,fade(muted),.57f,1);
            ui.replay(left+2.5f,y0+20,228,114,a);
            ui.rect(left+2.5f,y0+134,228*saturate(age/duration),2.2f,fade(aqua));
        }
    }
    float rear=rearOverlay(req);
    if(rear>0) {
        float x0=w*.5f-161;
        ui.rect(x0-3,22,328,119,V4{.02f,.035f,.054f,.95f*rear});
        ui.rear(x0,25,322,92,rear);
        ui.rect(x0,117,322,1.65f,V4{cyan.x,cyan.y,cyan.z,rear});
        std::snprintf(temp,sizeof temp,"FANTASMA   /   %.0f m DETRÁS",t.distance-t.ghostDistance);
        ui.text(temp,x0+5,134,10.7f,V4{cyan.x,cyan.y,cyan.z,rear},.53f);
        ui.text(req.padHints?"LB   MIRAR ATRÁS":"V    MIRAR ATRÁS",x0+317,134,10.2f,V4{ice.x,ice.y,ice.z,rear},.34f,1);
    }
    auto notification=[&](const char* title,const char* body,V4 accent) {
        float cx=w*.5f;
        float top=rear>0?148.f:(req.camera==Camera::cabin && showCorner(req)?161.f:25.f);
        ui.quad({cx-149,top},{cx+151,top},{cx+142,top+58},{cx-159,top+58},ink);
        ui.text(title,cx,top+20,10.8f,accent,1.01f,.5f);
        ui.text(body,cx,top+46,20.f,ice,.15f,.5f);
        ui.rect(cx-75,top+56,150,2,accent);
    };
    if(t.wrongWay) notification("DIRECCIÓN","Sentido contrario",loss);
    else if(t.last && t.elapsed<4.9) {
        const char* best=failed?"RÉCORD SIN GUARDAR":t.storage==RecordStatus::saved?
            "RÉCORD PERSONAL GUARDADO":"MEJOR VUELTA PERSONAL";
        notification(t.improved?best:"VUELTA COMPLETADA",d.stamp(t.last,true),t.improved?(failed?loss:gain):aqua);
    }
    else if(t.sector && t.splitAge<4.25) {
        unsigned i=t.sector-1;
        char label[36];
        std::snprintf(label,sizeof label,"SECTOR  %u  /  3",t.sector);
        auto diff=shownGap(splitsNow[i],splitsThen[i]);
        auto text=Display{};
        std::snprintf(temp,sizeof temp,"%s    %s",d.stamp(splitsNow[i]),t.reference?text.change(diff):"");
        notification(label,temp,t.reference?difference(diff):aqua);
    }
    if(!req.showScale && t.hasGhost && t.ghostDistance+3<t.distance && !t.wrongWay && req.camera==Camera::cabin) {
        float gap=t.distance-t.ghostDistance;
        if(gap<200) {
            float cx=w*.5f;
            ui.rect(cx-100,h-60,200,30,ink);
            std::snprintf(temp,sizeof temp,req.padHints?"LB    FANTASMA  ·  %.0f m DETRÁS":"V    FANTASMA  ·  %.0f m DETRÁS",gap);
            ui.text(temp,cx,h-40,10.7f,cyan,.23f,.5f);
        }
    }
}
void splitSheet(Painter& ui,const Track& track,const Request& request,float w,float h) {
    float x=.5f*w-458,y=.5f*h-295;
    auto& t=request.trial;
    auto turns=track.turns();
    bool pb=t.mode==GhostMode::best;
    Display d;
    ui.rect(0,0,w,h,V4{.01f,.016f,.026f,.615f});
    ui.rect(x,y,916,590,V4{.021f,.036f,.052f,.956f});
    ui.rect(x,y,916,3.1f,aqua);
    emblem(ui,x+25,y+21,21,orange);
    ui.text(t.completed?"RESULTADO DE VUELTA":"TIEMPOS",x+74,y+43,22,ice,.93f);
    ui.text(track.name(),x+890,y+39,14,ice,.92f,1);
    ui.rect(x+25,y+59,866,1,faint);
    char line[64];
    std::snprintf(line,sizeof line,"VUELTA  %02u",t.lap);
    ui.text(t.phase==TrialPhase::timed?line:t.phase==TrialPhase::invalid?"VUELTA ANULADA":"ANTES DE LA LÍNEA",
            x+28,y+91,11.4f,aqua,.87f);
    ui.text(d.stamp(t.elapsed,true),x+25,y+134,35,ice,-.82f,0,1);
    if(t.reference && t.phase==TrialPhase::timed) {
        double gap=t.completed?shownGap(t.elapsed,t.reference):t.delta;
        ui.text(d.change(gap),x+287,y+129,18,difference(gap),0,1);
    }
    auto stat=[&](float yy,const char* label,double s,V4 color) {
        ui.text(label,x+28,yy,11.6f,muted,.54f);
        ui.text(s?d.stamp(s,true):"-",x+287,yy,16.5f,color,-.25f,1);
    };
    stat(y+169,"ANTERIOR",t.last,ice);
    stat(y+196,t.completed?"RÉCORD PREVIO":"MEJOR PERSONAL",t.best,aqua);
    ui.rect(x+27,y+215,261,1,faint);
    ui.text("SEC.",x+28,y+243,10.5f,muted,.6f);
    ui.text(t.completed?"TIEMPO":"ACTUAL",x+124,y+243,10.5f,muted,.6f,1);
    ui.text(pb?"RÉCORD":"ANTERIOR",x+209,y+243,10.5f,muted,.6f,1);
    ui.text("DIF. (s)",x+287,y+243,10.5f,muted,.6f,1);
    SectorClock splitsNow(t.sectorTimes),splitsThen(pb?t.bestTimes:t.lastTimes);
    for(unsigned i=0;i<3;++i) {
        auto baseline=y+274+29*i;
        bool running=t.phase==TrialPhase::timed && !t.completed && t.sector==i;
        auto value=running?splitsNow.running(i,t.elapsed):splitsNow[i];
        auto ref=splitsThen[i];
        auto gap=shownGap(value,ref);
        bool compare=!running && value>0 && ref>0;
        std::snprintf(line,sizeof line,"S%u",i+1);
        ui.text(line,x+28,baseline,13,running?cyan:ice);
        ui.text(value>0 || running?d.stamp(value,true):"-",x+124,baseline,13.7f,running?cyan:ice,-.26f,1);
        ui.text(ref?d.stamp(ref,true):"-",x+209,baseline,13.7f,ice,-.26f,1);
        ui.text(compare?d.change(gap):"-",x+287,baseline,13.7f,compare?difference(gap):muted,-.12f,1);
    }
    ui.rect(x+27,y+359,261,1,faint);
    ui.text(track.mountain()?"PERFIL DE ALTURA":"AVANCE DE VUELTA",x+28,y+389,10.8f,muted,.73f);
    auto points=track.stations();
    for(int i=0;i<=130;++i) {
        auto& st=points[std::size_t(i)*points.size()/131];
        auto hh=track.mountain()?st.height*.397f+3.f:5.f;
        auto tone=t.phase==TrialPhase::timed && st.distance<=t.distance?aqua:faint;
        ui.rect(x+28+i*1.98f,y+484-hh,1.995f,hh,tone);
    }
    if(t.phase==TrialPhase::timed) {
        auto xx=x+28+259.f*t.distance/track.length();
        ui.rect(xx,y+403,2,84,orange);
    }
    ui.text("0 m",x+28,y+505,10.9f,muted,.1f);
    ui.text(track.mountain()?"6.213 m":"1.802 m",x+287,y+505,10.9f,muted,.1f,1);
    unsigned selected=request.selectedTurn?request.selectedTurn:t.corner;
    if(selected && selected<=turns.size()) {
        const float apex=turns[selected-1].apex;
        float xx=x+28+259.f*apex/track.length();
        float yy=y+484-(track.mountain()?track.at(apex).height*.397f+3.f:5.f);
        ui.rect(xx-.76f,yy,1.52f,y+486-yy,ice);
        ui.circle({xx,yy},5.f,ink);
        ui.circle({xx,yy},3.f,ice);
        std::snprintf(line,sizeof line,"C%02u    /    VÉRTICE A %.0f m",selected,apex);
        ui.text(line,x+28,y+531,10.5f,ice,.52f);
    }
    ui.rect(x+312,y+78,1,438,faint);
    auto left=x+335;
    auto title=[&](const char* label,float dx) {ui.text(label,left+dx,y+89,10.7f,muted,.44f,dx?1:0);};
    title("CURVA",0); title(t.completed?"TIEMPO":"ACTUAL",293); title("ANTERIOR",379);
    title(t.completed?"RÉC. PREV.":"MEJOR V.",463); title("DIF. (s)",551);
    double extent=.01;
    const auto& compare=pb?t.bestCorners:t.lastCorners;
    for(unsigned i=0;i<turns.size();++i)
        if(t.corners[i] && compare[i]) extent=std::max(extent,std::abs(shownGap(t.corners[i],compare[i])));
    for(unsigned i=0;i<turns.size();++i) {
        float row=y+113+18.f*i;
        bool highlight=i+1==selected;
        if(highlight || !(i%2))
            ui.rect(left-4,row-13,561,17,highlight?V4{.2f,.92f,.82f,.115f}:V4{.86f,.9f,.95f,.041f});
        std::snprintf(line,sizeof line,"%02u",i+1);
        ui.text(line,left+3,row,11.1f,highlight?aqua:muted,.1f);
        ui.text(turns[i].name,left+34,row,12.3f,highlight?aqua:ice,.04f);
        auto val=t.corners[i],previous=t.lastCorners[i],best=t.bestCorners[i],ref=pb?best:previous;
        auto cell=[&](float dx,double time) {
            ui.text(time?d.stamp(time):"-",left+dx,row,12.1f,time?ice:muted,.13f,1);
        };
        double gap=shownGap(val,ref);
        if(val && ref) {
            float bar=26.f*float(gap/extent);
            ui.rect(left+198,row-10,.97f,11,faint);
            if(std::abs(gap)>=.0005)
                ui.rect(left+198+std::min(bar,0.f),row-7,std::abs(bar),5,difference(gap));
        }
        cell(293,val); cell(379,previous); cell(463,best);
        ui.text(val && ref?d.change(gap):"-",left+551,row,12.25f,val && ref?difference(gap):muted,.12f,1);
    }
    bool pad=request.padHints;
    TurnHighlights peaks(t);
    if(peaks.gained.turn || peaks.lost.turn) {
        ui.text(pb?"REF.   RÉCORD":"REF.   ANTERIOR",left,y+531,10.5f,cyan,.43f);
        auto jump=[&](TurnHighlights::Result point,bool faster) {
            if(!point.turn) return;
            const char* key=faster?(pad?"IZQ.":"A"):(pad?"DER.":"D");
            std::snprintf(line,sizeof line,"%s   MAYOR %s   C%02u   %s",key,
                          faster?"GANANCIA":"PÉRDIDA",point.turn,d.change(point.seconds));
            ui.text(line,left+(faster?132:551),y+531,10.4f,faster?gain:loss,.19f,faster?0.f:1.f);
        };
        jump(peaks.gained,true);
        jump(peaks.lost,false);
    } else {
        ui.text(pb?"DIF.  /  MEJOR VUELTA PERSONAL":"DIF.  /  VUELTA ANTERIOR",left,y+531,10.5f,cyan,.57f);
        ui.text("TIEMPOS POR CURVA EN SEGUNDOS",left+551,y+531,10.5f,muted,.37f,1);
    }
    ui.rect(x+26,y+544,866,1,faint);
    ui.text(pad?"MENÚ   SEGUIR":"P   CONTINUAR",x+28,y+574,11.8f,orange,.45f);
    ui.text(pad?"Y   REFERENCIA":"G   REFERENCIA",x+165,y+574,11.5f,ice,.4f);
    if(t.completed || t.last)
        ui.text(pad?(t.completed?"X   EN CURSO":"X   ÚLTIMA VUELTA"):(t.completed?"TAB   EN CURSO":"TAB   ÚLTIMA VUELTA"),x+301,y+574,11.5f,ice,.4f);
    if(t.corner) {
        ui.text(pad?"CRUCETA   CURVA":"W / S   CURVA",x+486,y+574,11.5f,ice,.38f);
        ui.text(pad?"A   REPETIR":"ESPACIO   REPETIR",x+614,y+574,11.5f,aqua,.39f);
    } else ui.text("COMPLETA UNA CURVA PARA REPETIRLA",x+486,y+574,11.1f,muted,.29f);
    ui.text(pad?"B   MENÚ":"F   MENÚ",x+888,y+574,11.5f,ice,.4f,1);
}

void traces(Painter& ui,const TurnTrace& data,const TrialView& trial,float w,bool pad) {
    using Point=TurnTrace::Point;
    constexpr unsigned intervals=TurnTrace::count-1;
    constexpr float top=158.f,span=204.f;
    const float x=w-reviewRight,left=x+13,right=left+span;
    const bool compare=trial.reference>0;
    float progress=saturate((trial.distance-data.start)/data.length);
    float apex=(data.apex-data.start)/data.length;
    float t=progress*intervals;
    unsigned k=std::min(unsigned(t),intervals-1);
    char text[64];
    ui.rect(x,top,230,345,ink);
    ui.text("TU VUELTA",left,top+21,10.3f,ice,.54f);
    if(compare) ui.text(trial.mode==GhostMode::best?"RÉCORD":"ANTERIOR",right,top+21,10.3f,cyan,.49f,1);
    ui.rect(left,top+31,span,1,faint);
    auto graph=[&](int row,const char* channel,float Point::*field,const char* unit,float min,float max) {
        float y=top+52+row*66;
        ui.text(channel,left,y,10.1f,muted,.43f);
        ui.rect(left,y+8,span,35,V4{.67f,.78f,.88f,.068f});
        ui.rect(left,y+25,span,1,V4{.67f,.78f,.88f,.13f});
        ui.rect(left+span*apex,y+8,.97f,35,faint);
        auto draw=[&](const auto& series,V4 tint,float end,float width) {
            auto point=[&](float f,float value) {
                return V2{left+span*f,y+41-31*saturate((value-min)/(max-min))};
            };
            auto a=point(0,series[0].*field);
            for(unsigned i=1;i<=intervals;++i) {
                auto b=point(float(i)/intervals,series[i].*field);
                ui.line(a,b,width,tint);
                a=b;
            }
            float value=std::lerp(series[k].*field,series[k+1].*field,t-k);
            ui.circle(point(progress,value),width+1.58f,tint);
            if(field==&Point::brake || field==&Point::throttle) value*=100;
            std::snprintf(text,sizeof text,field==&Point::lateral?"%+.2f%s":"%.0f%s",value,unit);
            ui.text(text,end,y,11.25f,tint,.07f,1);
        };
        ui.rect(left+span*progress-.74f,y+6,1.48f,39,orange);
        if(compare) draw(data.reference,cyan,right,2.24f);
        draw(data.lap,ice,compare?right-62:right,1.45f);
    };
    float low=1000,high=0,side=1.f;
    for(auto series:{&data.lap,&data.reference}) {
        if(!compare && series==&data.reference) continue;
        for(const auto& p:*series) {
            low=std::min(low,p.kmh); high=std::max(high,p.kmh);
            side=std::max(side,std::abs(p.lateral));
        }
    }
    graph(0,"VELOCIDAD",&Point::kmh,"",std::max(0.f,low-3.f),high+3.f);
    graph(1,"FRENO",&Point::brake,"%",0,1);
    graph(2,"ACELERADOR",&Point::throttle,"%",0,1);
    graph(3,"LATERAL",&Point::lateral," m",-side,side);
    std::snprintf(text,sizeof text,"%.0f / %.0f m",data.length*progress,data.length);
    ui.text(text,left,top+314,10.85f,orange,.15f);
    ui.text("DERECHA  +",right,top+314,10.2f,muted,.32f,1);
    ui.text(pad?"X   OCULTAR GRÁFICOS":"T   OCULTAR GRÁFICOS",left,top+334,10.4f,aqua,.43f);
}
// A lap can be slower overall and still recover time from the apex out.
// Each segment is compared at the same first-passage station on both tapes.
void timeTrace(Painter& ui,const TurnTrace& data,const TrialView& timing) {
    constexpr float x=reviewLeft-294,y=173,left=x+68,right=x+280,span=right-left;
    constexpr float mid=y+61,half=27;
    constexpr unsigned last=TurnTrace::count-1;
    float limit=.01f;
    for(float d:data.gap) limit=std::max(limit,std::abs(d));
    limit=std::ceil(100.*double(limit))/100.;
    const float apex=saturate((data.apex-data.start)/data.length);
    const float progress=saturate((timing.distance-data.start)/data.length);
    auto point=[&](float u,float d) {return V2{left+span*u,mid-d*half/limit};};
    Display number;
    ui.rect(x,y,294,166,ink);
    ui.text("DIFERENCIA ACUMULADA",x+14,y+21,10.7f,ice,.67f);
    ui.text("SEGUNDOS",right,y+21,10.f,muted,.57f,1);
    ui.rect(left,mid-half-3,span,half*2+6,V4{.67f,.78f,.88f,.068f});
    ui.text(number.change(limit),left-8,mid-half+4,10.3f,muted,0,1);
    ui.text("0",left-8,mid+4,10.3f,muted,0,1);
    ui.text(number.change(-limit),left-8,mid+half+4,10.3f,muted,0,1);
    ui.rect(left,mid,span,1,faint);
    ui.rect(left+span*apex,mid-half-3,1,half*2+6,faint);
    auto stroke=[&](V2 a,V2 b,V4 tone) {
        auto fill=tone;
        fill.w=.17f;
        ui.quad({a.x,mid},a,b,{b.x,mid},fill);
        ui.line(a,b,1.85f,tone);
    };
    for(unsigned i=0;i<last;++i) {
        auto a=data.gap[i],b=data.gap[i+1];
        V2 p=point(float(i)/last,a),q=point(float(i+1)/last,b);
        if(a*b<0) {
            V2 zero=point((i+a/(a-b))/last,0);
            stroke(p,zero,difference(a));
            stroke(zero,q,difference(b));
        } else stroke(p,q,difference((a+b)*.5f));
    }
    float index=progress*last;
    unsigned k=std::min(last-1,unsigned(index));
    auto cursor=point(progress,std::lerp(data.gap[k],data.gap[k+1],index-k));
    ui.rect(cursor.x-.64f,mid-half-4,1.28f,half*2+8,orange);
    ui.circle(cursor,3.1f,ice);
    ui.text("ENTRADA",left,y+106,9.5f,muted,.28f);
    ui.text("VÉRTICE",left+span*apex,y+106,9.5f,muted,.28f,.5f);
    ui.text("SALIDA",right,y+106,9.5f,muted,.28f,1);
    ui.rect(x+14,y+116,266,1,faint);
    // Difference the two displayed clock readings in milliseconds, so
    // the split readouts add up to the finish time a driver actually sees.
    double total=shownGap(timing.cornerTime,timing.cornerTime-timing.cornerDelta);
    const double exitGap=shownGap(total,data.apexGap);
    ui.text("HASTA EL VÉRTICE",x+14,y+134,10.5f,muted,.47f);
    ui.text(number.change(data.apexGap),right,y+135,13.5f,difference(data.apexGap),.1f,1);
    ui.text("DEL VÉRTICE A LA SALIDA",x+14,y+155,10.5f,muted,.47f);
    ui.text(number.change(exitGap),right,y+156,13.5f,difference(exitGap),.1f,1);
}
void drivingLines(Painter& ui,const Track& track,const TurnTrace& trace,const TrialView& t) {
    using Point=CornerPlan::Point;
    const bool compare=t.reference>0;
    const float x=reviewLeft-294,y=compare?347:173;
    const auto origin=V2{x+20,y+32};
    const CornerPlan map(track,trace,compare);
    ui.rect(x,y,294,compare?211:191,ink);
    ui.text("TRAZADAS",x+14,y+21,10.7f,ice,.67f);
    char text[48];
    std::snprintf(text,sizeof text,"%.0f m",trace.length);
    ui.text(text,x+280,y+21,10.5f,muted,.35f,1);
    ui.rect(x+14,y+27,266,97,V4{.67f,.78f,.88f,.058f});
    for(unsigned i=1;i<map.count;++i) {
        auto& a=map.samples[i-1];
        auto& b=map.samples[i];
        ui.quad(origin+a.left,origin+a.right,origin+b.right,origin+b.left,V4{.25f,.294f,.33f,1});
    }
    auto path=[&](V2 Point::*field,float width,V4 color) {
        auto last=origin+map.samples.front().*field;
        for(unsigned i=1;i<map.count;++i) {
            auto next=origin+map.samples[i].*field;
            ui.line(last,next,width,color);
            last=next;
        }
    };
    path(&Point::left,.97f,muted);
    path(&Point::right,.97f,muted);
    if(compare) path(&Point::reference,3.7f,cyan);
    path(&Point::own,1.56f,ice);
    float apex=(trace.apex-trace.start)/trace.length;
    ui.line(origin+map.at(apex,&Point::left),origin+map.at(apex,&Point::right),1.6f,orange);
    auto marker=[&](float d,V2 Point::*field,V4 color,float radius) {
        if(d<trace.start || d>trace.start+trace.length) return;
        auto center=origin+map.at((d-trace.start)/trace.length,field);
        ui.circle(center,radius+1.2f,black);
        ui.circle(center,radius,color);
    };
    if(compare && t.hasGhost) marker(t.ghostDistance,&Point::reference,cyan,4.4f);
    marker(t.distance,&Point::own,ice,2.93f);

    ui.text("KM/H",x+14,y+143,10,muted,.51f);
    ui.text("ENTRADA",x+134,y+143,9.9f,muted,.21f,1);
    ui.text("VÉRTICE",x+209,y+143,9.9f,orange,.21f,1);
    ui.text("SALIDA",x+280,y+143,9.9f,muted,.21f,1);
    ui.rect(x+14,y+151,266,1,faint);
    auto speeds=[&](float base,const char* label,V4 tone,const auto& line,float mid) {
        ui.text(label,x+14,base,10.4f,tone,.27f);
        auto speed=[&](float end,float kmh) {
            std::snprintf(text,sizeof text,"%.0f",kmh);
            ui.text(text,x+end,base,13.f,tone,.15f,1);
        };
        speed(134,line.front().kmh);
        speed(209,mid);
        speed(280,line.back().kmh);
    };
    speeds(y+173,"TÚ",ice,trace.lap,trace.apexKmh);
    if(compare)
        speeds(y+195,t.mode==GhostMode::best?"RÉCORD":"ANTERIOR",cyan,trace.reference,trace.referenceApexKmh);
}
void replayHUD(Painter& ui,const Track& track,const Request& r,float w,float h) {
    auto& c=r.clip;
    auto& t=r.trial;
    auto name=track.turns()[c.turn-1].name;
    Display time;
    char temp[88];
    float x=27,y=25;
    ui.rect(x,y,294,140,ink);
    ui.rect(x,y,3.1f,140,aqua);
    std::snprintf(temp,sizeof temp,"REPETICIÓN   /   VUELTA %02u",t.lap);
    ui.text(temp,x+14,y+21,11,aqua,1);
    std::snprintf(temp,sizeof temp,"C%02u    %s",c.turn,name);
    ui.text(temp,x+14,y+48,18,ice,.15f);
    ui.rect(x+14,y+59,266,1,faint);
    ui.text("TU VUELTA",x+14,y+82,10.7f,muted,.48f);
    ui.text(time.stamp(c.turnTime),x+157,y+82,16,ice,.11f,1);
    if(c.comparison) {
        ui.text(t.mode==GhostMode::best?"RÉCORD":"ANTERIOR",x+14,y+106,10.7f,cyan,.48f);
        ui.text(time.stamp(c.comparison),x+157,y+106,16,cyan,.11f,1);
        double d=shownGap(c.turnTime,c.comparison);
        ui.text(time.change(d),x+280,y+97,21,difference(d),-.27f,1,1);
        ui.text("TIEMPOS ALINEADOS EN LA ENTRADA",x+14,y+128,10.1f,muted,.47f);
    } else ui.text("SIN REFERENCIA PARA ESTA CURVA",x+14,y+127,10.7f,muted,.4f);

    const char* lenses[]={"PERSECUCIÓN","CABINA","TRES CUARTOS","CAPÓ","FRONTAL","PISTA"};
    ui.rect(w-226,y,199,c.comparison?116.f:57.f,ink);
    ui.text(track.name(),w-40,y+23,13,ice,.65f,1);
    std::snprintf(temp,sizeof temp,"CÁMARA   /   %s",lenses[unsigned(r.camera)]);
    ui.text(temp,w-40,y+43,10.5f,muted,.45f,1);
    if(c.comparison) {
        ui.rect(w-212,y+54,172,1,faint);
        ui.text("EN EL MISMO PUNTO",w-40,y+74,10.3f,muted,.51f,1);
        std::snprintf(temp,sizeof temp,"%.0f",r.pose.kmh());
        ui.text(temp,w-209,y+101,20,ice,.04f,0,1);
        ui.text("/",w-149,y+101,15,muted);
        std::snprintf(temp,sizeof temp,"%.0f",c.referenceKmh);
        ui.text(temp,w-106,y+101,20,cyan,.04f,.5f,1);
        ui.text("KM/H",w-40,y+100,10,muted,.33f,1);
    }

    if(c.trace) {
        traces(ui,*c.trace,t,w,r.padHints);
        if(c.comparison) timeTrace(ui,*c.trace,t);
        drivingLines(ui,track,*c.trace,t);
    } else {
        float y0=y+(c.comparison?122.f:63.f);
        ui.rect(w-226,y0,199,30,ink);
        ui.text(r.padHints?"X    GRÁFICOS POR DISTANCIA":"T    GRÁFICOS POR DISTANCIA",w-40,y0+19,10.4f,aqua,.37f,1);
    }
    float center=w*.5f;
    ui.rect(center-356,h-reviewBottom,712,85,ink);
    std::snprintf(temp,sizeof temp,"%s   %05.2f s",c.still?"PAUSA":"TIEMPO",c.position);
    ui.text(temp,center-340,h-86,12,ice,.32f);
    std::snprintf(temp,sizeof temp,"%3.0f KM/H   /   %c",r.pose.kmh(),r.pose.gear<0?'R':char('0'+r.pose.gear));
    ui.text(temp,center-182,h-86,12.2f,ice,.1f);
    ui.rect(center-65,h-95,73,3.5f,faint);
    ui.rect(center-65,h-88,73,3.5f,faint);
    ui.rect(center-65,h-95,73*r.pose.throttle,3.5f,aqua);
    ui.rect(center-65,h-88,73*r.pose.brake,3.5f,orange);
    if(c.position>=c.leadIn && c.comparison) {
        ui.text(c.position<c.leadIn+c.turnTime?"DIF. DESDE ENTRADA":"DIF. DE CURVA",center+244,h-86,10.8f,muted,.33f,1);
        double gap=c.position<c.leadIn+c.turnTime?c.delta:shownGap(c.turnTime,c.comparison);
        ui.text(time.change(gap),center+340,h-86,15.1f,difference(gap),.04f,1);
    }
    auto bar=[&](double s){return center-339+678.f*float(s/c.duration);};
    ui.rect(center-339,h-73,678,3.5f,faint);
    ui.rect(bar(c.leadIn),h-73,bar(c.leadIn+c.turnTime)-bar(c.leadIn),3.5f,cyan);
    ui.rect(bar(c.position)-1.5f,h-78,3,13,orange);
    bool pad=r.padHints;
    ui.text(pad?(c.still?"A   REPRODUCIR":"A   PAUSA"):(c.still?"ESPACIO   REPRODUCIR":"ESPACIO   PAUSA"),center-339,h-42,11.2f,aqua,.22f);
    ui.text(pad?"IZQ / DER   BUSCAR":"A / D   BUSCAR",center-189,h-42,11.2f,ice,.22f);
    ui.text(pad?"CRUCETA   CURVA":"W / S   CURVA",center-80,h-42,11.2f,ice,.22f);
    ui.text(pad?"RB   CÁMARA":"C   CÁMARA",center+27,h-42,11.2f,ice,.22f);
    ui.text(pad?"B   TIEMPOS":"F   TIEMPOS",center+118,h-42,11.2f,ice,.22f);
    ui.text(pad?"MENÚ   SEGUIR":"P   CONTINUAR",center+339,h-42,11.2f,orange,.22f,1);
}
void scaleLabel(Painter& ui,const Request& r,float x,float y) {
    char line[96];
    const char* method=r.scale==1?"NATIVA":(r.preferMSL || !r.useFX)?"MSL":"AUTO";
    std::snprintf(line,sizeof line,"%s    %ld%%    /    %ld × %ld",method,std::lround(r.scale*100),
                  std::lround(r.scale*r.width),std::lround(r.scale*r.height));
    ui.text(line,x,y,11.5f,aqua,.48f,.5f);
}
void pauseMenu(Painter& ui,const Track& track,const Request& r,float w,float h) {
    float x=.5f*w-362,y=.5f*h-212;
    ui.rect(0,0,w,h,V4{.01f,.018f,.031f,.596f});
    ui.rect(x,y,724,424,V4{.023f,.04f,.061f,.948f});
    ui.rect(x,y,724,3.2f,orange);
    emblem(ui,x+27,y+26,23,orange);
    ui.text("PAUSA",x+78,y+49,23,ice,1.5f);
    scaleLabel(ui,r,x+356,y+45);
    ui.text("AUTÓDROMO    /    BRUMA S6",x+697,y+45,11,muted,.96f,1);
    ui.rect(x+26,y+68,671,1,faint);
    ui.text("NUEVA SESIÓN",x+28,y+98,11,aqua,1.07f);
    bool pad=r.padHints;
    ui.text(pad?"IZQ / DER   PISTA":"TAB   CAMBIAR PISTA",x+355,y+98,10.8f,muted,.56f,1);
    bool mount=r.selected==Circuit::panorama;
    ui.rect(x+27,y+112,331,77,V4{.16f,.23f,.32f,.41f});
    ui.rect(x+27,y+112,3.4f,77,aqua);
    ui.text(mount?"Mount Panorama":"Bahía Clara",x+43,y+145,24.6f,ice,-.28f);
    ui.text(mount?"BATHURST    /    6,213 KM    /    23 CURVAS":"COSTA    /    1,802 KM    /    8 CURVAS",
            x+44,y+172,10.6f,muted,.42f);
    auto item=[&](float top,const char* key,const char* value,V4 tone) {
        ui.text(key,x+28,y+top,11.7f,muted,.41f);
        ui.text(value,x+354,y+top,13,tone,.19f,1);
    };
    item(211,pad?"LB   MODALIDAD":"L   MODALIDAD",r.timed?"Contrarreloj":"Práctica libre",ice);
    item(234,pad?"Y   FANTASMA":"G   FANTASMA",r.timed?nameOf(r.ghostMode):"-",r.timed?cyan:muted);
    constexpr const char* lights[]={"Día","Tarde","Atardecer"};
    item(257,pad?"RB   LUZ":"K   LUZ",lights[unsigned(r.selectedLight)],ice);
    if(r.trial.best && track.id()==r.selected && r.timed) {
        Display d;
        item(280,"MEJOR VUELTA",d.stamp(r.trial.best,true),aqua);
    }
    ui.rect(x+27,y+301,331,43,V4{.16f,.23f,.32f,.44f});
    ui.text(pad?"A   INICIAR NUEVA SESIÓN":"ENTER   INICIAR NUEVA SESIÓN",x+192,y+328,13,ice,.58f,.5f);
    ui.rect(x+383,y+88,1,255,faint);
    ui.text("CONTROLES",x+410,y+98,11,aqua,1.07f);
    int i=0;
    auto line=[&](const char* key,const char* value){
        ui.text(key,x+410,y+126+i*24,12,muted,.45f);
        ui.text(value,x+697,y+126+i*24,13.1f,ice,.07f,1);++i;
    };
    if(pad) {
        line("RT / LT","Acelerar y frenar");line("STICK IZQ.","Girar");
        line("B / A","Reversa y freno de mano");line("RB / LB","Cámara y mirar atrás");
        line("IZQUIERDA","Recolocar y anular vuelta");line("ARRIBA / X","Repetir y ver tiempos");
        line("DERECHA",r.autoReplay?"Ocultar miniaturas":"Mostrar miniaturas");
        line("ABAJO","Datos de conducción");line("Y","Cambiar fantasma");
    } else {
        line("W / S","Acelerar y frenar");line("A / D","Girar");
        line("X / ESPACIO","Reversa y freno de mano");line("C / V","Cámara y mirar atrás");
        line("R",r.trial.phase==TrialPhase::timed?"Recolocar y anular vuelta":"Recolocar coche");
        line("E / F","Repetir y ver tiempos");
        line("I",r.autoReplay?"Ocultar miniaturas":"Mostrar miniaturas");
        line("T / H / M","Datos, interfaz y silencio");line("1 / 2 / 3","Escala 67%, 80% y 100%");
        line("4","Rendimiento al 80% con MSL");
    }
    ui.rect(x+26,y+365,671,1,faint);
    ui.text(pad?"MENÚ   CONTINUAR":"P   CONTINUAR",x+28,y+400,15.6f,orange,1.f);
    if(r.trial.phase!=TrialPhase::practice) ui.text(pad?"X   TIEMPOS POR CURVA":"F   TIEMPOS POR CURVA",x+369,y+399,12.3f,aqua,.76f,.5f);
    ui.text(track.name(),x+697,y+399,12,muted,.63f,1);
}
void drive(Painter& ui,const Pose& p,float w,float h) {
    float x=w-261,y=h-137;
    ui.quad(V2{x+26,y},V2{w-27,y},V2{w-27,h-27},V2{x,h-27},black);
    char temp[48];
    std::snprintf(temp,sizeof temp,"%d",int(std::lround(p.kmh())));
    ui.text(temp,x+158,y+74,64,ice,-1.7f,1,1);
    ui.text("KM/H",x+155,y+95,11,muted,1.9f,1);
    ui.rect(x+173,y+31,1,58,V4{1,1,1,.28f});
    std::snprintf(temp,sizeof temp,"%c",p.gear<0?'R':char('0'+p.gear));
    ui.text(temp,x+202,y+72,38,orange,.2f,.5f,1);
    ui.text("AUTO",x+202,y+90,9,muted,.75f,.5f);
    for(int i=0;i<28;++i) {
        float start=x+32+i*6.84f;
        V4 color=i<25?aqua:orange;
        if(p.rpm/Vehicle::redline<(i+.5f)/28) color.w=.19f;
        ui.quad(V2{start,y+18},V2{start+5,y+18},V2{start+7,y+10},V2{start+2,y+10},color);
    }
    std::snprintf(temp,sizeof temp,"%04d RPM",int(p.rpm));
    ui.text(temp,x+18,y+95,11,muted,.34f);
    ui.rect(x+4,h-29,230,2,V4{1,1,1,.19f});
    ui.rect(x+4,h-29,230*p.throttle,2,aqua);
    ui.rect(x+4,h-32,230*p.brake,3,orange);
}
void contactTelemetry(Painter& ui,const Pose& p,float y) {
    constexpr float x=27, width=226;
    constexpr V4 grid{.59f,.72f,.78f,.46f};
    ui.rect(x,y,width,177,black);
    ui.text("CARGA POR RUEDA",x+13,y+21,11,muted,.85f);
    ui.text("kN",x+width-13,y+21,12,ice,.4f,1);
    auto center=V2{x+width*.5f,y+87};
    for(int i=0;i<4;++i) {
        float left=x+(i%2?173:13);
        float pos=y+(i<2?63:118);
        const auto& wheel=p.wheels[i];
        float fill=saturate(wheel.load/(Vehicle::weight*.5f));
        auto color=wheel.slip>.65f?orange:aqua;
        char value[24];
        std::snprintf(value,sizeof value,"%.2f",wheel.load*.001f);
        ui.text(value,left+20,pos,15,ice,.1f,.5f);
        ui.rect(left,pos+7,40,3,grid);
        ui.rect(left,pos+7,40*fill,3,color);
    }
    for(int i=0;i<48;++i) {
        auto point=[&](int k){return center+direction(tau*k/48)*33.f;};
        ui.line(point(i),point(i+1),1,grid);
    }
    ui.line(center-V2{0,44},center+V2{0,44},.7f,grid);
    ui.line(center-V2{44,0},center+V2{44,0},.7f,grid);
    V2 g{p.lateralG,-p.longitudinalG};
    V2 tip=center+g*(33.f/std::max(1.f,simd_length(g)/1.36f));
    ui.line(center,tip,1.65f,orange);
    ui.circle(tip,4,orange);
    char data[40];
    std::snprintf(data,sizeof data,"LONG  %+.2f g",p.longitudinalG);
    ui.text(data,x+13,y+163,11,muted,.25f);
    std::snprintf(data,sizeof data,"LAT  %+.2f g",p.lateralG);
    ui.text(data,x+width-13,y+163,11,muted,.25f,1);
}
void readings(Painter& ui,const Metrics& metrics,const Request& request,float w,float h) {
    const Cadence& m=request.displayed?*request.displayed:metrics.submitted;
    auto s=metrics.latest;
    float right=w-27;
    char temp[128];
    bool tall=request.details && h>=500;
    float x=right-(tall?265.f:request.displayed?144.f:167.f);
    ui.rect(x,25,right-x,tall?(s.latency?319.f:298.f):35.f,black);
    float pos=48;
    std::snprintf(temp,sizeof temp,request.displayed?"%3.0f FPS":"%3.0f ENV/S",m.fps);
    ui.text(m.n>=8?temp:"METAL 4",x+12,pos,14,ice,.38f);
    if(tall) {
        std::snprintf(temp,sizeof temp,"%.2f ms",m.lastMs);
        ui.text(m.n?temp:"N/D",right-12,pos,14,aqua,.3f,1);
    }
    float chartX=tall?x+12:right-59, chartW=tall?241:47, chartY=tall?98:50;
    float chartH=tall?36:14;
    ui.rect(chartX,chartY-chartH*.5f,chartW,.65f,V4{1,1,1,.38f});
    for(unsigned i=1;i<m.n;++i) {
        auto point=[&](unsigned k) {
            float t=m.intervals[(m.cursor+Cadence::window-m.n+k)%Cadence::window];
            return V2{chartX+chartW*k/(m.n-1),chartY-chartH*saturate(t/33.3333f)};
        };
        ui.line(point(i-1),point(i),1.4f,aqua);
    }
    if(!tall) return;
    if(w>=650) contactTelemetry(ui,request.pose,
        request.hud?(request.trial.phase!=TrialPhase::practice?281.f:(request.muted || request.audioUnavailable?113.f:91.f)):25.f);
    pos=119;
    auto row=[&](const char* key,const char* value) {
        ui.text(key,x+12,pos,12,muted,.54f);
        ui.text(s.id?value:"N/D",right-12,pos,12.5f,ice,.2f,1);
        pos+=21.f;
    };
    std::snprintf(temp,sizeof temp,"%.2f / %.2f ms",m.p95,m.p99); row("P95 / P99",m.n?temp:"N/D");
    std::snprintf(temp,sizeof temp,"%.2f ms",s.cpuMs); row("CPU METAL",temp);
    std::snprintf(temp,sizeof temp,"%.2f ms",s.gpuMs); row("GPU",s.gpuMs<0?"N/D":temp);
    std::snprintf(temp,sizeof temp,"%.3f ms",s.physicsMs); row("FÍSICA · 240 Hz",temp);
    std::snprintf(temp,sizeof temp,"%.1f MiB",s.footprintMiB); row("MEMORIA",s.footprintMiB<0?"N/D":temp);
    std::snprintf(temp,sizeof temp,"%u",s.draws); row("DRAW CALLS",temp);
    std::snprintf(temp,sizeof temp,"%u / %u",s.mainTriangles,s.triangles); row("TRI VISTA / TOTAL",temp);
    std::snprintf(temp,sizeof temp,"%u × %u",s.width,s.height); row(s.metalFX?"INTERNA + FX":s.width<s.outputWidth?"INTERNA MSL":"INTERNA",temp);
    std::snprintf(temp,sizeof temp,"%u × %u",s.outputWidth,s.outputHeight); row("SALIDA",temp);
    row("TÉRMICA",thermalName(s.thermal));
    if(s.latency) row("LAT. PREFERIDA",s.latency==2?"2 FOTOGRAMAS":"1 FOTOGRAMA");
}
}
Atlas Atlas::build() {
    Atlas atlas;
    Canvas sheet(2048,1536);
    int x=1,y=1,maxH=0;
    for(int face=0;face<2;++face) {
        float em=face?128.f:52.f;
        auto font=CTFontCreateWithName(face?CFSTR("AvenirNext-BoldItalic"):CFSTR("AvenirNext-DemiBold"),em,nullptr);
        for(UniChar c=32;c<256;++c) {
            if((c>126 && c<160) || (face && (c<'0' || c>'9') && c!='R' && c!=':' && c!='.' && c!='+' && c!='-')) continue;
            CGGlyph g;
            if(!CTFontGetGlyphsForCharacters(font,&c,&g,1)) continue;
            CGRect bounds=CTFontGetBoundingRectsForGlyphs(font,kCTFontOrientationHorizontal,&g,nullptr,1);
            CGSize advance;
            CTFontGetAdvancesForGlyphs(font,kCTFontOrientationHorizontal,&g,&advance,1);
            int gw=int(std::ceil(bounds.size.width))+8,gh=int(std::ceil(bounds.size.height))+8;
            if(x+gw>=sheet.mask.width){x=1;y+=maxH+2;maxH=0;}
            if(y+gh>=sheet.mask.height) {CFRelease(font); throw std::runtime_error("Atlas de texto insuficiente");}
            float left=std::floor(bounds.origin.x)-4;
            float top=std::ceil(bounds.origin.y+bounds.size.height)+4;
            CGPoint pos=CGPointMake(x-left,sheet.mask.height-y-top);
            CTFontDrawGlyphs(font,&g,&pos,1,sheet.cg);
            V2 dims{float(sheet.mask.width),float(sheet.mask.height)};
            atlas.fonts[face][c]={V2{left,-top}/em,V2{float(gw),float(gh)}/em,
                                 V2{float(x),float(y)}/dims,V2{float(x+gw),float(y+gh)}/dims,float(advance.width)/em};
            x+=gw+2; maxH=std::max(maxH,gh);
        }
        CFRelease(font);
    }
    atlas.mask=std::move(sheet.mask);
    return atlas;
}
Mask Atlas::instruments() {
    // 16 monospaced glyphs and four status labels. Internal coordinates in
    // the physical LCD are top-down, like the font atlas and texture memory.
    Canvas sheet(1024,192);
    auto draw=[&](std::u16string_view value,CGFloat x,CGFloat baseline,CGFloat size) {
        auto font=CTFontCreateWithName(CFSTR("Menlo-Bold"),size,nullptr);
        std::array<CGGlyph,16> glyphs{};
        std::array<CGPoint,16> points{};
        CGFloat width=0;
        for(unsigned j=0;j<value.size();++j) {
            UniChar ch=value[j];
            CTFontGetGlyphsForCharacters(font,&ch,&glyphs[j],1);
            CGSize advance;
            CTFontGetAdvancesForGlyphs(font,kCTFontOrientationHorizontal,&glyphs[j],&advance,1);
            points[j]=CGPointMake(width,sheet.mask.height-baseline);
            width+=advance.width;
        }
        for(unsigned j=0;j<value.size();++j) points[j].x+=x-.5*width;
        CTFontDrawGlyphs(font,glyphs.data(),points.data(),value.size(),sheet.cg);
        CFRelease(font);
    };
    std::u16string_view digits=u"0123456789:.+-VS";
    for(unsigned i=0;i<digits.size();++i) draw(digits.substr(i,1),32+i*64,81,91);
    unsigned label=0;
    for(std::u16string_view text:{u"LIBRE",u"LISTO",u"REC",u"ANULADA"})
        draw(text,128+256*label++,162,52);
    return std::move(sheet.mask);
}
Mask Atlas::banner(bool mount) {
    Canvas sheet(2048,960);
    auto font=CTFontCreateWithName(CFSTR("AvenirNext-HeavyItalic"),103,nullptr);
    CGContextTranslateCTM(sheet.cg,0,800);
    std::u16string_view name=mount?u"MOUNT PANORAMA":u"BAHÍA CLARA";
    float x=0;
    std::array<CGGlyph,32> glyphs{};
    std::array<CGPoint,32> points{};
    for(unsigned i=0;i<name.size();++i) {
        UniChar c=name[i];
        CTFontGetGlyphsForCharacters(font,&c,&glyphs[i],1);
        CGSize advance;
        CTFontGetAdvancesForGlyphs(font,kCTFontOrientationHorizontal,&glyphs[i],&advance,1);
        points[i]=CGPointMake(x,41);
        x+=advance.width+(mount?6:13);
    }
    for(auto& p:points) p.x+=1024-x*.5f;
    CTFontDrawGlyphs(font,glyphs.data(),points.data(),name.size(),sheet.cg);
    CFRelease(font);
    for(int side:{0,1}) for(int k=0;k<(mount?4:6);++k) {
        float a=(side?(mount?1682:1548):69)+k*67.f;
        CGContextMoveToPoint(sheet.cg,a,36);
        CGContextAddLineToPoint(sheet.cg,a+38,36);
        CGContextAddLineToPoint(sheet.cg,a+86,124);
        CGContextAddLineToPoint(sheet.cg,a+48,124);
        CGContextClosePath(sheet.cg);
        CGContextFillPath(sheet.cg);
    }
    CGContextTranslateCTM(sheet.cg,0,-160);
    auto plate=CTFontCreateWithName(CFSTR("AvenirNext-BoldItalic"),105,nullptr);
    int i=0;
    for(char16_t ch:std::u16string_view(u"BRUMA S6")) {
        UniChar c=ch;
        CGGlyph glyph;
        CTFontGetGlyphsForCharacters(plate,&c,&glyph,1);
        CGPoint point=CGPointMake(650+i*94,42);
        CTFontDrawGlyphs(plate,&glyph,&point,1,sheet.cg);
        ++i;
    }
    CFRelease(plate);
    // Three 256 x 160 cells share the lower row with the licence plate.
    auto signs=CTFontCreateWithName(CFSTR("AvenirNext-Heavy"),117,nullptr);
    int board=0;
    for(std::u16string_view str:{u"50",u"100",u"150"}) {
        CGGlyph digits[3]{};
        CGPoint origins[3]{};
        CGFloat width=0;
        for(unsigned j=0;j<str.size();++j) {
            UniChar code=str[j];
            CTFontGetGlyphsForCharacters(signs,&code,&digits[j],1);
            CGSize advance;
            CTFontGetAdvancesForGlyphs(signs,kCTFontOrientationHorizontal,&digits[j],&advance,1);
            origins[j]=CGPointMake(width,39);
            width+=advance.width;
        }
        CGFloat center=board==2?1664:128+board*256;
        for(unsigned j=0;j<str.size();++j) origins[j].x+=center-width*.5f;
        CTFontDrawGlyphs(signs,digits,origins,str.size(),sheet.cg);
        ++board;
    }
    CFRelease(signs);
    CGContextTranslateCTM(sheet.cg,0,-640);
    int tile=0;
    for(std::u16string_view line:{u"BATHURST",u"MOUNTAIN STRAIGHT",u"THE CUTTING",u"SKYLINE",
                                  u"THE ESSES",u"CONROD STRAIGHT",u"THE CHASE",u"PIT LANE"}) {
        auto type=CTFontCreateWithName(CFSTR("AvenirNext-HeavyItalic"),109,nullptr);
        CGFloat width=0;
        for(unsigned j=0;j<line.size();++j) {
            UniChar ch=line[j];
            CTFontGetGlyphsForCharacters(type,&ch,&glyphs[j],1);
            points[j]=CGPointMake(width,39);
            CGSize advance;
            CTFontGetAdvancesForGlyphs(type,kCTFontOrientationHorizontal,&glyphs[j],&advance,1);
            width+=advance.width+5;
        }
        CGContextSaveGState(sheet.cg);
        CGFloat factor=std::min(1.15,927./width);
        CGContextTranslateCTM(sheet.cg,512+(tile%2)*1024-.5*factor*width,480-(tile/2)*160);
        CGContextScaleCTM(sheet.cg,factor,1);
        CTFontDrawGlyphs(type,glyphs.data(),points.data(),line.size(),sheet.cg);
        CGContextRestoreGState(sheet.cg);
        CFRelease(type);
        ++tile;
    }
    return std::move(sheet.mask);
}
unsigned drawHUD(std::span<OverlayVertex> vertices,const Atlas& atlas,const Track& track,
                 const Request& request,const Metrics& metrics) {
    float scale=hudScale(request.width,request.height);
    float w=request.width/scale,h=request.height/scale;
    Painter ui{vertices,atlas,scale};
    if(request.clip.turn) {
        if(request.hud) replayHUD(ui,track,request,w,h);
        return ui.count;
    }
    if(request.paused && request.sheet) {
        splitSheet(ui,track,request,w,h);
        return ui.count;
    }
    if(request.hud) {
        ui.quad(V2{27,25},V2{296,25},V2{283,80},V2{27,80},black);
        emblem(ui,42,42,21,orange);
        ui.text(track.name(),88,49,16.6f,ice,1.04f);
        ui.text(track.mountain()?"BRUMA S6   /   6,213 KM":"BRUMA S6   /   1,802 KM",89,67,10,muted,.81f);
        map(ui,track,request,h);
        timings(ui,track,request,w,h);
        drive(ui,request.pose,w,h);
        if(request.showScale && !request.paused && w>888) {
            ui.rect(w*.5f-141,h-59,282,32,black);
            scaleLabel(ui,request,w*.5f,h-38);
        } else if(request.hints && !request.trial.hasGhost && request.time<12.f && !request.paused && w>888) {
            ui.rect(w*.5f-190,h-59,380,32,black);
            ui.text(request.padHints?"RT / LT   PEDALES     RB   CÁMARA     MENÚ   PAUSA":"WASD   CONDUCIR     C   CÁMARA     T   DATOS     P   PAUSA",w*.5f,h-38,11,ice,.38f,.5f);
        }
        if(request.muted || request.audioUnavailable)
            ui.text(request.audioUnavailable?"AUDIO NO DISPONIBLE":"SIN AUDIO",31,request.trial.phase!=TrialPhase::practice?268:101,11,ice,.46f);
    }
    if((request.hud && request.performance) || request.details) readings(ui,metrics,request,w,h);
    if(request.paused) pauseMenu(ui,track,request,w,h);
    return ui.count;
}
}
