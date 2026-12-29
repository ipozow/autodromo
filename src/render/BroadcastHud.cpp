#include "RaceHud.hpp"
#include "PhotoHud.hpp"
#include "TimelineHud.hpp"

namespace autodromo::hud {
namespace {
const char* pilotName(const Request& r,unsigned id) {
    if(!id) return r.driver[0]?r.driver.data():"Piloto";
    return r.duel.active?r.duel.rival.c_str():entrants[id].name;
}
constexpr const char* lenses[]={"DIRECTOR","PISTA","GRÚA","TRAVELLING","AÉREA","FRONTAL"};
unsigned phoneBroadcast(std::span<OverlayVertex> buffer,const Atlas& atlas,const Request& r,const Track& circuit) {
    using enum phone::Action;
    const auto& tv=r.tv;
    const auto& race=r.race;
    auto id=tv.subject;
    auto& pose=id?race.opponents[id-1]:r.pose;
    phone::Layout l(r.touch.screen,phone::Page::broadcast);
    Painter ui{buffer,atlas,r.width/r.touch.screen.width};
    auto cx=l.left+.5f*l.w,right=l.left+l.w;
    char buf[128]{};
    Display clock;
    ui.rect(l.left,l.top,l.w,42,ink);
    ui.rect(l.left,l.top,45,42,orange);
    ui.text("TV",l.left+22,l.top+27,16,ink,.75f,.5f,1);
    auto name=pilotName(r,id);
    if(race.active() && !race.qualifying())
        std::snprintf(buf,sizeof buf,"P%02u   /   %s",tv.position,name);
    else std::snprintf(buf,sizeof buf,"#%02u   /   %s",r.session.paint.number,name);
    ui.text(buf,l.left+57,l.top+18,std::min(13.f,159/ui.measure(buf,1,0)),ice,0);
    std::snprintf(buf,sizeof buf,"%.0f KM/H     /     %s",pose.kmh(),spec(id?race.entries[id].model:r.car).title);
    ui.text(buf,l.left+57,l.top+33,9.5f,muted,.12f);
    ui.text(circuit.name(),cx+10,l.top+18,10.6f,aqua,.32f,.5f);
    ui.text(lenses[unsigned(tv.lens)],cx+10,l.top+33,9.2f,ice,.48f,.5f);
    ui.text(tv.still?"EN PAUSA":"REPETICIÓN",right-12,l.top+18,11.2f,ice,.52f,1);
    std::snprintf(buf,sizeof buf,"%g x",tv.speed);
    ui.text(buf,right-12,l.top+33,10.8f,aqua,.21f,1);
    auto rail=l.box(timeline);
    float at=tv.duration>0?saturate(float(tv.cursor/tv.duration)):0;
    ui.rect(rail.x,rail.y,rail.w,rail.h,ink);
    ui.text(clock.stamp(tv.cursor,true),rail.x+9,rail.y+16,10.6f,ice,.19f);
    ui.text(clock.stamp(tv.duration,true),right-9,rail.y+16,10.6f,ice,.19f,1);
    if(race.yellow) std::snprintf(buf,sizeof buf,"BANDERA AMARILLA");
    else if(race.qualifying()) std::snprintf(buf,sizeof buf,"CLASIFICACIÓN");
    else if(r.duel.active) std::snprintf(buf,sizeof buf,"DUELO");
    else if(race.active()) std::snprintf(buf,sizeof buf,"VUELTA   %u / %u",race.entries[id].lap,race.laps);
    else std::snprintf(buf,sizeof buf,"%s",r.session.timed()?"CONTRARRELOJ":"PRÁCTICA");
    ui.text(buf,cx,rail.y+16,10.1f,race.yellow?orange:aqua,.58f,.5f);
    float line=rail.y+30;
    ui.rect(rail.x,line,rail.w,2,faint);
    ui.rect(rail.x,line,rail.w*at,2,orange);
    for(unsigned i=0;i<tv.pinCount;++i)
        ui.rect(rail.x+tv.pins[i].fraction*rail.w-1,line-4,2,10,aqua);
    ui.circle({rail.x+at*rail.w,line+1},4.6f,ice);
    for(unsigned i=0;i<l.count;++i) {
        auto [k,b]=l.items[i];
        if(k==timeline) continue;
        bool disabled=((k==switchLap || k==ghost) && !tv.pinCount) ||
                      (k==next && (!race.active() || race.qualifying()));
        const char* label=k==switchLap?"ANTERIOR":k==ghost?"SIGUIENTE":k==next?"PILOTO":
            k==camera?"CÁMARA":k==charts?"RITMO":k==play?(tv.still?"SEGUIR":"PAUSA"):"VOLVER";
        ui.rect(b.x,b.y,b.w,b.h,ink);
        ui.rect(b.x,b.y,b.w,1.6f,k==play?aqua:k==pause?orange:faint);
        ui.text(label,b.x+b.w*.5f,b.y+28,b.w<84?10:11,disabled?muted:k==play?aqua:k==pause?orange:ice,.22f,.5f);
    }
    return ui.count;
}
}
unsigned broadcastHud(std::span<OverlayVertex> buffer,const Atlas& atlas,const Request& r,const Track& track) {
    if(r.touch.screen) return phoneBroadcast(buffer,atlas,r,track);
    if(!r.hud) return 0;
    if(r.photo.active) return photoHud(buffer,atlas,r);
    if(r.edit) return timelineHud(buffer,atlas,r,lenses[unsigned(r.edit->take.lens)],pilotName(r,r.edit->take.subject));
    const auto& tv=r.tv;
    auto& race=r.race;
    auto id=tv.subject;
    auto& p=id?race.opponents[id-1]:r.pose;
    auto car=id?race.entries[id].model:r.car;
    float scale=hudScale(r.width,r.height);
    float w=r.width/scale,h=r.height/scale;
    Painter ui{buffer,atlas,scale};
    Display clock;
    char buf[112]{};
    constexpr V4 shade{.016f,.029f,.048f,.91f},night{.004f,.012f,.023f,1},gold{1.f,.786f,.183f,1};
    float x=32,y=33;
    ui.gradient(0,0,w,152,{0,0,0,.37f},{0,0,0,0},true);
    ui.gradient(0,h-203,w,203,{0,0,0,0},{0,0,0,.63f},true);
    ui.rect(x,y,236,41,shade);
    emblem(ui,x+12,y+12,17,orange);
    ui.text("AUTÓDROMO",x+49,y+26,15,ice,1.03f,0,1);
    ui.quad({x+190,y},{x+246,y},{x+236,y+41},{x+180,y+41},orange);
    ui.text("TV",x+213,y+27,18,night,.34f,.5f,1);
    ui.rect(x,y+43,236,29,night);
    bool yellow=race.yellow;
    auto& me=race.entries[id];
    if(yellow) std::snprintf(buf,sizeof buf,"BANDERA AMARILLA");
    else if(race.qualifying()) std::snprintf(buf,sizeof buf,"CLASIFICACIÓN");
    else if(r.duel.active) std::snprintf(buf,sizeof buf,"DUELO");
    else if(race.active()) std::snprintf(buf,sizeof buf,"VUELTA  %02u / %02u",me.lap,race.laps);
    else std::snprintf(buf,sizeof buf,"%s",r.session.timed()?"CONTRARRELOJ":"PRÁCTICA");
    ui.text(buf,x+12,y+63,11.6f,yellow?gold:aqua,.48f);
    double stamp=race.active()?std::abs(race.seconds):r.time;
    ui.text(clock.stamp(stamp,true),x+225,y+63,12.6f,ice,.22f,1);
    if(race.active() && !race.qualifying()) {
        for(unsigned i=0;i<race.participants;++i) {
            unsigned other=race.order[i];
            float top=y+74+27*i;
            auto& b=race.entries[other];
            const auto& leader=race.entries[race.order.front()];
            float gap=std::max(0.f,leader.progress-b.progress);
            auto text=other==id?night:ice;
            ui.rect(x,top,168,26,other==id?ice:shade);
            ui.rect(x+28,top,3,26,other?driverColor(other):orange);
            std::snprintf(buf,sizeof buf,"%u",i+1);
            ui.text(buf,x+14,top+18,13,text,.19f,.5f,1);
            if(r.duel.active) {
                auto pilot=pilotName(r,other);
                ui.text(pilot,x+39,top+18,std::min(13.f,65.f/std::max(1.f,ui.measure(pilot,1,0))),text,0,0,1);
            } else ui.text(entrants[other].tag,x+41,top+18,13,text,.8f,0,1);
            if(b.retired) std::snprintf(buf,sizeof buf,"RET");
            else if(b.inPit) std::snprintf(buf,sizeof buf,"BOX");
            else if(!i) std::snprintf(buf,sizeof buf,"%s",b.finish?"META":"LÍDER");
            else if(b.finish) std::snprintf(buf,sizeof buf,"+%.2f s",std::max(0.,b.finish-leader.finish));
            else if(gap>=track.length()) std::snprintf(buf,sizeof buf,"+%d V",int(gap/track.length()));
            else if(b.leaderGap>0) std::snprintf(buf,sizeof buf,"+%.2f s",b.leaderGap);
            else std::snprintf(buf,sizeof buf,"+%.0f m",gap);
            ui.text(buf,x+157,top+18,std::min(12.6f,(r.duel.active?49.f:79.f)/ui.measure(buf,1,0)),text,.12f,1);
        }
    }
    float right=w-32;
    ui.rect(right-221,y,221,37,shade);
    ui.circle({right-202,y+18},4.9f,tv.still?muted:orange);
    ui.text(tv.still?"EN PAUSA":"REPETICIÓN",right-188,y+23,12.8f,ice,.99f);
    std::snprintf(buf,sizeof buf,"%g x",tv.speed);
    ui.text(buf,right-14,y+24,15,aqua,.46f,1,1);
    ui.text(track.name(),right,y+59,12.8f,ice,.84f,1);
    ui.text(lenses[unsigned(tv.lens)],right,y+78,11.2f,ice,1.16f,1);
    if(!r.program) {
        ui.rect(right-152,124,152,38,shade);
        ui.rect(right-152,124,3,38,orange);
        ui.text(r.padHints?"MENÚ   FOTO":"J   MODO FOTO",right-76,148,12.6f,ice,.54f,.5f);
        ui.rect(right-152,170,152,38,shade);
        ui.rect(right-152,170,3,38,aqua);
        ui.text(r.padHints?"2 x MENÚ   VIDEO":"V   VIDEO",right-76,194,12.6f,ice,.54f,.5f);
    }
    y=h-(r.program?111:163);
    V4 accent=id?driverColor(id):orange;
    if(id==3) accent={.48f,.64f,.81f,1};
    ui.rect(x,y,430,79,shade);
    ui.rect(x,y,430,3,accent);
    ui.rect(x,y+3,66,76,night);
    if(race.active()) std::snprintf(buf,sizeof buf,"%02u",tv.position);
    else std::snprintf(buf,sizeof buf,"%02u",r.session.paint.number);
    ui.text(buf,x+34,y+55,32,ice,-.86f,.5f,1);
    auto name=pilotName(r,id);
    ui.text(name,x+82,y+36,std::min(21.f,184.f/std::max(.01f,ui.measure(name,1,0))),ice,0,0,1);
    std::snprintf(buf,sizeof buf,"#%02u    /    %s",id?entrants[id].number:r.session.paint.number,spec(car).title);
    if(r.duel.active) std::snprintf(buf,sizeof buf,"Elo %u    /    %s",id?r.duel.opponentSkill:r.duel.skill,spec(car).title);
    ui.text(buf,x+82,y+61,12.6f,muted,.57f);
    ui.rect(x+282,y+16,1,47,faint);
    std::snprintf(buf,sizeof buf,"%03d",int(std::round(std::abs(p.kmh()))));
    ui.text(buf,x+374,y+43,31,ice,-.49f,1,1);
    ui.text("KM/H",x+374,y+61,10.3f,muted,.71f,1);
    std::snprintf(buf,sizeof buf,"%d",p.gear);
    ui.text(p.gear>0?buf:p.gear==0?"N":"R",x+402,y+49,23,orange,0,.5f,1);
    auto tint=[&](Moment type){
        switch(type) {
            case Moment::roll:case Moment::impact:case Moment::flag:return gold;
            case Moment::service:case Moment::release:return aqua;
            case Moment::pass:return orange;
            default:return ice;
        }
    };
    if(tv.incident || me.inPit || tv.moment!=Moment::none) {
        const char* label="INCIDENTE";
        switch(tv.moment) {
            case Moment::pass:
                if(tv.opponent<fieldSize) {
                    std::snprintf(buf,sizeof buf,"DUELO    %s  /  %s",entrants[id].tag,entrants[tv.opponent].tag);
                    label=r.duel.active?"ADELANTAMIENTO":buf;
                }
                break;
            case Moment::grid:label="PARRILLA";break;
            case Moment::start:label="LARGADA";break;
            case Moment::service:label="ENTRADA A BOXES";break;
            case Moment::release:label="SALIDA DE BOXES";break;
            case Moment::roll:label="VUELCO";break;
            case Moment::flag:label="BANDERA AMARILLA";break;
            case Moment::lap:label="PASO POR META";break;
            case Moment::finish:label="BANDERA A CUADROS";break;
            default:break;
        }
        if(me.inPit) label="EN BOXES";
        V4 badge=me.inPit?aqua:tv.incident?gold:tint(tv.moment);
        ui.rect(x,y-28,ui.measure(label,12,.78f)+26,27,badge);
        ui.text(label,x+13,y-10,12,night,.78f,0,1);
    }
    ui.rect(right-230,y+4,230,75,shade);
    auto control=[&](float top,const char* name,float value,V4 color){
        ui.text(name,right-216,top+12,11.3f,muted,.47f);
        ui.rect(right-136,top+4,120,7,faint);
        ui.rect(right-136,top+4,saturate(value)*120,7,color);
    };
    control(y+19,"ACEL.",p.throttle,aqua);
    control(y+46,"FRENO",p.brake,loss);
    if(r.program) return ui.count;
    float pos=tv.duration>0?saturate(float(tv.cursor/tv.duration)):0;
    float line=h-59;
    ui.rect(x,line,w-64,2.8f,faint);
    ui.rect(x,line,(w-64)*pos,2.8f,orange);
    for(unsigned i=0;i<tv.pinCount;++i) {
        auto& pin=tv.pins[i];
        float px=x+(w-64)*pin.fraction;
        ui.rect(px-2,line-5,4,13,night);
        ui.rect(px-1,line-4,2,11,tint(pin.type));
    }
    ui.circle({x+(w-64)*pos,line+1},4.6f,ice);
    ui.text(clock.stamp(tv.cursor,true),x,h-29,13.3f,ice,.22f);
    ui.text(clock.stamp(tv.duration,true),right,h-29,13.3f,ice,.22f,1);
    auto jump=r.padHints?"LB / Y   MOMENTOS     ":"TAB / G   MOMENTOS     ";
    const char* keys=r.padHints?
        "A   PAUSA     IZQ / DER   BUSCAR     ARRIBA / ABAJO   PILOTO     RB   CÁMARA     X   RITMO     B   VOLVER":
        "ESPACIO   PAUSA     A / D   BUSCAR     W / S   PILOTO     C   CÁMARA     T   RITMO     E   VOLVER";
    char help[224];
    std::snprintf(help,sizeof help,"%s%s",tv.pinCount?jump:"",keys);
    ui.text(help,w*.5f,h-29,std::min(11.6f,(w-285)/ui.measure(help,1,0)),ice,.27f,.5f);
    return ui.count;
}
}
