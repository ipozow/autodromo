#include "Painter.hpp"
#include "RaceHud.hpp"
#include "ClockDisplay.hpp"
#include "CornerPlan.hpp"
#include "DrillLayout.hpp"
#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <cstdio>
#include <stdexcept>

namespace autodromo {
using namespace hud;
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
    if(request.race.active()) {
        for(unsigned id=1;id<fieldSize;++id) {
            if(!request.race.onTrack(id)) continue;
            auto p=point(request.race.opponents[id-1].position);
            ui.circle(p,5.9f,ink);
            ui.circle(p,4.3f,driverColor(id));
        }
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
const char* invalidReason(TrialInvalid reason) {
    switch(reason) {
        case TrialInvalid::limits:return "LÍMITES DE PISTA";
        case TrialInvalid::recovery:return "AUTO RECOLOCADO";
        case TrialInvalid::timeout:return "TIEMPO AGOTADO";
        case TrialInvalid::discontinuity:return "RECORRIDO INTERRUMPIDO";
        case TrialInvalid::incomplete:return "VUELTA INCOMPLETA";
        case TrialInvalid::none:return "VUELTA ANULADA";
    }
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
    float reason=aborted?21.f:0.f;
    float height=live?166.f:(t.best>0?92.f:66.f)+(recording?21:0)+reason;
    ui.rect(x,y,side,height,ink);
    ui.rect(x,y,2.6f,height,aborted?loss:aqua);
    ui.text("CONTRARRELOJ",x+14,y+20,10.9f,aqua,1.17f);
    if(!live) {
        ui.text(aborted?"ANULADA":"SALIDA",x+side-13,y+20,11,aborted?loss:muted,.7f,1);
        if(aborted) ui.text(invalidReason(t.invalid),x+14,y+43,12,loss,.71f);
        if(t.toLine<1000) std::snprintf(temp,sizeof temp,"A %.0f m de la línea",t.toLine);
        else std::snprintf(temp,sizeof temp,"A %.2f km de la línea",t.toLine*.001f);
        ui.text(temp,x+14,y+49+reason,19,ice,-.4f);
        if(t.best>0) {
            ui.text("MEJOR PERSONAL",x+14,y+76+reason,10.4f,muted,.73f);
            ui.text(d.stamp(t.best,true),x+side-13,y+76+reason,15,ice,0,1);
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
    ui.text(failed?"ERROR AL GUARDAR":t.storage==RecordStatus::saving?"GUARDANDO VUELTA":"MEJOR PERSONAL",
            x+14,y+134,10.8f,failed?loss:muted,.64f);
    ui.text(t.best?d.stamp(t.best,true):"-",x+side-13,y+134,14.2f,t.best?aqua:muted,0,1);
    ui.rect(x+14,y+142,side-27,1,V4{1,1,1,.17f});
    ui.text(req.padHints?"Y   FANTASMA":"G   FANTASMA",x+14,y+158,9.6f,muted,.62f);
    ui.text(recording?"PRÓXIMA VUELTA":t.instructor?"INSTRUCTOR":t.rival[0]?t.rival.data():nameOf(t.mode),x+side-13,y+158,9.6f,t.mode==GhostMode::hidden?muted:cyan,.32f,1);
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
            ui.text(t.source(t.mode==GhostMode::best?"RÉCORD":"ANTERIOR"),left+117,top+35,9.2f,cyan,.49f,.5f);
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
    else if(t.justFinished && t.elapsed<4.9) {
        const char* title=failed?"ERROR AL GUARDAR":t.storage==RecordStatus::saving?"GUARDANDO VUELTA":
            t.storage==RecordStatus::saved?(t.improved?"RÉCORD PERSONAL GUARDADO":"VUELTA GUARDADA"):
            t.improved?"MEJOR VUELTA PERSONAL":"VUELTA COMPLETADA";
        // At the line the ghost mirror already occupies the upper middle.
        // Keep the receipt out of the braking zone ahead. If telemetry or
        // timing owns the right column, use a clear slot above the controls.
        bool busy=req.details || (t.corner && t.corner<=track.turns().size());
        float l=busy?.5f*w-.5f*side:w-27-side;
        float top=busy?(rear>0 || showCorner(req)?h-171:25):(req.performance?66:25);
        V4 accent=failed?loss:t.improved?gain:aqua;
        ui.rect(l,top,side,t.reputationAfter?88:62,ink);
        ui.rect(l,top,2.6f,t.reputationAfter?88:62,accent);
        ui.text(title,l+13,top+19,11,accent,.84f);
        ui.text(d.stamp(t.last,true),l+12,top+49,t.last<600?22.4f:19.7f,ice,-.2f,0,1);
        if(t.reward.credits) {
            std::snprintf(temp,sizeof temp,"+%u CR    +%u REP",t.reward.credits,t.reward.reputation);
            ui.text(temp,l+side-12,top+48,13.f,aqua,.14f,1);
        }
        if(t.reputationAfter) {
            Career earned{.reputation=*t.reputationAfter};
            unsigned floor=earned.rankFloor(),next=earned.nextRank();
            bool up=earned.reputation-t.reward.reputation<floor;
            V4 color=up || !next?V4{1.f,.73f,.24f,1.f}:muted;
            std::snprintf(temp,sizeof temp,"%s%s",up?"Ascenso a ":"",earned.rank());
            ui.text(temp,l+13,top+72,std::min(13.f,132.f/ui.measure(temp,1,0)),color,.08f);
            if(next) std::snprintf(temp,sizeof temp,"%u / %u REP",unsigned(earned.reputation),next);
            else std::snprintf(temp,sizeof temp,"%lld REP",static_cast<long long>(earned.reputation));
            ui.text(temp,l+side-12,top+72,std::min(12.5f,94.f/ui.measure(temp,1,0)),muted,.08f,1);
            float filled=next?float(earned.reputation-floor)/(next-floor):1.f;
            ui.rect(l+13,top+79,side-25,2.6f,faint);
            ui.rect(l+13,top+79,(side-25)*filled,2.6f,up || !next?color:aqua);
        }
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
    if(!req.showScale && !req.showRadio && t.hasGhost && t.ghostDistance+3<t.distance && !t.wrongWay && req.camera==Camera::cabin) {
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
    if(t.corner && t.phase==TrialPhase::timed) {
        ui.rect(x+355,y+13,211,35,aqua);
        ui.text(request.padHints?"RB    ENTRENAR CURVA":"INTRO    ENTRENAR CURVA",x+460,y+35,12.7f,black,.29f,.5f,1);
    }
    ui.rect(x+25,y+59,866,1,faint);
    char line[64];
    std::snprintf(line,sizeof line,"VUELTA  %02u",t.lap);
    const bool invalid=t.phase==TrialPhase::invalid;
    ui.text(t.phase==TrialPhase::timed?line:invalid?invalidReason(t.invalid):"ANTES DE LA LÍNEA",
            x+28,y+91,11.4f,invalid?loss:aqua,.87f);
    if(invalid) ui.text("VUELTA ANULADA",x+26,y+134,22,ice,.22f,0,1);
    else ui.text(d.stamp(t.elapsed,true),x+25,y+134,35,ice,-.82f,0,1);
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
    ui.text(t.source(pb?"RÉCORD":"ANTERIOR"),x+209,y+243,10.5f,muted,.6f,1);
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
    ui.text(track.elevated()?"PERFIL DE ALTURA":"AVANCE DE VUELTA",x+28,y+389,10.8f,muted,.73f);
    auto points=track.stations();
    auto height=[&](float v){return track.spa()?5.f+.65f*v:track.mountain()?v*.397f+3.f:5.f;};
    for(int i=0;i<=130;++i) {
        auto& st=points[std::size_t(i)*points.size()/131];
        auto hh=height(st.height);
        auto tone=t.phase==TrialPhase::timed && st.distance<=t.distance?aqua:faint;
        ui.rect(x+28+i*1.98f,y+484-hh,1.995f,hh,tone);
    }
    if(t.phase==TrialPhase::timed) {
        auto xx=x+28+259.f*t.distance/track.length();
        ui.rect(xx,y+403,2,84,orange);
    }
    ui.text("0 m",x+28,y+505,10.9f,muted,.1f);
    ui.text(track.spa()?"7.004 m":track.mountain()?"6.213 m":"1.802 m",x+287,y+505,10.9f,muted,.1f,1);
    unsigned selected=request.selectedTurn?request.selectedTurn:t.corner;
    if(selected && selected<=turns.size()) {
        const float apex=turns[selected-1].apex;
        float xx=x+28+259.f*apex/track.length();
        float yy=y+484-height(track.at(apex).height);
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
    title(t.source(t.completed?"RÉC. PREV.":"MEJOR V."),463); title("DIF. (s)",551);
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
        ui.text(t.instructor?"REF.   GUÍA":t.rival[0]?"REF.   RIVAL":pb?"REF.   RÉCORD":"REF.   ANTERIOR",left,y+531,10.5f,cyan,.43f);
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

void traces(Painter& ui,const TurnTrace& data,const TrialView& trial,float w,bool pad,bool phoneView) {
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
    if(compare) ui.text(trial.source(trial.mode==GhostMode::best?"RÉCORD":"ANTERIOR"),right,top+21,10.3f,cyan,.49f,1);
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
    if(!phoneView) ui.text(pad?"X   OCULTAR GRÁFICOS":"T   OCULTAR GRÁFICOS",left,top+334,10.4f,aqua,.43f);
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
void traceMap(Painter& ui,const Track& track,const TurnTrace& trace,V2 origin,bool compare,
              float carDistance,std::optional<float> targetDistance,const TurnTrace::Split* zone=nullptr) {
    using Point=CornerPlan::Point;
    const CornerPlan map(track,trace,compare);
    for(unsigned i=1;i<map.count;++i) {
        auto& a=map.samples[i-1];
        auto& b=map.samples[i];
        V4 color{.25f,.294f,.33f,1};
        if(zone && i>zone->first && i<=zone->last)
            color=simd_mix(color,difference(zone->change),.46f);
        ui.quad(origin+a.left,origin+a.right,origin+b.right,origin+b.left,color);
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
    if(compare && targetDistance) marker(*targetDistance,&Point::reference,cyan,4.4f);
    marker(carDistance,&Point::own,ice,2.93f);
}
void drivingLines(Painter& ui,const Track& track,const TurnTrace& trace,const TrialView& t) {
    const bool compare=t.reference>0;
    const float x=reviewLeft-294,y=compare?347:173;
    const auto origin=V2{x+20,y+32};
    ui.rect(x,y,294,compare?211:191,ink);
    ui.text("TRAZADAS",x+14,y+21,10.7f,ice,.67f);
    char text[48];
    std::snprintf(text,sizeof text,"%.0f m",trace.length);
    ui.text(text,x+280,y+21,10.5f,muted,.35f,1);
    ui.rect(x+14,y+27,266,97,V4{.67f,.78f,.88f,.058f});
    traceMap(ui,track,trace,origin,compare,t.distance,t.hasGhost?std::optional{t.ghostDistance}:std::nullopt);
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
        speeds(y+195,t.source(t.mode==GhostMode::best?"RÉCORD":"ANTERIOR"),cyan,trace.reference,trace.referenceApexKmh);
}
void coach(Painter& ui,const Advice& note,float width) {
    if(note.own.duration<=0 || width<884) return;
    char headline[128],action[144],detail[148];
    const float w=std::min(450.f,width-570),x=.5f*(width+84-w),y=25;
    auto tone=note.compared?difference(note.delta):aqua;
    if(note.compared) {
        double total=shownGap(note.own.duration,note.reference.duration);
        std::snprintf(headline,sizeof headline,"ENTRENADOR    /    %+.3f s",total);
        std::snprintf(detail,sizeof detail,"Entrada  %+.3f s      Salida  %+.3f s",note.entryDelta,shownGap(total,note.entryDelta));
    } else {
        std::snprintf(headline,sizeof headline,"ENTRENADOR    /    PRIMERA REFERENCIA");
        std::snprintf(detail,sizeof detail,"Vértice  %.0f km/h      Salida  %.0f km/h",note.own.apexKmh,note.own.exitKmh);
    }
    switch(note.cue) {
        case Cue::brakeEarlier:case Cue::brakeLater:
            std::snprintf(action,sizeof action,"Prueba a frenar %.0f m %s",note.adjustment,
                          note.cue==Cue::brakeEarlier?"antes":"más tarde");
            break;
        case Cue::adjustLine:
            std::snprintf(action,sizeof action,"Vértice  /  %.1f m a la %s",std::abs(note.adjustment),note.adjustment>0?"derecha":"izquierda");
            break;
        case Cue::release:
            std::snprintf(action,sizeof action,"Soltar antes el freno    /    %.0f km/h en el vértice",note.reference.apexKmh);
            break;
        case Cue::accelerate:
            std::snprintf(action,sizeof action,"Prueba a dar gas %.0f m antes",note.adjustment);
            break;
        case Cue::repeat:std::snprintf(action,sizeof action,"Conserva esta trazada");break;
        case Cue::exit:
            std::snprintf(action,sizeof action,"Abre la salida para enderezar antes");break;
        default:
            if(note.own.brakeBefore>=0) std::snprintf(action,sizeof action,"Frenaste a %.0f m del vértice",note.own.brakeBefore);
            else std::snprintf(action,sizeof action,"Traza un arco progresivo hasta la salida");
    }
    ui.rect(x,y,w,90,ink);
    ui.rect(x,y,w,2,tone);
    auto label=[&](const char* text,float top,float size,V4 color,float spacing) {
        float fit=std::min(1.f,(w-28)/std::max(1.f,ui.measure(text,size,spacing)));
        ui.text(text,x+14,y+top,size*fit,color,spacing*fit);
    };
    label(headline,23,11.8f,tone,.94f);
    label(action,50,17.f,ice,.06f);
    label(detail,74,13.5f,muted,.18f);
}
void drivingAdvice(char (&line)[88],const Advice& advice) {
    switch(advice.cue) {
            case Cue::brakeEarlier:case Cue::brakeLater:
                std::snprintf(line,sizeof line,"Frena %.0f m %s",advice.adjustment,
                              advice.cue==Cue::brakeLater?"más tarde":"antes");break;
            case Cue::adjustLine:
                std::snprintf(line,sizeof line,"Vértice %.1f m a la %s",std::abs(advice.adjustment),
                              advice.adjustment>0?"derecha":"izquierda");break;
            case Cue::accelerate:
                std::snprintf(line,sizeof line,"Acelera %.0f m antes",advice.adjustment);break;
            case Cue::release:std::snprintf(line,sizeof line,"Suelta antes el freno");break;
            case Cue::repeat:std::snprintf(line,sizeof line,"Buena trazada");break;
            default:std::snprintf(line,sizeof line,"Abre la salida de curva");
        }
}
#include "RehearsalHud.hpp"
bool teamMessage(Painter& ui,const Request& r,float cx,float bottom,float scale=1) {
    auto& note=r.radio;
    if(!r.teamRadio || !note.visible() || r.paused || r.tv.active || !r.race.active() || r.race.wrongWay) return false;
    char buf[88];
    auto& pit=r.race.entries[0];
    const char* text=nullptr;
    switch(note.call) {
        case Call::left:text="Rival a la izquierda";break;
        case Call::right:text="Rival a la derecha";break;
        case Call::between:text="Rivales a ambos lados";break;
        case Call::clear:text="Laterales libres";break;
        case Call::caution:text="Amarilla local    /    80 km/h";break;
        case Call::green:text="Pista libre";break;
        case Call::box:
            std::snprintf(buf,sizeof buf,"A boxes esta vuelta    /    %s",compoundName(pit.fitting));
            text=buf;break;
        case Call::flat:text="Pinchazo    /    Revisa los neumáticos";break;
        case Call::wear:
            std::snprintf(buf,sizeof buf,"Desgaste del %.0f%%    /    Revisa la parada",r.pose.worstWear()*100);
            text=buf;break;
        case Call::save:text=spec(r.car).electric()?"Ahorra batería hasta la meta":"Ahorra combustible hasta la meta";break;
        case Call::energy:
            std::snprintf(buf,sizeof buf,"Autonomía %.1f km    /    Adelanta la parada",r.race.range.metres*.001f);
            text=buf;break;
        case Call::wet:text="Más agua en pista en 35 s";break;
        case Call::drying:text="Pista más seca en 35 s";break;
        case Call::finalLap:
            std::snprintf(buf,sizeof buf,"Última vuelta    /    Posición %u",r.race.position);
            text=buf;break;
        case Call::penalty:
            std::snprintf(buf,sizeof buf,"Penalización total    /    +%.1f s",pit.penalty);
            text=buf;break;
        case Call::release:text="Salida de boxes    /    Tienes el control";break;
        default:return false;
    }
    float fade=saturate((note.duration()-note.age)*5.5f);
    V4 tint=note.urgent()?V4{1,.78f,.18f,1}:note.side()?orange:aqua;
    tint.w=fade;
    float font=std::min(17.f,17.f*316.f/std::max(1.f,ui.measure(text,17.f,0)));
    float w=std::max(276.f,ui.measure(text,font,0)+85.f);
    float left=cx-scale*w*.5f,y=bottom-scale*23;
    ui.rect(left,y-23*scale,w*scale,46*scale,{.025f,.047f,.068f,.94f*fade});
    ui.rect(left+(note.pan()>0?w-4:0)*scale,y-23*scale,4*scale,46*scale,tint);
    if(note.call==Call::between) ui.rect(left+(w-4)*scale,y-23*scale,4*scale,46*scale,tint);
    for(int i=-2;i<=2;++i) {
        float h=(2+(3-std::abs(i))*(2.6f+1.7f*std::sin(note.age*23+i*2)))*scale;
        ui.rect(left+(28+4*i)*scale,y-h,2.2f*scale,2*h,tint);
    }
    ui.text(text,left+(w+33)*.5f*scale,y+5.6f*scale,font*scale,V4{ice.x,ice.y,ice.z,fade},0,.5f);
    return true;
}
void training(Painter& ui,const Request& req,float w,float h) {
    const auto& session=req.session;
    const auto& lap=req.trial;
    if(!session.timed() || req.paused || req.details || w<860.f) return;
    if(session.event.againstClock()) {
        const auto goal=objective(session.event);
        Display clock;
        const float top=279;
        bool finished=lap.justFinished && lap.elapsed<12;
        auto medal=goal.grade(lap.last);
        bool success=finished && medal!=Medal::none;
        ui.rect(27,top,256,56,ink);
        ui.rect(27,top,3,56,finished?(success?gain:loss):aqua);
        bool first=success && lap.reward.credits>lapReward().credits;
        char earned[64];
        if(first && session.event.kind==EventKind::school)
            std::snprintf(earned,sizeof earned,"LICENCIA %c    /    +%u CR",'C'-int(session.event.round),goal.bonus);
        else if(first) std::snprintf(earned,sizeof earned,"OBJETIVO    /    +%u CR",goal.bonus);
        else if(success) std::snprintf(earned,sizeof earned,"OBJETIVO LOGRADO");
        ui.text(success?earned:finished?"VUELVE A INTENTARLO":goal.title,
                41,top+20,13.5f,success?gain:ice,.1f);
        ui.text(success?medalName(medal):"OBJETIVO",41,top+43,11.2f,success?ice:muted,.68f);
        ui.text(clock.stamp(success?lap.last:goal.target,true),269,top+43,16.4f,aqua,.12f,1);
        if((req.time<15.f || lap.phase==TrialPhase::approach) && !lap.brakeTurn && !req.showScale && !req.showRadio) {
            float length=std::min(540.f,w-580.f);
            float size=std::min(15.f,15.f*(length-22.f)/ui.measure(goal.tip,15.f));
            ui.rect((w-length)*.5f,h-69,length,42,ink);
            ui.text(goal.tip,w*.5f,h-43,size,ice,0,.5f);
        }
    }
    if(lap.brakeTurn && !lap.wrongWay && lap.phase==TrialPhase::timed && !req.showScale && !req.showRadio) {
        char text[96];
        bool now=lap.brakeIn<std::max(4.f,req.pose.speed*.13f);
        std::snprintf(text,sizeof text,"C%02u    /    FRENADA A %.0f m",lap.brakeTurn,lap.brakeIn);
        float x=w*.5f-133;
        ui.rect(x,h-71,266,44,ink);
        ui.rect(x,h-30,266*saturate(1-lap.brakeIn/145.f),3,now?orange:aqua);
        ui.text(now?"FRENA":text,w*.5f,h-44,16.4f,now?orange:ice,.45f,.5f,1);
    } else if(lap.debrief.compared && !req.showScale && !req.showRadio && (!session.event.againstClock() || req.time>=15.f)) {
        const auto& advice=lap.debrief;
        char line[88];
        drivingAdvice(line,advice);
        auto tone=difference(advice.delta);
        char gap[48];
        std::snprintf(gap,sizeof gap,"C%02u    %+.3f s",lap.corner,advice.delta);
        ui.rect(w*.5f-195,h-71,390,44,ink);
        ui.rect(w*.5f-195,h-71,3,44,tone);
        ui.text(gap,w*.5f-178,h-44,14.5f,tone,.22f);
        ui.text(line,w*.5f+177,h-44,15.5f,ice,.1f,1);
    }
}
void replayHUD(Painter& ui,const Track& track,const Request& r,float w,float h) {
    auto& c=r.clip;
    auto& t=r.trial;
    auto name=track.turns()[c.turn-1].name;
    coach(ui,c.advice,w);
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
        ui.text(t.source(t.mode==GhostMode::best?"RÉCORD":"ANTERIOR"),x+14,y+106,10.7f,cyan,.48f);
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
        traces(ui,*c.trace,t,w,r.padHints,bool(r.touch.screen));
        if(c.comparison) timeTrace(ui,*c.trace,t);
        drivingLines(ui,track,*c.trace,t);
    } else if(!r.touch.screen) {
        float y0=y+(c.comparison?122.f:63.f);
        ui.rect(w-226,y0,199,30,ink);
        ui.text(r.padHints?"X    GRÁFICOS POR DISTANCIA":"T    GRÁFICOS POR DISTANCIA",w-40,y0+19,10.4f,aqua,.37f,1);
    }
    float center=w*.5f;
    ui.rect(center-356,h-reviewBottom,712,r.touch.screen?49:85,ink);
    std::snprintf(temp,sizeof temp,"%s   %05.2f s",c.still?"PAUSA":"TIEMPO",c.position);
    ui.text(temp,center-340,h-86,12,ice,.32f);
    std::snprintf(temp,sizeof temp,"%3.0f KM/H   /   %c",r.pose.kmh(),
                  r.pose.gear<0?'R':!r.pose.gear?'N':spec(r.car).electric()?'D':char('0'+r.pose.gear));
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
    if(r.touch.screen) return;
    bool pad=r.padHints;
    ui.text(pad?(c.still?"A   REPRODUCIR":"A   PAUSA"):(c.still?"ESPACIO   REPRODUCIR":"ESPACIO   PAUSA"),center-339,h-42,11.2f,aqua,.22f);
    ui.text(pad?"IZQ / DER   BUSCAR":"A / D   BUSCAR",center-189,h-42,11.2f,ice,.22f);
    ui.text(pad?"CRUCETA   CURVA":"W / S   CURVA",center-80,h-42,11.2f,ice,.22f);
    ui.text(pad?"RB   CÁMARA":"C   CÁMARA",center+27,h-42,11.2f,ice,.22f);
    ui.text(pad?"B   TIEMPOS":"F   TIEMPOS",center+118,h-42,11.2f,ice,.22f);
    ui.text(pad?"MENÚ   SEGUIR":"P   CONTINUAR",center+339,h-42,11.2f,orange,.22f,1);
}
// Controls are laid out in UIKit points. These same hit boxes feed touch
// routing in the scene controller, independently of the 3D render scale.
void phoneHUD(Painter& ui,const Request& r,const Track& circuit,const Metrics& metrics) {
    using enum phone::Action;
    const auto& s=r.touch;
    const auto& scr=s.screen;
    const auto& t=r.trial;
    phone::Page page=r.clip.turn?phone::Page::replay:r.sheet?phone::Page::times:
                     r.paused?phone::Page::pause:phone::Page::drive;
    phone::Layout l(scr,page,r.mobileControls());
    float cx=l.left+.5f*l.w,base=l.top+l.h;
    char buf[96];
    Display clock;
    auto panel=[&](phone::Box b,V4 fill,V4 stripe) {
        ui.rect(b.x,b.y,b.w,b.h,fill);
        ui.rect(b.x,b.y,b.w,1.5f,stripe);
    };
    auto title=[&](phone::Box b,const char* text,V4 color=ice,float size=11.f) {
        ui.text(text,b.x+.5f*b.w,b.y+(b.h+size*.75f)*.5f,size,color,.1f,.5f);
    };
    if(page==phone::Page::drive) {
        if(r.race.active()) mobileRaceHud(ui,r,l);
        else if(!r.lesson.turn) {
            auto lap=l.box(times),corner=l.box(replay);
            panel(lap,ink,aqua);
            if(t.phase==TrialPhase::timed) {
                std::snprintf(buf,sizeof buf,"V%02u  /  S%u     TIEMPOS",t.lap,t.sector+1);
                ui.text(buf,lap.x+9,lap.y+15,9.8f,aqua,.47f);
                ui.text(clock.stamp(t.elapsed,true),lap.x+8,lap.y+39,19,ice,-.25f,0,1);
                if(t.reference) ui.text(clock.change(t.delta),lap.x+lap.w-7,lap.y+38,12,difference(t.delta),0,1);
            } else {
                ui.text(circuit.name(),lap.x+9,lap.y+21,circuit.spa()?12.7f:14,ice,.2f);
                ui.text(t.phase==TrialPhase::practice?"PRÁCTICA":t.phase==TrialPhase::invalid?
                        "VUELTA ANULADA":"CONTRARRELOJ",lap.x+9,lap.y+39,10,aqua,.55f);
            }
            panel(corner,ink,orange);
            if(t.corner) {
                std::snprintf(buf,sizeof buf,"C%02u    /    REPETIR",t.corner);
                ui.text(buf,corner.x+9,corner.y+15,10,orange,.4f);
                ui.text(clock.stamp(t.cornerTime),corner.x+8,corner.y+39,19,ice,0,0,1);
                double ref=t.mode==GhostMode::best?t.bestCorners[t.corner-1]:t.lastCorners[t.corner-1];
                if(ref) ui.text(clock.change(t.cornerDelta),corner.x+corner.w-8,corner.y+38,13,
                                difference(t.cornerDelta),0,1);
            } else {
                ui.text(spec(r.car).title,corner.x+9,corner.y+21,14,ice,.7f);
                ui.text(t.phase==TrialPhase::practice?"REPETICIÓN TV":t.best?"RÉCORD":"SESIÓN LOCAL",
                        corner.x+9,corner.y+39,10,t.phase==TrialPhase::practice?aqua:muted,.35f);
                if(t.best) ui.text(clock.stamp(t.best,true),corner.x+corner.w-8,corner.y+39,11,aqua,0,1);
            }
            if(r.session.event.againstClock()) {
                const auto goal=objective(r.session.event);
                bool finished=t.justFinished && t.elapsed<12;
                auto medal=goal.grade(t.last);
                bool success=finished && medal!=Medal::none;
                const char* status=finished?(success?medalName(medal):"REINTENTA"):"OBJETIVO";
                ui.rect(lap.x,lap.y+54,lap.w,24,ink);
                ui.text(status,lap.x+8,lap.y+70,10,finished && !success?orange:aqua,.36f);
                ui.text(clock.stamp(success?t.last:goal.target,true),lap.x+lap.w-8,lap.y+70,11.5f,ice,0,1);
            }
            if(showCorner(r)) {
                float width=std::min(160.f,l.w*.21f);
                float x=corner.x+corner.w-width,y=corner.y+54;
                ui.replay(x,y,width,width*.5f,1);
                ui.rect(x,y+width*.5f,width,1.5f,aqua);
            }
        }
        if(float alpha=rearOverlay(r);alpha>0) {
            float span=r.race.active()?alpha*alpha*(3-2*alpha):1.f;
            ui.rear(cx-85*span,l.top+49,170*span,49*span,r.race.active()?1.f:alpha);
        }
        auto cam=l.box(camera),p=l.box(pause),cal=l.box(center);
        for(auto b:{cam,p,cal}) panel(b,black,faint);
        title(cal,"CENTRO",s.motion?aqua:muted,10);
        for(int i:{-1,1}) ui.rect(p.x+p.w*.5f+4*i-1.7f,p.y+15,3.4f,15,ice);
        ui.rect(cam.x+14,cam.y+17,21,13,ice);
        ui.rect(cam.x+20,cam.y+14,9,5,ice);
        ui.circle({cam.x+24.5f,cam.y+23},5,ink);
        ui.circle({cam.x+24.5f,cam.y+23},2.8f,aqua);
        for(auto k:{brake,throttle}) {
            auto b=l.box(k);
            float amount=k==brake?s.brake:s.throttle;
            V4 color=k==brake?orange:aqua;
            panel(b,V4{.01f,.025f,.048f,.62f},color);
            float fill=amount*(b.h-6);
            ui.rect(b.x+3,b.y+b.h-3-fill,b.w-6,fill,{color.x,color.y,color.z,.55f});
            for(int i=1;i<5;++i) ui.rect(b.x+6,b.y+i*b.h/5,7,1.4f,faint);
            title(b,k==brake?"FRENO":"GAS",ice,14);
            std::snprintf(buf,sizeof buf,"%d%%",int(std::lround(amount*100)));
            ui.text(buf,b.x+b.w*.5f,b.y+b.h-11,11,color,.2f,.5f);
        }
        for(auto k:{reverse,handbrake}) {
            auto b=l.box(k);
            panel(b,black,faint);
            title(b,k==reverse?"R":"MANO",ice,k==reverse?16:10);
        }
        if(l.box(upshift).w) {
            bool red=r.pose.rpm>spec(r.car).shiftRPM;
            for(auto k:{upshift,downshift}) {
                auto b=l.box(k);
                bool up=k==upshift,held=up?s.shift>0:s.shift<0;
                panel(b,held?aqua:black,up && red?orange:aqua);
                title(b,up?"+":"-",held?ink:up && red?orange:ice,23);
            }
            if(auto b=l.box(clutch);b.w) {
                panel(b,black,s.clutch>=.72f?aqua:muted);
                float fill=s.clutch*(b.h-6);
                ui.rect(b.x+3,b.y+b.h-3-fill,b.w-6,fill,{.04f,.6f,.56f,.67f});
                ui.rect(b.x+5,b.y+b.h-.72f*b.h*.82f,b.w-10,1,aqua);
                title(b,"EMB.",ice,10.6f);
                std::snprintf(buf,sizeof buf,"%.0f%%",s.clutch*100);
                ui.text(buf,b.x+b.w*.5f,b.y+b.h-10,10,aqua,.2f,.5f);
            }
        }
        auto rail=l.box(steer);
        panel(rail,ink,faint);
        float extent=rail.w*.5f-12;
        ui.rect(cx-extent,base-14,extent*2,2,faint);
        ui.rect(cx-1,base-18,2,10,muted);
        ui.circle({cx+extent*s.steer,base-13},5,aqua);
        float y=rail.y;
        ui.rect(rail.x,y,rail.w*saturate(r.pose.rpm/spec(r.car).redline),2.4f,orange);
        std::snprintf(buf,sizeof buf,"%03d",int(std::lround(r.pose.kmh())));
        ui.text(buf,cx-22,y+23,21,ice,-.25f,1,1);
        ui.text("KM/H",cx-16,y+22,10,muted,.15f);
        std::snprintf(buf,sizeof buf,"%c",r.pose.gear<0?'R':!r.pose.gear?'N':spec(r.car).electric()?'D':char('0'+r.pose.gear));
        ui.text(buf,cx+48,y+23,19,aqua,0,.5f,1);
        if(!s.motion && !s.manual) {
            ui.rect(cx-86,y-23,172,20,ink);
            ui.text("DESLIZA PARA GIRAR",cx,y-9,10,ice,.5f,.5f);
            y-=23;
        }
        if(teamMessage(ui,r,cx,y-3,.60f)) y-=31;
        if(r.lesson.turn) {
            phoneDrill(ui,r,l,y);
            y-=30;
        } else if(t.storage==RecordStatus::failed || (t.last && t.elapsed<4.9 && !t.wrongWay)) {
            bool error=t.storage==RecordStatus::failed;
            const char* note=error?"ERROR AL GUARDAR":t.storage==RecordStatus::saving?"GUARDANDO":
                t.storage==RecordStatus::saved?(t.improved?"RÉCORD GUARDADO":"VUELTA GUARDADA"):"VUELTA";
            std::snprintf(buf,sizeof buf,"%s    %s",note,t.last?clock.stamp(t.last,true):"");
            ui.rect(cx-117,y-28,234,24,ink);
            ui.text(buf,cx,y-12,11.5f,error?hud::loss:aqua,.2f,.5f);
            y-=28;
        }
        else if(t.brakeTurn && t.phase==TrialPhase::timed && !t.wrongWay) {
            bool now=t.brakeIn<std::max(4.f,r.pose.speed*.13f);
            std::snprintf(buf,sizeof buf,"C%02u   /   FRENA EN %.0f m",t.brakeTurn,t.brakeIn);
            ui.rect(cx-98,y-29,196,25,ink);
            ui.rect(cx-98,y-6,196*saturate(1-t.brakeIn/145.f),2,now?orange:aqua);
            ui.text(now?"FRENA":buf,cx,y-13,11.7f,now?orange:ice,.23f,.5f);
            y-=29;
        } else if(t.debrief.compared && !t.wrongWay) {
            char note[88]{};
            drivingAdvice(note,t.debrief);
            std::snprintf(buf,sizeof buf,"%+.3f s    /    %s",t.debrief.delta,note);
            ui.rect(cx-128,y-27,256,23,ink);
            ui.text(buf,cx,y-12,std::min(11.f,245.f/ui.measure(buf,1,0)),ice,.02f,.5f);
            y-=27;
        }
        if(s.stats || s.limited || t.wrongWay || r.race.wrongWay || r.audioUnavailable) {
            float fps=r.displayed?r.displayed->fps:0;
            std::snprintf(buf,sizeof buf,"%.0f FPS   /   GPU %.1f ms   /   %.0f%%",fps,metrics.latest.gpuMs,r.scale*100);
            ui.rect(cx-107,y-23,214,20,ink);
            ui.text(t.wrongWay || r.race.wrongWay?"SENTIDO CONTRARIO":s.limited?"TEMPERATURA   /   30 FPS MÁX.":
                    r.audioUnavailable?"SIN AUDIO":buf,cx,y-9,10,ice,.25f,.5f);
        }
        return;
    }
    if(page==phone::Page::pause) {
        ui.rect(0,0,scr.width,scr.height,V4{.009f,.014f,.029f,.78f});
        float start=l.box(phone::Action::track).x;
        float rowTop=l.box(phone::Action::track).y;
        emblem(ui,start,rowTop-33,19,orange);
        ui.text("PAUSA",start+40,rowTop-16,20,ice,.6f);
        ui.text(circuit.name(),cx+std::min(l.w,620.f)*.5f,rowTop-17,14,aqua,.6f,1);
        auto tile=[&](phone::Action k,const char* label,const char* value,V4 accent=muted) {
            auto b=l.box(k);
            panel(b,V4{.064f,.105f,.154f,.91f},faint);
            ui.text(label,b.x+10,b.y+b.h*.36f,9,accent,.52f);
            ui.text(value,b.x+10,b.y+b.h*.77f,13,ice,.07f);
        };
        tile(phone::Action::track,"PISTA",circuitInfo(r.selected).title,aqua);
        tile(light,"LUZ",lightName(r.selectedLight),aqua);
        tile(mode,"SESIÓN",r.session.title(),aqua);
        if(r.session.racing()) tile(ghost,"DIFICULTAD",r.session.difficulty());
        else tile(ghost,"FANTASMA",r.ghostMode==GhostMode::hidden?"Oculto":r.ghostMode==GhostMode::previous?"Vuelta anterior":"Mejor personal");
        tile(quality,"RESOLUCIÓN",s.limited?"55%  /  Temperatura":s.quality==0?"55%  /  Ahorro":s.quality==1?"67%  /  Normal":s.quality==2?"80%  /  Alta":"Auto  /  60 FPS");
        if(r.session.racing()) {
            std::snprintf(buf,sizeof buf,"%u %s",r.session.laps,r.session.laps==1?"vuelta":"vueltas");
            tile(inset,"DISTANCIA",buf,aqua);
        } else tile(inset,"REPETICIÓN AL SALIR",r.autoReplay?"Activada":"Desactivada");
        tile(mute,"SONIDO",r.audioUnavailable?"No disponible":r.muted?"Silenciado":"Activado");
        tile(stats,"RENDIMIENTO",s.stats?"Visible":"Oculto");
        tile(reset,"VOLVER A PISTA",r.race.active()?"Recolocar auto":"Anular vuelta",orange);
        tile(times,"ANÁLISIS",t.phase==TrialPhase::practice || r.race.active()?"Repetición TV":"Ver tiempos");
        tile(center,"VOLANTE",s.motion?"Centrar ahora":"Control táctil");
        constexpr const char* lenses[]{"Persecución","Cabina","Tres cuartos","Capó","Frontal","Pista"};
        tile(camera,"CÁMARA",lenses[unsigned(r.camera)]);
        for(auto k:{confirm,pause}) {
            auto b=l.box(k);
            panel(b,k==pause?aqua:ink,aqua);
            title(b,k==pause?"CONTINUAR":"GARAJE",k==pause?V4{.013f,.043f,.055f,1}:ice,13);
        }
        return;
    }
    float available=l.h-51;
    if(page==phone::Page::times) {
        // A moving window keeps the selected turn and nearby splits readable.
        ui.rect(0,0,scr.width,scr.height,V4{.007f,.014f,.025f,.8f});
        float x=l.left,y=l.top,sidebar=std::min(l.w*.36f,268.f);
        float table=x+sidebar+6,right=x+l.w,width=right-table;
        panel({x,y,sidebar,available},ink,aqua);
        panel({table,y,width,available},ink,faint);
        std::snprintf(buf,sizeof buf,"VUELTA %02u    /    %s",t.lap,t.completed?"RESULTADO":"EN CURSO");
        ui.text(buf,x+12,y+23,11,aqua,.39f);
        ui.text(clock.stamp(t.elapsed,true),x+10,y+54,24,ice,0,0,1);
        auto gap=[&](float px,float py,double delta) {
            ui.text(clock.change(delta),px,py,12.5f,difference(delta),0,1);
        };
        if(t.reference) gap(x+sidebar-10,y+52,t.completed?shownGap(t.elapsed,t.reference):t.delta);
        ui.text("SECTOR",x+11,y+79,10,muted,.24f);
        ui.text("DIF. (s)",x+sidebar-10,y+79,10,muted,.2f,1);
        bool best=t.mode==GhostMode::best;
        SectorClock now(t.sectorTimes),then(best?t.bestTimes:t.lastTimes);
        for(unsigned i=0;i<3;++i) {
            float row=y+105+26*i;
            bool running=t.phase==TrialPhase::timed && !t.completed && t.sector==i;
            double value=running?now.running(i,t.elapsed):now[i],ref=then[i];
            std::snprintf(buf,sizeof buf,"S%u",i+1);
            ui.text(buf,x+11,row,12,muted);
            ui.text(value?clock.stamp(value,true):"-",x+46,row,13,running?cyan:ice,0);
            if(!running && value && ref) gap(x+sidebar-10,row,shownGap(value,ref));
        }
        ui.rect(x+11,y+170,sidebar-22,1,faint);
        ui.text("RÉCORD",x+11,y+191,11,aqua,.35f);
        ui.text(t.best?clock.stamp(t.best,true):"-",x+sidebar-10,y+191,13,aqua,0,1);
        ui.text(circuit.name(),x+11,y+available-13,11,muted,.52f);
        auto turns=circuit.turns();
        unsigned selected=r.selectedTurn?r.selectedTurn:t.corner;
        unsigned total=unsigned(turns.size());
        unsigned count=std::min(total,available>260?8u:6u);
        unsigned first=std::min(selected>count/2?selected-count/2-1:0u,total-count);
        ui.text("CURVA",table+10,y+23,10,muted,.25f);
        ui.text("ACTUAL",right-width*.36f,y+23,10,muted,.1f,1);
        ui.text(best?"RÉCORD":"PREVIA",right-width*.19f,y+23,10,cyan,.1f,1);
        ui.text("DIF. (s)",right-9,y+23,10,muted,.1f,1);
        float height=(available-39)/std::max(1u,count);
        for(unsigned i=0;i<count;++i) {
            unsigned k=first+i;
            bool highlight=k+1==selected;
            float row=y+33+i*height;
            if(highlight) {
                ui.rect(table,row,width,height-1,V4{.14f,.37f,.39f,.42f});
                ui.rect(table,row,2,height-1,aqua);
            }
            row+=height*.5f+4;
            std::snprintf(buf,sizeof buf,"%02u",k+1);
            ui.text(buf,table+9,row,11,highlight?aqua:muted);
            ui.text(turns[k].name,table+33,row,width<405?10.7f:12.4f,highlight?aqua:ice,0);
            double value=t.corners[k],ref=best?t.bestCorners[k]:t.lastCorners[k];
            ui.text(value?clock.stamp(value):"-",right-width*.36f,row,12,ice,0,1);
            ui.text(ref?clock.stamp(ref):"-",right-width*.19f,row,12,cyan,0,1);
            if(value && ref) gap(right-9,row,shownGap(value,ref));
        }
    } else {
        // Reserve a safe-area toolbar beneath the existing replay charts.
        float factor=std::min(available/645.f,l.w/1050.f);
        Painter detail{ui.buffer,ui.atlas,ui.scale*factor};
        replayHUD(detail,circuit,r,l.w/factor,available/factor);
        for(unsigned i=0;i<detail.count;++i) ui.buffer[i].position+=V2{l.left,l.top}*ui.scale;
        ui.count=detail.count;
    }
    for(unsigned i=0;i<l.count;++i) {
        auto [k,b]=l.items[i];
        auto label=[&]() {
            switch(k) {
                case previous:return "- CURVA";
                case next:return "+ CURVA";
                case phone::Action::gain:return "GANÉ";
                case phone::Action::loss:return "PERDÍ";
                case switchLap:return "VUELTA";
                case practiceTurn:return t.corner || r.clip.turn?"ENSAYAR":"-";
                case ghost:return "REF.";
                case play:return !r.clip.turn?"REPETIR":r.clip.still?"SEGUIR":"PAUSA";
                case pause:return "PISTA";
                case back:return "<<";
                case forward:return ">>";
                case camera:return "CÁMARA";
                case charts:return "DATOS";
                case times:return "TIEMPOS";
                default:return "";
            }
        };
        panel(b,ink,k==pause?orange:k==play?aqua:faint);
        title(b,label(),k==pause?orange:k==play?aqua:ice,b.w<76?9.2f:10.7f);
    }
}

void scaleLabel(Painter& ui,const Request& r,float x,float y) {
    char line[96];
    const char* method=r.adaptive?"AUTO 60":r.scale==1?"NATIVA":(r.preferMSL || !r.useFX)?"MSL":"AUTO";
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
    char driver[75];
    std::snprintf(driver,sizeof driver,"%s%s%s",r.driver.data(),r.driver[0]?"   /   ":"",spec(r.car).title);
    ui.text(driver,x+697,y+45,std::min(11.f,192.f/ui.measure(driver,1,0)),muted,0,1);
    ui.rect(x+26,y+68,671,1,faint);
    ui.text("NUEVA SESIÓN",x+28,y+98,11,aqua,1.07f);
    bool pad=r.padHints;
    ui.text(pad?"IZQ / DER   PISTA":"TAB   CAMBIAR PISTA",x+355,y+98,10.8f,muted,.56f,1);
    auto info=circuitInfo(r.selected);
    ui.rect(x+27,y+112,331,77,V4{.16f,.23f,.32f,.41f});
    ui.rect(x+27,y+112,3.4f,77,aqua);
    ui.text(info.title,x+43,y+145,24.6f,ice,-.28f);
    ui.text(r.selected==Circuit::panorama?"BATHURST    /    6,213 KM    /    23 CURVAS":
            r.selected==Circuit::spa?"BÉLGICA    /    7,004 KM    /    19 CURVAS":"COSTA    /    1,802 KM    /    8 CURVAS",
            x+44,y+172,10.6f,muted,.42f);
    auto item=[&](float top,const char* key,const char* value,V4 tone) {
        ui.text(key,x+28,y+top,11.7f,muted,.41f);
        ui.text(value,x+354,y+top,13,tone,.19f,1);
    };
    item(211,pad?"LB   MODALIDAD":"L   MODALIDAD",r.session.title(),ice);
    if(r.session.racing()) item(234,pad?"Y   DIFICULTAD":"G   DIFICULTAD",r.session.difficulty(),cyan);
    else item(234,pad?"Y   FANTASMA":"G   FANTASMA",r.session.timed()?r.trial.source(nameOf(r.ghostMode)):"-",r.session.timed()?cyan:muted);
    item(257,pad?"RB   LUZ":"K   LUZ",lightName(r.selectedLight),ice);
    if(r.session.racing()) {
        char length[42];
        std::snprintf(length,sizeof length,"%u %s",r.session.laps,r.session.laps==1?"vuelta":"vueltas");
        item(280,pad?"X   DISTANCIA":"I   DISTANCIA",length,aqua);
    }
    if(r.trial.best && track.id()==r.selected && r.session.timed()) {
        Display d;
        item(280,"MEJOR VUELTA",d.stamp(r.trial.best,true),aqua);
    }
    ui.rect(x+27,y+301,331,43,V4{.16f,.23f,.32f,.44f});
    ui.text(pad?"A   INICIAR NUEVA SESIÓN":"ENTER   INICIAR NUEVA SESIÓN",x+192,y+328,13,ice,.58f,.5f);
    if(r.pose.damage.peak()>.008f)
        ui.text("La nueva sesión empieza con el auto reparado.",x+192,y+358,11.2f,aqua,.1f,.5f);
    ui.rect(x+383,y+88,1,255,faint);
    ui.text("CONTROLES",x+410,y+98,11,aqua,1.07f);
    int i=0;
    auto line=[&](const char* key,const char* value){
        ui.text(key,x+410,y+122+i*20,12,muted,.45f);
        ui.text(value,x+697,y+122+i*20,13.1f,ice,.07f,1);++i;
    };
    if(pad) {
        line("RT / LT","Acelerar y frenar");line("STICK IZQ.","Girar");
        line("B / A","Reversa y freno de mano");line("RB / LB","Cámara y mirar atrás");
        line("IZQUIERDA",r.race.active()?"Recolocar auto":"Recolocar y anular vuelta");
        if(r.race.active()) {
            line("ARRIBA","Garaje en pausa");line("ABAJO","Datos de conducción");
            line("MENÚ","Pausa");line("ARRIBA EN PISTA","Repetición TV");
        } else {
            line("ARRIBA / X","Repetir y ver tiempos");
            line("DERECHA",r.autoReplay?"Ocultar miniaturas":"Mostrar miniaturas");
            line("ABAJO","Datos de conducción");line("Y","Cambiar fantasma");
        }
    } else {
        line("W / S","Acelerar y frenar");line("A / D","Girar");
        line("X / ESPACIO","Reversa y freno de mano");line("C / V","Cámara y mirar atrás");
        line("R",r.trial.phase==TrialPhase::timed?"Recolocar y anular vuelta":"Recolocar coche");
        if(r.race.active()) {
            line("B","Volver al garaje");line("E","Repetición TV");
        } else {
            line("E / F","Repetir y ver tiempos");
            line("I",r.autoReplay?"Ocultar miniaturas":"Mostrar miniaturas");
        }
        line("T / H / M","Datos, interfaz y silencio");line("1 / 2 / 3","Escala 67%, 80% y 100%");
        line("0 / 4","Auto 60 FPS / MSL al 80%");
    }
    ui.rect(x+410,y+316,287,38,V4{.16f,.23f,.32f,.44f});
    ui.text(pad?"ABAJO    INSPECCIONAR AUTO":"J    INSPECCIONAR AUTO",x+553,y+340,12.8f,
            r.pose.damage.peak()>.02f?orange:aqua,.54f,.5f);
    ui.rect(x+26,y+365,671,1,faint);
    ui.text(pad?"MENÚ   CONTINUAR":"P   CONTINUAR",x+28,y+400,15.6f,orange,1.f);
    if(r.trial.phase!=TrialPhase::practice) ui.text(pad?"X   TIEMPOS POR CURVA":"F   TIEMPOS POR CURVA",x+369,y+399,12.3f,aqua,.76f,.5f);
    else ui.text(pad?(r.session.racing()?"ARRIBA EN PISTA   TV":"Y   REPETICIÓN TV"):"E   REPETICIÓN TV",x+369,y+399,12.3f,aqua,.76f,.5f);
    if(r.driver[0]) {
        ui.rect(x+523,y+373,175,42,black);
        ui.text(pad?"ARRIBA   GARAJE":"B   GARAJE",x+610,y+399,13.1f,ice,.95f,.5f);
    } else ui.text(track.name(),x+697,y+399,12,muted,.63f,1);
}
void exteriorGauges(Painter& ui,const Request& request,float w,float h) {
    const auto& p=request.pose;
    auto car=request.car;
    bool electric=spec(car).electric();
    float x=w-261,y=h-137;
    ui.quad(V2{x+26,y},V2{w-27,y},V2{w-27,h-27},V2{x,h-27},black);
    char temp[48];
    std::snprintf(temp,sizeof temp,"%d",int(std::lround(p.kmh())));
    ui.text(temp,x+158,y+74,64,ice,-1.7f,1,1);
    ui.text("KM/H",x+155,y+95,11,muted,1.9f,1);
    ui.rect(x+173,y+31,1,58,V4{1,1,1,.28f});
    std::snprintf(temp,sizeof temp,"%c",p.gear<0?'R':!p.gear?'N':electric?'D':char('0'+p.gear));
    ui.text(temp,x+202,y+72,38,electric?aqua:orange,.2f,.5f,1);
    if(electric) std::snprintf(temp,sizeof temp,"%.0f%%",100*p.battery);
    auto mode=request.session.setup.transmission;
    ui.text(electric?temp:mode==Transmission::automatic?"AUTO":mode==Transmission::clutch?"MAN":"SEC",x+202,y+90,10,muted,.75f,.5f);
    for(int i=0;i<28;++i) {
        float start=x+32+i*6.84f;
        V4 color=i<25?aqua:orange;
        if(electric) {
            bool regen=i<7;
            color=regen?gain:aqua;
            float load=regen?-p.powerKW/spec(car).regenKW:p.powerKW/spec(car).peakKW();
            if(load<(regen?(6.5f-i)/7.f:(i-6.5f)/21.f)) color.w=.19f;
        } else if(p.rpm/spec(car).redline<(i+.5f)/28) color.w=.19f;
        ui.quad(V2{start,y+18},V2{start+5,y+18},V2{start+7,y+10},V2{start+2,y+10},color);
    }
    if(electric) std::snprintf(temp,sizeof temp,"%+.0f kW",p.powerKW);
    else std::snprintf(temp,sizeof temp,"%04d RPM",int(p.rpm));
    ui.text(temp,x+18,y+95,11,electric && p.powerKW<-1?gain:muted,.34f);
    ui.rect(x+4,h-29,230,2,V4{1,1,1,.19f});
    ui.rect(x+4,h-29,230*p.throttle,2,aqua);
    ui.rect(x+4,h-32,230*p.brake,3,orange);
}
void drive(Painter& ui,const Request& request,float w,float h) {
    const auto& p=request.pose;
    float base=h-137;
    if(request.camera==Camera::cabin) {
        // Reserve the right-hand clock's sightline for all combinations of
        // heat, damage and assist alerts. Leave a small native-resolution
        // speed repeat for low internal scales and large steering angles.
        bool electric=spec(request.car).electric();
        base=h-73;
        float x=w-243;
        ui.rect(x,base,216,46,black);
        char text[30];
        std::snprintf(text,sizeof text,"%.0f",p.kmh());
        ui.text(text,x+61,base+31,26,ice,-.53f,1,1);
        ui.text("KM/H",x+69,base+29,10.6f,muted,.43f);
        if(electric) std::snprintf(text,sizeof text,"%.0f%%",p.battery*100);
        else std::snprintf(text,sizeof text,"%.0f",p.rpm);
        ui.text(text,x+160,base+23,14.1f,electric?aqua:ice,.21f,1);
        ui.text(electric?"CARGA":"RPM",x+160,base+34,8.2f,muted,.6f,1);
        ui.rect(x+171,base+10,1,25,faint);
        text[0]=p.gear<0?'R':!p.gear?'N':electric?'D':char('0'+p.gear);
        text[1]=0;
        ui.text(text,x+193,base+31,23,electric?aqua:orange,.24f,.5f,1);
        ui.rect(x,base+43,216,3,faint);
        ui.rect(x,base+43,216*p.throttle,3,aqua);
        ui.rect(x,base+40,216*p.brake,3,orange);
    } else exteriorGauges(ui,request,w,h);
    if(!request.clip.duration && !request.touch.screen) {
        char status[72];
        const bool electric=spec(request.car).electric();
        const auto wear=p.worstWear();
        if(!request.race.active() && p.depleted(request.car)) std::snprintf(status,sizeof status,electric?"BATERÍA AGOTADA":"SIN COMBUSTIBLE");
        else if(electric) std::snprintf(status,sizeof status,"%.0f kW    /    GOMA %.0f%%",p.powerKW,(1-wear)*100);
        else std::snprintf(status,sizeof status,"%.1f L    /    GOMA %.0f%%",p.fuelL,(1-wear)*100);
        base-=26;
        ui.rect(w-242,base,215,23,black);
        ui.text(status,w-134,base+15,11,wear>.75f || (electric?p.battery<.12f:p.fuelL<4)?orange:muted,.54f,.5f);
        if(p.clutch>0) ui.rect(w-242,base+21,215*p.clutch,2,aqua);
    }
    const auto& a=request.session.aids;
    if(a.active() || a.line) {
        base-=27;
        float right=w-27;
        auto indicator=[&](const char* title,bool selected,bool engaged,float width) {
            if(!selected) return;
            right-=width;
            ui.rect(right,base,width,23,engaged?orange:black);
            ui.text(title,right+width*.5f,base+15.5f,11.4f,engaged?ink:ice,.44f,.5f);
            right-=3;
        };
        indicator("ABS",a.abs,p.absActive,43);
        indicator("ESC",a.stability,p.stabilityActive,43);
        indicator("TCS",a.traction,p.tractionActive,43);
        indicator("TRAZADA",a.line,false,69);
    }
    auto& damage=p.damage;
    if(damage.peak()>.008f) {
        base-=79;
        auto severity=[](float f){return f>=.7f?loss:f>.13f?orange:f>.008f?V4{1,.79f,.38f,1}:faint;};
        ui.rect(w-243,base,216,75,ink);
        float center=w-204;
        ui.rect(center-13,base+20,26,34,severity(damage.drive));
        ui.rect(center-15,base+11,30,6,severity(damage.front));
        ui.rect(center-15,base+57,30,6,severity(damage.rear));
        ui.rect(center-24,base+31,8,12,severity(damage.left));
        ui.rect(center+16,base+31,8,12,severity(damage.right));
        bool puncture=false;
        for(int i=0;i<4;++i) {
            auto color=severity(damage.tires[i]);
            float sx=center+(i%2?20:-20),sy=base+(i<2?20:54);
            ui.rect(sx-4,sy-8,8,16,color);
            if(damage.punctured(i)) {
                puncture=true;
                ui.line({sx-4,sy+6},{sx+4,sy-6},1.8f,ice);
            }
        }
        ui.text(damage.wrecked()?"DAÑOS CRÍTICOS":puncture?"PINCHAZO":"DAÑOS",w-166,base+22,12.1f,
                damage.wrecked() || puncture?loss:orange,.62f);
        auto meter=[&](const char* label,float pos,float value) {
            ui.text(label,w-166,pos,10.6f,muted,.48f);
            ui.rect(w-106,pos-6,65,4,faint);
            if(value>0) ui.rect(w-106,pos-6,65*value,4,severity(value));
        };
        meter("AERO",base+44,std::max(damage.front,damage.rear));
        meter("MOTOR",base+61,damage.drive);
        // Recovery cannot fix a flat on a driven wheel. Offer a hill-start
        // cue only near a standstill and fade it out as the car pulls away.
        if(!damage.wrecked() && (damage.punctured(2) || damage.punctured(3)) && p.gear>0) {
            auto ramp=[](float x){x=saturate(x);return x*x*(3-2*x);};
            float strength=ramp((p.roadPitch-.04f)/.031f)*(1.f-ramp((p.groundSpeed()-.7f)/2.7f));
            if(strength>0.f) {
                auto fade=[&](V4 color){color.w*=strength;return color;};
                base-=48;
                ui.rect(w-243,base,216,44,fade(ink));
                ui.text("En subida, acelera con suavidad.",w-232,base+17,12,fade(ice),.07f);
                ui.text(request.padHints?"MENÚ    /    Nueva sesión":"P    /    Nueva sesión en pausa",
                        w-232,base+34,10.8f,fade(aqua),.32f);
            }
        }
    }
    // Show the hottest affected corner. These disappear only when the
    // simulated loss of grip or braking force has cleared.
    for(auto type:{HotTread,BrakeFade}) {
        int corner=-1;
        float temperature=0;
        for(int i=0;i<4;++i) {
            const auto& wheel=p.wheels[i];
            float c=type==HotTread?wheel.tireC:wheel.brakeC;
            if(c>temperature && (wheelWarning(p,i)&type)) {corner=i; temperature=c;}
        }
        if(corner<0) continue;
        constexpr const char* location[]{"DI","DD","TI","TD"};
        base-=27;
        char text[64];
        ui.rect(w-243,base,216,23,ink);
        ui.rect(w-243,base,3,23,orange);
        std::snprintf(text,sizeof text,"%s  %s",type==HotTread?"NEUMÁTICO":"FRENO",location[corner]);
        ui.text(text,w-232,base+15.5f,11.4f,orange,.44f);
        std::snprintf(text,sizeof text,"%.0f °C",temperature);
        ui.text(text,w-36,base+15.5f,11.8f,ice,.28f,1);
    }
}
void contactTelemetry(Painter& ui,const Pose& p,Car car,float y) {
    constexpr float x=27, width=226;
    constexpr V4 grid{.59f,.72f,.78f,.46f};
    ui.rect(x,y,width,254,black);
    ui.text("CARGA POR RUEDA",x+13,y+21,11,muted,.85f);
    ui.text("kN",x+width-13,y+21,12,ice,.4f,1);
    auto center=V2{x+width*.5f,y+87};
    for(int i=0;i<4;++i) {
        float left=x+(i%2?173:13);
        float pos=y+(i<2?63:118);
        const auto& wheel=p.wheels[i];
        float fill=saturate(wheel.load/(spec(car).weight()*.5f));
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
    ui.rect(x+13,y+174,width-26,1,grid);
    ui.text("kPa      /      GOMA      /      AGARRE",x+13,y+191,10,muted,.54f);
    for(int i=0;i<4;++i) {
        const auto& wheel=p.wheels[i];
        float left=x+13+(i%2)*103, pos=y+214+22*(i/2);
        std::snprintf(data,sizeof data,"%.0f   %.0f%%   %.2f",wheel.kPa,100*(1-wheel.wear),wheel.friction);
        ui.text(data,left,pos,10.6f,wheel.wear>.7f || wheel.kPa<170 || wheel.kPa>275?orange:ice,.08f);
    }
}
void readings(Painter& ui,const Metrics& metrics,const Request& request,float w,float h) {
    const Cadence& m=request.displayed?*request.displayed:metrics.submitted;
    auto s=metrics.latest;
    float right=w-27;
    char temp[128];
    bool tall=request.details && h>=500;
    float x=right-(tall?265.f:request.displayed?144.f:167.f);
    const bool budgetRow=tall && h>=543;
    ui.rect(x,25,right-x,tall?(s.latency?319.f:298.f)+(budgetRow?21.f:0.f):35.f,black);
    float pos=48;
    std::snprintf(temp,sizeof temp,request.displayed?"%3.0f FPS":"%3.0f ENV/S",m.fps);
#ifdef AUTODROMO_METAL3
    constexpr auto api="METAL 3";
#else
    constexpr auto api="METAL 4";
#endif
    ui.text(m.n>=8?temp:api,x+12,pos,14,ice,.38f);
    if(tall) {
        std::snprintf(temp,sizeof temp,"%.2f ms",m.lastMs);
        ui.text(m.n?temp:"N/D",right-12,pos,14,aqua,.3f,1);
    }
    float chartX=tall?x+12:right-59, chartW=tall?241:47, chartY=tall?98:50;
    float chartH=tall?36:14;
    ui.rect(chartX,chartY-chartH*.5f,chartW,.65f,V4{1,1,1,.38f});
    for(unsigned i=1;i<m.n;++i) {
        auto interval=[&](unsigned k) {return m.intervals[(m.cursor+Cadence::window-m.n+k)%Cadence::window];};
        auto point=[&](unsigned k) {
            return V2{chartX+chartW*k/(m.n-1),chartY-chartH*saturate(interval(k)/(2*Cadence::budget))};
        };
        V2 a=point(i-1),b=point(i);
        bool late=interval(i)>Cadence::budget;
        ui.line(a,b,1.4f,late?orange:aqua);
        if(late && tall) ui.circle(b,1.7f,orange);
    }
    if(!tall) return;
    if(w>=650) contactTelemetry(ui,request.pose,request.car,
        request.hud?(request.race.active()?(request.race.qualifying()?262.f:173.f):
                     request.trial.phase!=TrialPhase::practice?281.f:(request.muted || request.audioUnavailable?113.f:91.f)):25.f);
    pos=119;
    auto row=[&](const char* key,const char* value) {
        ui.text(key,x+12,pos,12,muted,.54f);
        ui.text(s.id?value:"N/D",right-12,pos,12.5f,ice,.2f,1);
        pos+=21.f;
    };
    std::snprintf(temp,sizeof temp,"%.2f / %.2f ms",m.p95,m.p99); row("P95 / P99",m.n?temp:"N/D");
    if(budgetRow) {
        std::snprintf(temp,sizeof temp,"%u / %u    %.2f ms",m.overBudget,m.n,m.worstMs);
        row(">16,67 MS / PICO",m.n?temp:"N/D");
    }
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
            constexpr std::u16string_view headline=u" :.,+-/%°ºª#?±ÁÉÍÓÚÜÑáéíóúüñ";
            if((c>126 && c<160) || (face && (c<'0' || c>'9') && (c<'A' || c>'Z') && (c<'a' || c>'z') &&
                                    headline.find(c)==headline.npos)) continue;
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
    // Four 96 px rows in the order used by Instruments.h. Leave a gutter
    // around every cell for the mip chain, including the italic capitals.
    Canvas sheet(1024,384);
    auto draw=[&](std::u16string_view value,CGFloat x,CGFloat baseline,CGFloat size,CGFloat maxWidth,
                  CFStringRef face) {
        auto font=CTFontCreateWithName(face,size,nullptr);
        std::array<CGGlyph,16> glyphs{};
        std::array<CGPoint,16> points{};
        CGFloat width=0,left=0,right=0;
        for(unsigned j=0;j<value.size();++j) {
            UniChar ch=value[j];
            CTFontGetGlyphsForCharacters(font,&ch,&glyphs[j],1);
            auto bounds=CTFontGetBoundingRectsForGlyphs(font,kCTFontOrientationHorizontal,&glyphs[j],nullptr,1);
            CGSize advance;
            CTFontGetAdvancesForGlyphs(font,kCTFontOrientationHorizontal,&glyphs[j],&advance,1);
            if(!j) left=bounds.origin.x;
            right=width+CGRectGetMaxX(bounds);
            points[j]=CGPointMake(width,0);
            width+=advance.width;
        }
        for(unsigned j=0;j<value.size();++j) points[j].x-=.5*(left+right);
        CGContextSaveGState(sheet.cg);
        CGContextTranslateCTM(sheet.cg,x,sheet.mask.height-baseline);
        CGContextScaleCTM(sheet.cg,std::min(1.,maxWidth/std::max(1.,right-left)),1.);
        CTFontDrawGlyphs(font,glyphs.data(),points.data(),value.size(),sheet.cg);
        CGContextRestoreGState(sheet.cg);
        CFRelease(font);
    };
    constexpr std::u16string_view digits=u"0123456789:.+-VS",dash=u"0123456789DRN-/%";
    for(unsigned i=0;i<digits.size();++i) {
        draw(digits.substr(i,1),32+i*64,80,87,50,CFSTR("AvenirNext-DemiBold"));
        draw(dash.substr(i,1),32+i*64,273,92,55,CFSTR("AvenirNext-Bold"));
    }
    unsigned label=0;
    for(std::u16string_view text:{u"LIBRE",u"LISTO",u"REC",u"ANULADA"})
        draw(text,128+256*label++,162,52,226,CFSTR("AvenirNext-BoldItalic"));
    label=0;
    for(std::u16string_view text:{u"km/h",u"RPM",u"kW",u"TCS",u"ESC",u"ABS",u"BAT",u"POS"})
        draw(text,64+128*label++,354,52,111,CFSTR("AvenirNext-Bold"));
    return std::move(sheet.mask);
}
Mask Atlas::banner(bool mount,Car model,bool spa) {
    Canvas sheet(2048,1120);
    auto font=CTFontCreateWithName(CFSTR("AvenirNext-HeavyItalic"),spa?98:103,nullptr);
    CGContextTranslateCTM(sheet.cg,0,960);
    std::u16string_view name=spa?u"SPA-FRANCORCHAMPS":mount?u"MOUNT PANORAMA":u"BAHÍA CLARA";
    float x=0;
    std::array<CGGlyph,32> glyphs{};
    std::array<CGPoint,32> points{};
    for(unsigned i=0;i<name.size();++i) {
        UniChar c=name[i];
        CTFontGetGlyphsForCharacters(font,&c,&glyphs[i],1);
        CGSize advance;
        CTFontGetAdvancesForGlyphs(font,kCTFontOrientationHorizontal,&glyphs[i],&advance,1);
        points[i]=CGPointMake(x,41);
        x+=advance.width+(spa?3:mount?6:13);
    }
    for(auto& p:points) p.x+=1024-x*.5f;
    CTFontDrawGlyphs(font,glyphs.data(),points.data(),name.size(),sheet.cg);
    CFRelease(font);
    for(int side:{0,1}) for(int k=0;k<(spa || mount?4:6);++k) {
        float a=(side?(spa || mount?1682:1548):69)+k*67.f;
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
    const std::string_view label=spec(model).title;
    for(char ch:label) {
        UniChar c=ch;
        CGGlyph glyph;
        CTFontGetGlyphsForCharacters(plate,&c,&glyph,1);
        CGPoint point=CGPointMake(650+(8-int(label.size()))*47+i*94,42);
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
    using Legends=std::array<std::u16string_view,8>;
    constexpr Legends australian{u"BATHURST",u"MOUNTAIN STRAIGHT",u"THE CUTTING",u"SKYLINE",
                                  u"THE ESSES",u"CONROD STRAIGHT",u"THE CHASE",u"PIT LANE"};
    constexpr Legends belgian{u"SPA-FRANCORCHAMPS",u"EAU ROUGE",u"RAIDILLON",u"KEMMEL",
                               u"LES COMBES",u"POUHON",u"BLANCHIMONT",u"PIT LANE"};
    for(std::u16string_view line:spa?belgian:australian) {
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
    // Seventh strip. The same filtered outlines print on the door and
    // bonnet, including the close-ups in the garage and in pit service.
    CGContextTranslateCTM(sheet.cg,0,-160);
    auto decal=[&](std::u16string_view label,float center,float height,float width) {
        auto type=CTFontCreateWithName(CFSTR("AvenirNext-HeavyItalic"),height,nullptr);
        CGFloat pen=0;
        for(unsigned j=0;j<label.size();++j) {
            UniChar ch=label[j];
            CTFontGetGlyphsForCharacters(type,&ch,&glyphs[j],1);
            points[j]=CGPointMake(pen,0);
            CGSize advance;
            CTFontGetAdvancesForGlyphs(type,kCTFontOrientationHorizontal,&glyphs[j],&advance,1);
            pen+=advance.width;
        }
        CGRect bounds=CTFontGetBoundingRectsForGlyphs(type,kCTFontOrientationHorizontal,glyphs.data(),nullptr,1);
        auto last=CTFontGetBoundingRectsForGlyphs(type,kCTFontOrientationHorizontal,glyphs.data()+label.size()-1,nullptr,1);
        CGFloat left=bounds.origin.x,right=points[label.size()-1].x+CGRectGetMaxX(last);
        CGContextSaveGState(sheet.cg);
        CGContextTranslateCTM(sheet.cg,center,80.-.5*CTFontGetCapHeight(type));
        CGContextScaleCTM(sheet.cg,width/(right-left),1);
        CGContextTranslateCTM(sheet.cg,-.5*(right+left),0);
        CTFontDrawGlyphs(type,glyphs.data(),points.data(),label.size(),sheet.cg);
        CGContextRestoreGState(sheet.cg);
        CFRelease(type);
    };
    constexpr std::u16string_view numbers=u"0123456789";
    for(unsigned n=0;n<10;++n) decal(numbers.substr(n,1),48+n*96,152,n==1?59:83);
    unsigned team=0;
    for(auto brand:{u"SURCO",u"CUMBRE",u"ATRIA"}) decal(brand,1140+360*team++,95,316);
    return std::move(sheet.mask);
}
unsigned drawHUD(std::span<OverlayVertex> vertices,const Atlas& atlas,const Track& track,
                 const Request& request,const Metrics& metrics) {
    if(request.podium()) return request.hud?podiumHud(vertices,atlas,request,track):0;
    if(request.tv.active) return broadcastHud(vertices,atlas,request,track);
    if(request.garage) return drawGarage(vertices,atlas,request);
    if(request.service() && !request.paused) return request.hud?serviceHud(vertices,atlas,request):0;
    if(request.duel.dialog()) return duelDialog(vertices,atlas,request);
    if(request.inspecting) return inspection(vertices,atlas,request);
    if(request.race.pending() || (request.finished() && (request.hud || request.paused || request.touch.screen)))
        return results(vertices,atlas,request,track);
    if(request.touch.screen) {
        Painter mobile{vertices,atlas,request.width/request.touch.screen.width};
        phoneHUD(mobile,request,track,metrics);
        return mobile.count;
    }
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
    if(request.hud || request.lesson.frozen() || (request.duel.active && (request.duel.delayed || request.race.countdown()))) {
        ui.quad(V2{27,25},V2{296,25},V2{283,80},V2{27,80},black);
        emblem(ui,42,42,21,orange);
        ui.text(track.name(),88,49,track.spa()?14.75f:16.6f,ice,track.spa()?.71f:1.04f);
        char label[64];
        std::snprintf(label,sizeof label,"%s  /  %s  /  %s",spec(request.car).title,circuitInfo(track.id()).lengthLabel,request.session.changing()?(request.climate().rain>.78f?"Tormenta":request.climate().rain>.02f?"Lluvia":request.climate().film>.055f?"Húmedo":"Seco"):weatherTitle(request.session.weather));
        ui.text(label,89,67,10,muted,.81f);
        if(!request.details || h>755) map(ui,track,request,h);
        if(request.race.active()) raceHud(ui,request,w,h);
        else if(!request.lesson.turn) timings(ui,track,request,w,h);
        drive(ui,request,w,h);
        if(request.lesson.turn) {
            drillHud(ui,track,request,w,h);
            if(request.performance || request.details) readings(ui,metrics,request,w,h);
            return ui.count;
        }
        training(ui,request,w,h);
        if(request.showScale && !request.paused && w>888) {
            ui.rect(w*.5f-141,h-59,282,32,black);
            scaleLabel(ui,request,w*.5f,h-38);
        } else if(request.showRadio && !request.paused && w>888) {
            ui.rect(w*.5f-135,h-61,270,36,ink);
            ui.text(request.teamRadio?"RADIO DE BOXES    /    ACTIVADA":"RADIO DE BOXES    /    DESACTIVADA",
                    w*.5f,h-38,12.4f,request.teamRadio?aqua:muted,.38f,.5f);
        } else if(w>888 && !teamMessage(ui,request,w*.5f,h-26) && request.hints && !request.duel.active && !request.session.event.againstClock() && !request.trial.brakeTurn && !request.trial.hasGhost && request.time<12.f && !request.paused) {
            ui.rect(w*.5f-190,h-59,380,32,black);
            ui.text(request.padHints?"RT / LT   PEDALES     RB   CÁMARA     MENÚ   PAUSA":"WASD   CONDUCIR     C   CÁMARA     T   DATOS     P   PAUSA",w*.5f,h-38,11,ice,.38f,.5f);
        }
        if(request.muted || request.audioUnavailable)
            ui.text(request.audioUnavailable?"AUDIO NO DISPONIBLE":"SIN AUDIO",31,request.race.active()?
                    (request.details?(request.race.qualifying()?532:443):384):request.trial.phase!=TrialPhase::practice?268:101,11,ice,.46f);
    }
    if((request.hud && request.performance) || request.details) readings(ui,metrics,request,w,h);
    if(request.paused) pauseMenu(ui,track,request,w,h);
    return ui.count;
}
}
