#include "RaceHud.hpp"
#include "GarageLayout.hpp"
#include "ClockDisplay.hpp"
#include "sim/Tire.hpp"
#include <algorithm>

namespace autodromo::hud {
namespace {
void gapLabel(std::span<char> out,const RaceEntry& e,const RaceEntry& player,bool compact) {
    auto gap=e.progress-player.progress;
    if(e.retired) std::snprintf(out.data(),out.size(),"RET.");
    else if(e.finish) std::snprintf(out.data(),out.size(),"META");
    else if(e.lapsApart) std::snprintf(out.data(),out.size(),compact?"%d V":"%+d V",compact?std::abs(e.lapsApart):-e.lapsApart);
    else if(std::abs(gap)<1) std::snprintf(out.data(),out.size(),"< 1 m");
    else if(std::abs(gap)<12 || !e.interval)
        std::snprintf(out.data(),out.size(),compact?"%.0f m":"%+.0f m",compact?std::abs(gap):-gap);
    else std::snprintf(out.data(),out.size(),compact?"%.2f s":"%+.2f s",compact?std::abs(e.interval):e.interval);
}
void signals(Painter& ui,const Request& req,float cx,float y,float scale) {
    const auto& race=req.race;
    const auto& player=race.entries[0];
    auto strip=[&](float w,float h) {
        ui.rect(cx-w*scale*.5f,y,w*scale,h*scale,V4{.012f,.018f,.029f,.93f});
    };
    if(req.duel.active && (req.duel.rival.empty() || req.duel.delayed || player.finish || player.retired)) {
        auto& d=req.duel;
        if(d.friendly && d.rival.empty() && !d.delayed && online::Access::valid(d.invitation)) {
            strip(332,91);
            auto code=d.invitation.substr(0,4)+"  "+d.invitation.substr(4);
            ui.text("SALA AMISTOSA    /    CÓDIGO",cx,y+20*scale,12*scale,aqua,.93f*scale,.5f);
            ui.text(code,cx,y+54*scale,29*scale,ice,2.3f*scale,.5f,1);
            ui.text(req.touch.screen?"Pausa para cancelar":req.padHints?"Menú para cancelar":"P para cancelar",
                    cx,y+78*scale,12*scale,muted,.23f*scale,.5f);
            return;
        }
        strip(328,51);
        auto message=d.delayed?"RECONECTANDO":!d.joined?"CONECTANDO CON LA LIGA":
                     d.rival.empty()?"BUSCANDO RIVAL":player.retired?"ABANDONO MECÁNICO":"ESPERANDO AL RIVAL";
        ui.text(message,cx,y+22*scale,14*scale,d.delayed?orange:aqua,.94f*scale,.5f);
        ui.text(d.rival.empty()?(req.touch.screen?"Pausa para cancelar":req.padHints?"Menú para cancelar":"P para cancelar"):
                "El reloj de la liga sigue en marcha",cx,y+40*scale,12*scale,ice,.25f*scale,.5f);
    } else if(race.countdown()) {
        int stage=int(race.startSignal());
        strip(206,79);
        for(int k=0;k<3;++k) {
            V2 p{cx+(k-1)*52*scale,y+28*scale};
            bool lit=k<stage;
            ui.circle(p,21*scale,lit?V4{1,.05f,.012f,.21f}:faint);
            ui.circle(p,16*scale,lit?V4{1,.07f,.025f,1}:V4{.22f,.09f,.097f,1});
            if(lit) ui.circle(p,10*scale,V4{1,.29f,.115f,1});
        }
        char text[48];
        std::snprintf(text,sizeof text,"SALIDA  /  %d",4-stage);
        ui.text(text,cx,y+68*scale,14*scale,ice,1.1f*scale,.5f);
    } else if(race.seconds<1.1 || race.wrongWay) {
        strip(229,43);
        ui.text(race.wrongWay?"SENTIDO CONTRARIO":"¡YA!",cx,y+29*scale,
                (race.wrongWay?15:23)*scale,race.wrongWay?loss:gain,.84f*scale,.5f);
    } else if(req.pose.depleted(req.car)) {
        strip(318,43);
        ui.text(spec(req.car).electric()?"BATERÍA AGOTADA":"SIN COMBUSTIBLE",cx,y+28*scale,14*scale,loss,.61f*scale,.5f);
    } else if(player.lastCutAt>0 && race.seconds>=player.lastCutAt && race.seconds<player.lastCutAt+3.5) {
        char notice[72];
        std::snprintf(notice,sizeof notice,"ATAJO   /   +%.1f s %s",player.penalty,player.cuts>1?"EN TOTAL":"DE SANCIÓN");
        strip(330,43);
        ui.text(notice,cx,y+28*scale,15*scale,orange,.6f*scale,.5f);
    } else if(race.wrongWayAt>0 && race.seconds>=race.wrongWayAt && race.seconds<race.wrongWayAt+4) {
        strip(330,43);
        ui.text("SIN BONO DE CARRERA LIMPIA",cx,y+28*scale,14*scale,orange,.61f*scale,.5f);
    }
}
void proximity(Painter& ui,const Request& r,float cx,float cy,float size,float reach) {
    if(r.race.countdown() || r.camera==Camera::front) return;
    V2 dir=direction(r.pose.heading);
    // Warn only about physical overlap or an approaching blind-spot pass.
    // Lap order alone cannot describe side-by-side or lapped traffic.
    for(unsigned i=0;i<rivals;++i) {
        if(!r.race.onTrack(i+1) || r.race.entries[i+1].inPit || r.race.entries[i+1].retired) continue;
        auto& car=r.race.opponents[i];
        if(std::abs(car.height-r.pose.height)>1.85f) continue;
        auto delta=car.position-r.pose.position;
        float x=simd_dot(delta,rightOf(dir)),z=simd_dot(delta,dir);
        if(std::abs(x)<1.1f || std::abs(x)>5.6f || z<-5.9f || z>2.25f) continue;
        float side=x>0?1.f:-1.f;
        V2 p{cx+reach*side,cy-z*size*.3f};
        auto tint=std::abs(z)<3.9f && std::abs(x)<2.8f?loss:ice;
        ui.tri(p+V2{side*size,0},p+V2{-side*size/2,-size},p+V2{-side*size/2,size},ink);
        ui.tri(p+V2{side*.6f*size,0},p+V2{-side*.32f*size,-size*.62f},p+V2{-side*.32f*size,size*.62f},tint);
    }
}
}
void raceHud(Painter& ui,const Request& req,float width,float height) {
    auto& race=req.race;
    auto& player=race.entries[0];
    char buf[96];
    Display d;
    constexpr float x=27,y=84,w=246;
    if(race.qualifying()) {
        ui.rect(x,y,w,102,ink);
        ui.rect(x,y,3,102,player.invalidTime?loss:aqua);
        ui.text("CLASIFICACIÓN",x+14,y+22,12,aqua,1.1f);
        ui.text(d.stamp(race.seconds,true),x+13,y+58,29,ice,-.44f,0,1);
        const char* state=player.invalidTime?"VUELTA ANULADA":race.qualifyingDone?"VUELTA COMPLETADA":
                          race.formation?"VUELTA DE SALIDA":"VUELTA LANZADA";
        ui.text(state,x+15,y+85,12,player.invalidTime?loss:ice,.48f);
        auto gate=player.lastGate();
        if(gate) {
            auto result=race.qualifyingSplit(gate);
            std::snprintf(buf,sizeof buf,"P%u",result.position);
            ui.text(buf,x+w-13,y+55,21,orange,.01f,1,1);
            std::snprintf(buf,sizeof buf,"%u / %u",result.posted,race.participants);
            ui.text(buf,x+w-13,y+84,11.5f,muted,.14f,1);
        }
        if(race.qualifyingDone) {
            ui.rect(x,y+105,w,28+24*race.participants,ink);
            ui.text("PARRILLA PROVISIONAL",x+14,y+124,11.4f,aqua,.55f);
            for(unsigned i=0;i<race.participants;++i) {
                unsigned id=race.order[i];
                auto& rival=race.entries[id];
                auto top=y+133+24*i;
                if(!id) ui.rect(x,top,w,24,V4{1,.36f,.075f,.25f});
                std::snprintf(buf,sizeof buf,"%02u",i+1);
                ui.text(buf,x+13,top+17,12.7f,ice,.11f);
                auto pilot=id?entrants[id].name:req.driver[0]?req.driver.data():"Tú";
                ui.text(pilot,x+42,top+17,std::min(13.5f,102.f/ui.measure(pilot,1,0)),id?ice:orange,0);
                auto time=rival.invalidTime?"NULO":rival.qualifyingTime?d.stamp(rival.qualifyingTime,true):"En pista";
                ui.text(time,x+w-12,top+17,13.1f,id?muted:ice,.16f,1);
            }
        } else {
            ui.rect(x,y+105,w,gate?124:68,ink);
            if(gate) {
                ui.text("SECTOR",x+13,y+126,10.3f,muted,.54f);
                ui.text("TIEMPO",x+129,y+126,10.3f,muted,.54f,1);
                ui.text("DIF. ACUM.",x+w-12,y+126,10.3f,muted,.54f,1);
                for(unsigned k=1;k<=2;++k) {
                    float row=y+127+k*25;
                    auto split=race.qualifyingSplit(k);
                    std::snprintf(buf,sizeof buf,"S%u",k);
                    ui.text(buf,x+14,row,14,k<=gate?aqua:muted,.06f);
                    auto time=shownGap(player.atGate(k),player.atGate(k-1));
                    ui.text(k>gate?"-":d.stamp(time,true),x+129,row,14,ice,.08f,1);
                    if(split.compared()) {
                        double delta=shownGap(split.elapsed,race.entries[split.leader].atGate(k));
                        std::snprintf(buf,sizeof buf,"%+.3f",delta);
                        ui.text(buf,x+w-12,row,14,delta>0?loss:aqua,.08f,1);
                    } else ui.text("-",x+w-12,row,14,muted,.08f,1);
                }
                ui.rect(x+14,y+189,w-28,1,faint);
            } else ui.text(divisionName(division(req.car,req.session.setup)),x+14,y+130,15,ice,.18f);
            ui.text(req.padHints?"Cruceta der.   Omitir":"Z    Omitir y salir al fondo",x+14,y+(gate?213:156),12.7f,muted,.2f);
        }
        if(race.formation && !race.qualifyingDone) {
            ui.rect(width*.5f-145,32,290,34,ink);
            ui.text("ACELERA HASTA LA META",width*.5f,54,12.5f,ice,1.08f,.5f);
        }
        return;
    }
    ui.rect(x,y,w,85,ink);
    ui.rect(x,y,3,85,orange);
    ui.text("POSICIÓN",x+14,y+21,10.9f,muted,.89f);
    std::snprintf(buf,sizeof buf,"%u",race.position);
    ui.text(buf,x+12,y+67,45,ice,0,0,1);
    std::snprintf(buf,sizeof buf,"/ %u",req.duel.active?2u:fieldSize);
    ui.text(buf,x+48,y+65,17,muted,.38f);
    ui.rect(x+86,y+12,1,61,faint);
    std::snprintf(buf,sizeof buf,"VUELTA   %u / %u",player.lap,race.laps);
    ui.text(buf,x+101,y+27,14,aqua,.64f);
    ui.text(d.stamp(std::max(0.,race.seconds),true),x+100,y+60,24,ice,-.41f,0,1);
    auto left=y+89;
    if(!req.details) ui.rect(x,left,w,race.participants*24,{.012f,.02f,.034f,.76f});
    for(unsigned k=0;!req.details && k<race.participants;++k) {
        unsigned id=race.order[k];
        auto& e=race.entries[id];
        float row=left+24*k;
        if(!id) ui.rect(x,row,w,24,V4{1,.36f,.075f,.25f});
        ui.rect(x+4,row+3,3.4f,18,id?driverColor(id):orange);
        std::snprintf(buf,sizeof buf,"%u",k+1);
        ui.text(buf,x+14,row+17,13.2f,ice,.1f);
        auto name=id?(req.duel.active?req.duel.rival.c_str():entrants[id].name):req.driver[0]?req.driver.data():"Tú";
        ui.text(name,x+39,row+17,std::min(13.7f,113/ui.measure(name,1,0)),id?ice:orange,0);
        if(e.inPit) std::snprintf(buf,sizeof buf,"BOX   %.1f",e.serviceLeft);
        else if(race.countdown() && e.qualifyingTime) std::snprintf(buf,sizeof buf,"%s",d.stamp(e.qualifyingTime,true));
        else if(!id && e.penalty>0) std::snprintf(buf,sizeof buf,"+%.1f s",e.penalty);
        else if(!id) std::snprintf(buf,sizeof buf,"#%02u",req.session.paint.number);
        else gapLabel(buf,e,player,false);
        ui.text(buf,x+w-10,row+17,12.5f,id?muted:ice,.21f,1);
    }
    if(!req.details && req.duel.active) {
        float top=left+race.participants*24+4;
        ui.rect(x,top,w,70,ink);
        ui.text(req.duel.friendly?"AMISTOSO":req.duel.eligible?"DUELO PUNTUABLE":"DUELO EN VIVO",x+13,top+19,11,aqua,.75f);
        std::snprintf(buf,sizeof buf,"%.0f ms",req.duel.ping);
        ui.text(buf,x+w-13,top+19,12,req.duel.delayed?loss:muted,.05f,1);
        std::snprintf(buf,sizeof buf,"Deportividad    %u / 100",req.duel.rating);
        ui.text(buf,x+13,top+39,13,ice,.12f);
        if(req.duel.opponentSkill)
            std::snprintf(buf,sizeof buf,"Elo     %u    /    Rival   %u",req.duel.skill,req.duel.opponentSkill);
        else std::snprintf(buf,sizeof buf,"Elo     %u",req.duel.skill);
        ui.text(buf,x+13,top+59,12,muted,.08f);
        if(req.duel.conduct && !req.duel.friendly) {
            std::snprintf(buf,sizeof buf,"%+d",req.duel.conduct);
            ui.text(buf,x+w-13,top+39,13,req.duel.conduct>0?aqua:loss,.12f,1);
        }
    }
    if(!req.details && player.last>0) {
        float top=left+race.participants*24+4;
        ui.rect(x,top,w,50,ink);
        ui.text("ÚLTIMA",x+13,top+16,10.8f,muted,.61f);
        ui.text(d.stamp(player.last,true),x+12,top+40,17,ice,-.24f,0,1);
        ui.text("MEJOR",x+134,top+16,10.8f,aqua,.61f);
        ui.text(player.best?d.stamp(player.best,true):"-",x+133,top+40,17,ice,-.24f,0,1);
    }
    if(req.paused) return;
    float center=width*.5f;
    if(float alpha=rearOverlay(req);alpha>0) {
        // Slide the opaque mirror out of sight. Cross-fading moving
        // images over the forward view makes the apex harder to read.
        float top=22-125*(1-alpha*alpha*(3-2*alpha));
        ui.rect(center-164,top,328,99,{.016f,.024f,.038f,.95f});
        ui.rear(center-161,top+3,322,92,1);
        ui.rect(center-161,top+95,322,1.7f,orange);
    }
    if(race.yellow) {
        constexpr V4 yellow{1.f,.77f,.035f,.96f};
        float top=rearOverlay(req)>0?129.f:26.f;
        ui.rect(center-142,top,284,34,yellow);
        ui.text(race.localYellow?"BANDERA AMARILLA    80 KM/H":"PRECAUCIÓN EN PISTA",center,top+22,13,{.02f,.02f,.02f,1},.64f,.5f,1);
    }
    if(req.session.weekend.strategy && !race.countdown() && !race.complete()) {
        if(player.inPit) {
            float top=height*.66f;
            ui.rect(center-194,top,388,91,ink);
            ui.rect(center-194,top,388,2,aqua);
            ui.text("BOXES    /    SERVICIO ASISTIDO",center-175,top+27,13,aqua,.75f);
            ui.text(player.serviceLeft<=0?"Esperando salida segura":spec(req.car).electric()?"Neumáticos y recarga":"Neumáticos y combustible",center-175,top+63,15.7f,ice,.18f);
            std::snprintf(buf,sizeof buf,"%.1f s",player.serviceLeft);
            ui.text(buf,center+171,top+65,24,ice,0,1,1);
        } else {
            float bx=width-241;
            float by=req.details?352.f:req.performance?68.f:25.f;
            bool compact=req.details && height<765;
            auto& range=race.range;
            bool shortFuel=range.shortOfTarget() && !player.assisted();
            bool mismatch=player.compound==Compound::soft && req.climate().film>.34f;
            bool worn=req.pose.worstWear()>.72f;
            ui.rect(bx,by,214,compact?114:167,ink);
            if(player.assisted()) {
                const char* operation=player.pitPhase==PitPhase::approach?"FRENADA":
                    player.pitPhase==PitPhase::lane?"ENTRADA":player.pitPhase==PitPhase::exit?"SALIDA":"INCORPORACIÓN";
                std::snprintf(buf,sizeof buf,"BOXES    /    %s",operation);
            }
            else if(player.callPit) std::snprintf(buf,sizeof buf,"BOXES ESTA VUELTA");
            else if(player.stops) std::snprintf(buf,sizeof buf,"PARADAS    %u",player.stops);
            else if(player.stopLap) std::snprintf(buf,sizeof buf,"BOXES    VUELTA %u",player.stopLap);
            else std::snprintf(buf,sizeof buf,race.laps>1?"1 PARADA OBLIGATORIA":"PARADA OPCIONAL");
            ui.text(buf,bx+12,by+22,13,player.callPit || player.assisted()?aqua:ice,.55f);
            if(player.assisted()) std::snprintf(buf,sizeof buf,"%s",player.pitPhase==PitPhase::merge?
                    "Prepárate para conducir":"Control automático");
            else std::snprintf(buf,sizeof buf,"%s    %s",req.padHints?"Cruceta der.":"Z",player.callPit?"Cancelar parada":"Pedir parada");
            ui.text(buf,bx+12,by+45,12,muted,.22f);
            ui.rect(bx+12,by+56,190,1,faint);
            ui.text(compoundName(player.compound),bx+12,by+77,13,ice,.12f);
            std::snprintf(buf,sizeof buf,"%s%s",player.choice==Compound::automatic?"A  /  ":"",
                          compoundName(player.fitting));
            ui.text(buf,bx+201,by+77,12.8f,aqua,.07f,1);
            if(!compact) {
                ui.text(req.padHints?"Abajo   Juego / Mantén   Datos":"F    Próximo juego",bx+12,by+101,12,muted,.21f);
                ui.rect(bx+12,by+111,190,1,faint);
                std::snprintf(buf,sizeof buf,"Alcance    %.1f km",range.metres*.001f);
                ui.text(buf,bx+12,by+132,12,shortFuel?orange:ice,.14f);
                std::snprintf(buf,sizeof buf,spec(req.car).electric()?"%.1f kWh/v":"%.1f L/v",range.perLap);
                ui.text(buf,bx+202,by+132,11.7f,muted,.06f,1);
            }
            const char* tip=req.pose.depleted(req.car)?"Avanza por inercia":range.critical()?"Ahorra hasta la meta":shortFuel?"Adelanta la parada":
                worn?"Neumáticos al límite":mismatch?"Pista mojada con lisos":nullptr;
            if(!tip || player.assisted()) {
                const char* state=race.expectedFilm>.72f?"Mojada":race.expectedFilm>.12f?"Húmeda":"Seca";
                std::snprintf(buf,sizeof buf,"Pista en 35 s    /    %s",state);
                tip=buf;
            }
            ui.text(tip,bx+12,by+(compact?100:154),12,shortFuel || worn || mismatch?orange:muted,.21f);
        }
    }
    signals(ui,req,center,race.countdown()?height*.20f:39.f,1);
    proximity(ui,req,center,height*.58f,15,width*.305f);
}
void mobileRaceHud(Painter& ui,const Request& r,const phone::Layout& l) {
    const auto& race=r.race;
    auto lap=l.box(phone::Action::times),ranking=l.box(phone::Action::replay);
    auto& player=race.entries[0];
    char buf[80];
    Display d;
    for(auto b:{lap,ranking}) {
        ui.rect(b.x,b.y,b.w,b.h,ink);
        ui.rect(b.x,b.y,b.w,1.5f,b.x==lap.x?orange:aqua);
    }
    if(auto b=l.box(phone::Action::pit);b.w) {
        ui.rect(b.x,b.y,b.w,b.h,black);
        ui.rect(b.x,b.y,b.w,1.5f,player.callPit?aqua:muted);
        const char* title=race.qualifying()?(race.qualifyingDone?"PARRILLA":"OMITIR"):
            player.assisted()?"ASISTIDO":player.callPit?"A BOXES":"BOXES";
        ui.text(title,b.x+9,b.y+18,12,player.callPit?aqua:ice,.54f);
        if(race.qualifying()) std::snprintf(buf,sizeof buf,race.qualifyingDone?"Preparando":"Salir al fondo");
        else if(player.assisted()) std::snprintf(buf,sizeof buf,player.pitPhase==PitPhase::merge?"Toma control":"Automático");
        else if(player.callPit) std::snprintf(buf,sizeof buf,"Cancelar");
        else if(player.stopLap && !player.stops) std::snprintf(buf,sizeof buf,"V%u   /   Pedir",player.stopLap);
        else std::snprintf(buf,sizeof buf,"Pedir parada");
        ui.text(buf,b.x+9,b.y+35,10.5f,muted,0);
    }
    if(race.qualifying()) {
        ui.text("CLASIFICACIÓN",lap.x+9,lap.y+17,10.4f,aqua,.49f);
        ui.text(d.stamp(race.seconds,true),lap.x+8,lap.y+41,19,ice,-.14f,0,1);
        unsigned gate=player.lastGate();
        if(gate) {
            auto split=race.qualifyingSplit(gate);
            std::snprintf(buf,sizeof buf,"P%u    S%u   /   TV",split.position,gate);
            ui.text(buf,ranking.x+9,ranking.y+17,10,aqua,.48f);
            if(split.compared()) {
                std::snprintf(buf,sizeof buf,"%+.3f s",shownGap(split.elapsed,race.entries[split.leader].atGate(gate)));
                ui.text(buf,ranking.x+9,ranking.y+39,13,split.delta>0?loss:aqua,.20f);
            } else ui.text("1er registro",ranking.x+9,ranking.y+39,12,ice,.18f);
        } else {
            ui.text("REPETICIÓN TV",ranking.x+9,ranking.y+17,10,aqua,.48f);
            const char* state=player.invalidTime?"VUELTA ANULADA":race.qualifyingDone?"COMPLETADA":
                race.formation?"SALIDA":"VUELTA LANZADA";
            ui.text(state,ranking.x+9,ranking.y+39,12,player.invalidTime?loss:ice,.38f);
        }
        return;
    }
    std::snprintf(buf,sizeof buf,"P%u",race.position);
    ui.text(buf,lap.x+8,lap.y+34,25,ice,-.26f,0,1);
    std::snprintf(buf,sizeof buf,"VUELTA   %u / %u",player.lap,race.laps);
    if(r.session.weekend.strategy && !race.countdown() && !r.duel.active)
        std::snprintf(buf,sizeof buf,"V%u/%u   %s",player.lap,race.laps,compoundName(player.fitting));
    ui.text(buf,lap.x+55,lap.y+18,std::min(10.6f,(lap.w-65)/ui.measure(buf,1.f,.02f)),aqua,.18f);
    ui.text(d.stamp(std::max(0.,race.seconds),true),lap.x+54,lap.y+40,16,ice,0,0,1);
    unsigned row=race.position>1?race.position-2:1;
    unsigned id=race.order[row];
    ui.text(race.position==1?"DETRÁS":"DELANTE",ranking.x+10,ranking.y+17,10.5f,aqua,.58f);
    if(!r.duel.active) ui.text("TV",ranking.x+ranking.w-9,ranking.y+17,11.5f,orange,.61f,1);
    ui.rect(ranking.x+10,ranking.y+25,3,17,driverColor(id));
    auto name=r.duel.active?r.duel.rival.c_str():entrants[id].name;
    ui.text(name,ranking.x+18,ranking.y+39,std::min(14.6f,(ranking.w-76)/std::max(1.f,ui.measure(name,1.f,0))),ice,-.11f);
    gapLabel(buf,race.entries[id],player,true);
    ui.text(buf,ranking.x+ranking.w-9,ranking.y+39,13,muted,-.2f,1);
    float cx=l.left+l.w/2;
    float wear=r.pose.worstWear();
    if(race.yellow) {
        constexpr V4 gold{1,.77f,.035f,1};
        ui.rect(ranking.x,ranking.y+55,ranking.w,25,gold);
        ui.text(race.localYellow?"AMARILLA   80 KM/H":"PRECAUCIÓN",ranking.x+8,ranking.y+72,11,ink,.26f);
    } else if(!r.duel.active) {
        bool ev=spec(r.car).electric();
        std::snprintf(buf,sizeof buf,ev?"%.0f%%    /    GOMA %.0f%%":"%.1f L    /    GOMA %.0f%%",
                      ev?r.pose.battery*100:r.pose.fuelL,100*(1-wear));
        ui.rect(ranking.x,ranking.y+55,ranking.w,21,ink);
        bool low=race.range.shortOfTarget();
        if(low && !player.assisted() && !r.pose.depleted(r.car)) std::snprintf(buf,sizeof buf,"%.1f km  /  %s",race.range.metres*.001f,
            race.range.critical() || !r.session.weekend.strategy?"Ahorrar":"A boxes");
        ui.text(buf,ranking.x+8,ranking.y+69,10.1f,wear>.75f || low?orange:ice,.22f);
    }
    signals(ui,r,cx,l.top+52,.68f);
    proximity(ui,r,cx,l.top+l.h*.53f,12,l.w*.335f);
}
unsigned serviceHud(std::span<OverlayVertex> vertices,const Atlas& atlas,const Request& r) {
    GarageCanvas canvas(r.width,r.height,r.touch.screen);
    Painter ui{vertices,atlas,canvas.scale};
    const auto& field=r.race;
    const auto& mine=field.entries[0];
    float x=canvas.x+32,top=canvas.y+27,cx=canvas.x+.5f*canvas.w;
    float bottom=canvas.y+canvas.h-22;
    float remaining=float(mine.serviceLeft),duration=float(mine.serviceTotal),elapsed=duration-remaining;
    unsigned step=elapsed<1.35f?0:elapsed<5.85f?1:elapsed<9.7f?2:remaining>2?3:4;
    constexpr const char* phase[]{"Elevación","Retirada de ruedas","Montaje y apriete","Comprobaciones","Salida"};
    const char* task=remaining<=0?"Esperando pista libre":phase[step];
    char line[96];
    ui.rect(x,top,255,49,ink);
    ui.rect(x,top,5,49,orange);
    ui.text("P",x+18,top+34,20,orange,0,0,1);
    std::snprintf(line,sizeof line,"%u",field.position);
    ui.text(line,x+32,top+35,26,ice,.08f,0,1);
    ui.rect(x+71,top+9,1,31,faint);
    ui.text("EN BOXES",x+87,top+20,12,aqua,1.1f);
    std::snprintf(line,sizeof line,"Vuelta %u de %u",mine.lap,field.laps);
    ui.text(line,x+87,top+38,13.8f,ice,.18f);
    if(r.touch.screen) {
        phone::Layout controls(r.touch.screen,phone::Page::drive,r.mobileControls());
        auto b=controls.box(phone::Action::pause);
        float factor=float(r.width)/r.touch.screen.width/canvas.scale;
        ui.rect(b.x*factor,b.y*factor,b.w*factor,b.h*factor,ink);
        for(float side:{-1.f,1.f}) ui.rect((b.x+b.w*.5f+4*side-1.8f)*factor,
            (b.y+16)*factor,3.6f*factor,15*factor,ice);
    }
    float y=bottom-84;
    ui.gradient(cx-388,y,776,84,V4{.017f,.036f,.056f,.97f},V4{.026f,.048f,.067f,.96f});
    ui.rect(cx-388,y,5,84,remaining<=2?orange:aqua);
    std::snprintf(line,sizeof line,"PARADA   %02u",mine.stops+1);
    ui.text(line,cx-364,y+28,12,muted,1.23f);
    ui.text(task,cx-365,y+60,22,ice,-.24f,0,1);
    ui.rect(cx-88,y+16,1,52,faint);
    const auto& setup=r.session.setup;
    const char* energy=spec(r.car).electric()?"100 %":"48 L";
    if(setup.tune.rearPressure)
        std::snprintf(line,sizeof line,"%s   /   %d / %d kPa   /   %s",compoundName(mine.fitting),setup.cold(0),setup.cold(2),energy);
    else std::snprintf(line,sizeof line,"%s    /    %u kPa    /    %s",compoundName(mine.fitting),setup.pressure,energy);
    ui.text(line,cx-62,y+32,std::min(15.f,264.f/ui.measure(line,1.f,0)),ice,.08f);
    for(unsigned i=0;i<5;++i) {
        float pos=cx-62+54*i;
        ui.rect(pos,y+51,49,5,i<step?aqua:i==step?orange:faint);
    }
    ui.rect(cx+226,y+16,1,52,faint);
    ui.text(remaining<=1.2f?"PREPÁRATE":"RESTANTE",cx+363,y+26,11.7f,remaining<=1.2f?orange:muted,1.2f,1);
    std::snprintf(line,sizeof line,"%.1f s",remaining);
    ui.text(line,cx+364,y+62,29,ice,0,1,1);
    return ui.count;
}
unsigned duelDialog(std::span<OverlayVertex> vertices,const Atlas& atlas,const Request& req) {
    float scale=hudScale(req.width,req.height);
    Painter ui{vertices,atlas,scale};
    auto& live=req.duel;
    float cx=req.width/(2*scale),cy=req.height/(2*scale);
    bool touch=bool(req.touch.screen),pad=req.padHints;
    const char* title=live.leaving?"¿Abandonar el duelo?":!live.error.empty()?"Conexión interrumpida":
                       live.outcome>0?"Victoria":live.outcome<0?"Derrota":"Empate";
    auto tint=live.leaving || !live.error.empty()?orange:live.outcome<0?loss:aqua;
    ui.rect(0,0,2*cx,2*cy,V4{.01f,.017f,.036f,.40f});
    ui.rect(cx-282,cy-148,564,278,ink);
    ui.rect(cx-282,cy-148,564,4,tint);
    auto titleBar=live.friendly?"AUTÓDROMO     /     AMISTOSO":!live.finished?"AUTÓDROMO     /     DUELO EN VIVO":
                  live.eligible?"AUTÓDROMO     /     DUELO PUNTUABLE":"AUTÓDROMO     /     SIN CAMBIO DE ELO";
    ui.text(titleBar,cx,cy-114,13,tint,1.23f,.5f);
    ui.text(title,cx,cy-66,31,ice,.04f,.5f,1);
    Display clock;
    const auto& player=req.race.entries[0];
    std::string summary,detail;
    if(live.leaving) {
        summary="Tu rival seguirá en pista hasta que confirmes.";
        detail=live.friendly?"Salir de la sala termina la carrera.":"Si abandonas, perderás 10 puntos de deportividad.";
    } else if(!live.error.empty()) {
        summary=live.error;
        detail=live.friendly?"Pide al anfitrión que abra otra sala.":"Consulta la clasificación para ver tu saldo actualizado.";
    } else {
        summary=live.opponentLeft?"El rival se retiró":live.forfeit?"Retirada":
                player.finish?std::string("Tu tiempo    ")+clock.stamp(player.finish,true):"Sin tiempo de llegada";
        char line[144];
        std::snprintf(line,sizeof line,"%s    /    Elo  %u (%+d)    /    Deportividad  %u (%+d)",
                      live.rival.c_str(),live.skill,live.change,live.rating,live.conduct);
        detail=live.friendly?live.rival+"    /    Duelo sin puntos":line;
    }
    ui.text(summary,cx,cy-22,18,ice,.07f,.5f);
    ui.text(detail,cx,cy+14,std::min(16.f,498/std::max(1.f,ui.measure(detail,1,0))),muted,0,.5f);
    if(live.leaving) {
        ui.rect(cx-260,cy+50,255,58,aqua);
        ui.rect(cx+5,cy+50,255,58,black);
        ui.text(touch?"Seguir":pad?"B    Seguir":"P    Seguir",cx-132,cy+85,18,ink,0,.5f,1);
        ui.text(touch?"Abandonar":pad?"A    Abandonar":"Enter    Abandonar",cx+132,cy+85,17,ice,0,.5f,1);
    } else if(live.hasReplay) {
        ui.rect(cx-260,cy+50,255,58,V4{.039f,.083f,.116f,1});
        ui.rect(cx+5,cy+50,255,58,orange);
        ui.text(touch?"Repetición":pad?"Y    Repetición":"E    Repetición",cx-132,cy+85,17,ice,0,.5f,1);
        ui.text(touch?"Garaje":pad?"A    Garaje":"Enter    Garaje",cx+132,cy+85,18,ink,0,.5f,1);
    } else {
        ui.rect(cx-260,cy+50,520,58,orange);
        ui.text(touch?"Volver al garaje":pad?"A    Garaje":"Enter    Volver al garaje",cx,cy+85,18,ink,0,.5f,1);
    }
    return ui.count;
}
unsigned inspection(std::span<OverlayVertex> vertices,const Atlas& atlas,const Request& r) {
    InspectionLayout l(r.width,r.height);
    Painter ui{vertices,atlas,l.scale};
    const auto& d=r.pose.damage;
    const auto& model=spec(r.car);
    const float x=l.x+34,y=l.top,panel=l.panelX,right=panel+310;
    char buf[92];
    emblem(ui,x,y+24,24,orange);
    ui.text("INSPECCIÓN",x+51,y+48,27,ice,.64f,0,1);
    std::snprintf(buf,sizeof buf,"/    %s",model.title);
    ui.text(buf,x+256,y+48,22,muted,.48f);
    if(float peak=r.pose.strike.peakDeltaV;peak>0.f) {
        std::snprintf(buf,sizeof buf,"Cambio de velocidad máx. al chocar    %.1f km/h",peak*3.6f);
        ui.text(buf,panel-29,y+46,14.3f,ice,.09f,1);
    }
    ui.rect(x,y+73,panel-x-28,1,faint);
    bool flat=false;
    for(int i=0;i<4;++i) flat|=d.punctured(i);
    auto status=d.wrecked()?"FUERA DE CARRERA":flat?"PINCHAZO":d.peak()>0?"DAÑOS DETECTADOS":"SIN DAÑOS";
    if(d.wrecked() && !r.race.active()) status="FIN DE LA TANDA";
    ui.text(status,x,y+109,15,d.wrecked() || flat?loss:d.peak()>0?orange:gain,.92f);
    if(d.wrecked()) ui.text("El auto necesita reparación. Reinicia la sesión para volver a conducir.",x,y+136,15,ice,.11f);
    else if(flat) ui.text("El neumático dañado reduce el agarre y aumenta la resistencia al avance.",x,y+136,15,ice,.11f);
    ui.rect(panel,y+5,342,615,V4{.023f,.038f,.062f,.926f});
    ui.rect(panel,y+5,342,3,d.wrecked()?orange:aqua);
    auto heading=[&](float dy,const char* title) {
        ui.text(title,panel+26,y+dy,13.4f,aqua,1.13f);
        ui.rect(panel+26,y+dy+12,284,.9f,faint);
    };
    auto row=[&](float dy,const char* label,float damage,bool punctured=false) {
        V4 tone=punctured || damage>.68f?loss:damage>.04f?orange:ice;
        ui.text(label,panel+26,y+dy,15.4f,ice,.07f);
        if(punctured) std::snprintf(buf,sizeof buf,"Pinchazo");
        else if(damage>0.f && damage<.005f) std::snprintf(buf,sizeof buf,"<1%%");
        else std::snprintf(buf,sizeof buf,"%.0f%%",damage*100);
        ui.text(buf,right,y+dy,15.2f,tone,.21f,1);
        ui.rect(panel+26,y+dy+8,284,3,V4{.16f,.22f,.31f,.76f});
        if(damage>0) ui.rect(panel+26,y+dy+8,std::max(1.f,284*damage),3,tone);
    };
    heading(44,"DAÑO POR ZONA");
    row(89,"Frontal",d.front);
    row(130,"Trasera",d.rear);
    row(171,"Lateral izquierdo",d.left);
    row(212,"Lateral derecho",d.right);
    heading(263,"RUEDAS");
    ui.text("Goma",panel+160,y+263,13.2f,muted,.15f,1);
    ui.text("Disco",panel+222,y+263,13.2f,muted,.15f,1);
    ui.text("Daño",right,y+263,13.2f,muted,.15f,1);
    constexpr const char* tires[]={"Del. izq.","Del. der.","Tras. izq.","Tras. der."};
    for(int i=0;i<4;++i) {
        auto& wheel=r.pose.wheels[i];
        float dy=307+41*i;
        row(dy,tires[i],d.tires[i],d.punctured(i));
        auto temperature=[&](float dx,float temp,bool fading) {
            std::snprintf(buf,sizeof buf,"%.0f °C",temp);
            ui.text(buf,panel+dx,y+dy,13.6f,fading?loss:muted,.04f,1);
        };
        temperature(160,wheel.tireC,WheelHeat::grip(wheel.tireC)<1.f);
        temperature(222,wheel.brakeC,WheelHeat::fade(wheel.brakeC)>0.f);
    }
    heading(479,"EFECTO EN EL AUTO");
    auto effect=[&](float dy,const char* label,float value) {
        ui.text(label,panel+26,y+dy,15.4f,muted,.09f);
        std::snprintf(buf,sizeof buf,std::abs(value)<.0005f?"0%%":"%+.1f%%",value*100.f);
        ui.text(buf,right,y+dy,16.1f,std::abs(value)>.0005f?loss:ice,.06f,1);
    };
    effect(524,"Par disponible",-d.drive);
    effect(557,"Carga aerodinámica",d.frontDownforceFactor()+d.rearDownforceFactor()-1.f);
    effect(590,"Arrastre aerodinámico",d.extraDragArea()/model.dragArea);
    auto b=l.back;
    ui.rect(b.x,b.y,b.w,b.h,V4{.119f,.155f,.198f,1});
    ui.text(r.padHints?"B    VOLVER":"J    VOLVER",b.x+b.w*.5f,b.y+38,16,ice,.79f,.5f);
    ui.text(r.padHints?"IZQ / DER   GIRAR AUTO":"Gira el auto con las flechas o arrastra con el mouse",panel-30,b.y+37,
            14.2f,muted,.11f,1);
    return ui.count;
}
unsigned podiumHud(std::span<OverlayVertex> vertices,const Atlas& atlas,const Request& r,const Track& track) {
    ResultsLayout layout(r.width,r.height,r.touch.screen);
    Painter ui{vertices,atlas,layout.scale};
    float w=r.width/layout.scale,h=r.height/layout.scale,t=r.ceremony;
    float left=layout.x+30,right=layout.x+layout.w-30,top=layout.y+22;
    constexpr V4 gold{1,.78f,.38f,1},silver{.79f,.92f,1,1},bronze{.973f,.569f,.363f,1};
    constexpr V4 awards[]{gold,silver,bronze};
    V4 panelInk{.024f,.036f,.066f,.956f};
    V4 none{.014f,.019f,.034f,0};
    ui.gradient(0,0,w,top+116,{.014f,.019f,.034f,.82f},none,true);
    ui.gradient(0,h-155,w,155,none,{.014f,.019f,.034f,.82f},true);
    emblem(ui,left,top+1,22,gold);
    ui.text(track.name(),left+48,top+19,19.5f,ice,.55f,0,1);
    const auto& event=r.session.event;
    char line[160];
    if(event.series()) std::snprintf(line,sizeof line,"%s    /    Fecha %u",event.title(),event.round+1);
    else std::snprintf(line,sizeof line,"%s    /    %s",r.session.difficulty(),r.session.lineup());
    ui.text(line,left+47,top+42,14.75f,muted,.18f);
    if(!r.program) {
        ui.text(r.touch.screen?"TOCA PARA OMITIR":r.padHints?"A    OMITIR":"ENTER    OMITIR",right,top+19,13.1f,muted,.67f,1);
        ui.rect(right-116,top+30,116,2,{.23f,.273f,.324f,.64f});
        ui.rect(right-116,top+30,116*saturate(t/Request::ceremonyLength),2,gold);
    }
    auto title=[&](unsigned place,float x,float y,float width,bool large) {
        unsigned id=r.race.order[place];
        auto name=id?entrants.at(id).name:r.driver[0]?r.driver.data():"Tú";
        auto car=id?r.race.entries[id].model:r.car;
        auto color=awards[place];
        auto number=id?entrants[id].number:r.session.paint.number;
        auto sponsor=id?(id-1)%3+1:r.session.sponsor;
        float ph=large?83:64,d=large?79:59;
        ui.rect(x,y,width,ph,panelInk);
        ui.rect(x,y,d,ph,color);
        ui.rect(x+d,y,width-d,2,color);
        std::snprintf(line,sizeof line,"%u",place+1);
        ui.text(line,x+d*.5f-1,y+ph*.735f,ph*.676f,panelInk,0,.5f,1);
        float l=x+d+14;
        float maximum=width-d-29;
        auto fitted=[&](const char* text,float baseline,float size,V4 tint,int font) {
            float fit=std::min(size,maximum/std::max(.1f,ui.measure(text,1,0,font)));
            ui.text(text,l,baseline,fit,tint,0,0,font);
        };
        fitted(name,y+ph*.51f,large?32.f:24.f,id?ice:gold,1);
        std::snprintf(line,sizeof line,"#%02u    %s    /    %s",number,spec(car).name,sponsors.at(sponsor).team);
        fitted(line,y+ph*.839f,large?18.f:14.f,muted,0);
    };
    auto smooth=[](float v){float u=saturate(v);return u*u*(3-2*u);};
    float base=layout.y+layout.h-23;
    if(t<5.63f) {
        float offset=(1-smooth((t-.1f)*2.5f))*540+smooth((t-5.06f)*2.04f)*540;
        float x=left-offset,y=base-83;
        title(0,x,y,415,true);
        ui.rect(x,y-28,218,28,gold);
        ui.text("GANADOR DE LA CARRERA",x+13,y-8,13.5f,panelInk,.66f,0,1);
    } else {
        float width=std::min(347.f,(right-left-24)/3.f);
        constexpr unsigned order[]{1,0,2};
        for(unsigned i=0;i<3;++i) {
            float delay=(1-smooth((t-5.63f-.103f*i)*2.69f))*141.f;
            float x=.5f*(left+right)+(float(i)-1)*(width+9)-.5f*width;
            title(order[i],x,base-64+delay,width,false);
        }
        auto& sport=r.race.sport;
        if(sport.seriesBonus && sport.rank==1) {
            ui.rect(left,top+57,249,31,gold);
            ui.text("TÍTULO DE CAMPEONATO",left+14,top+79,15.7f,panelInk,.66f,0,1);
        }
    }
    float fade=std::max(1-smooth(t*3.57f),smooth((t-(Request::ceremonyLength-.34f))/.34f));
    if(fade>0) ui.rect(0,0,w,h,{.008f,.011f,.02f,fade});
    return ui.count;
}

unsigned results(std::span<OverlayVertex> vertices,const Atlas& atlas,const Request& r,const Track& track) {
    ResultsLayout layout(r.width,r.height,r.touch.screen);
    Painter ui{vertices,atlas,layout.scale};
    auto& race=r.race;
    float x=layout.home.x,y=layout.home.y-496;
    constexpr float w=878;
    Display d;
    char buf[128];
    const auto& player=race.entries[0];
    bool retired=r.retired || player.retired;
    bool empty=player.depleted || (r.retired && !r.pose.damage.wrecked() && r.pose.depleted(r.car));
    bool pending=race.pending();
    bool corrected=std::ranges::any_of(race.entries,[](const RaceEntry& e){return e.penalty>0;});
    // Behind the provisional table the player has stopped at the stripe.
    // Hide the simulation while the remaining drivers are crossing it.
    if(pending) ui.gradient(0,0,r.width/layout.scale,r.height/layout.scale,
                            {.014f,.034f,.053f,1},{.003f,.008f,.014f,1},true);
    else ui.rect(0,0,r.width/layout.scale,r.height/layout.scale,{.009f,.018f,.029f,r.retired?.24f:.75f});
    ui.rect(x-28,y-24,w+56,r.retired?165:627,{.017f,.026f,.039f,.96f});
    emblem(ui,x,y+3,23,orange);
    ui.text(pending?"RESULTADO PROVISIONAL":empty?(spec(r.car).electric()?"BATERÍA AGOTADA":"SIN COMBUSTIBLE"):retired?"DAÑOS CRÍTICOS":
            race.position==1?"VICTORIA":"FIN DE CARRERA",x+49,y+26,26,ice,.49f,0,1);
    if(r.onPodium()) {
        auto b=layout.podium;
        ui.rect(b.x,b.y,b.w,b.h,{.212f,.168f,.104f,1});
        ui.text(r.touch.screen?"VER PODIO":r.padHints?"RB    PODIO":"C    VER PODIO",b.x+b.w*.5f,b.y+26,
                14.8f,{1,.763f,.314f,1},.53f,.5f,1);
    }
    std::snprintf(buf,sizeof buf,"%s   /   %s",track.name(),spec(r.car).title);
    ui.text(buf,x+w,y+25,16.6f,muted,.68f,1);
    ui.rect(x,y+45,w,1,faint);
    if(r.retired) {
        ui.text("Fin de la tanda",x,y+82,22,orange,.26f);
        ui.text(empty?"Reinicia la sesión para reponer energía o ajusta la carga en el taller.":
                "El auto no puede seguir. Reinicia la sesión para salir con el auto reparado.",x,y+116,18,muted);
    } else {
        std::snprintf(buf,sizeof buf,"%u %s    /    %s    /    %s    /    %s",race.laps,race.laps==1?"vuelta":"vueltas",
                      r.session.difficulty(),r.session.lineup(),r.session.changing()?"Clima dinámico":weatherTitle(r.session.weather));
        ui.text(buf,x,y+79,17,aqua,.12f);
        if(pending) std::snprintf(buf,sizeof buf,"Cruce   %s    /    +%.1f s",d.stamp(player.crossing,true),player.penalty);
        else if(retired) std::snprintf(buf,sizeof buf,empty?"Abandono por falta de energía":"Abandono por daños");
        else if(race.saving) std::snprintf(buf,sizeof buf,"Guardando la recompensa...");
        else if(race.saveFailed) std::snprintf(buf,sizeof buf,"No se pudo guardar la recompensa");
        else if(race.reward.credits)
            std::snprintf(buf,sizeof buf,"%s+%u CR    /    +%u REP",race.clean?"Carrera limpia    ":
                          race.cutAt>0 || race.wrongWayAt>0?"Sin bono limpio    ":"",race.reward.credits,race.reward.reputation);
        else std::snprintf(buf,sizeof buf,"%s",corrected?"Tiempos con sanciones":"Clasificación al cruzar la meta");
        ui.text(buf,x+w,y+79,17.6f,pending?orange:race.saveFailed || retired?loss:race.reward.credits?gain:ice,.18f,1);
        ui.text("POS.",x+10,y+122,13.8f,muted,.44f);
        ui.text("PILOTO",x+122,y+122,13.8f,muted,.58f);
        ui.text("MEJOR VUELTA",x+588,y+122,13.8f,muted,.58f,1);
        if(corrected) ui.text("SANCIÓN",x+693,y+122,13.8f,muted,.58f,1);
        ui.text(corrected?"TOTAL / RESTANTE":"TIEMPO / RESTANTE",x+w-17,y+122,13.8f,muted,.58f,1);
        const auto& sport=race.sport;
        float spacing=sport.active()?45.f:55.f;
        if(!corrected && r.session.weekend.strategy)
            ui.text("BOXES",x+693,y+122,13.8f,muted,.58f,1);
        double fastest=0;
        for(auto& entry:race.entries) if(entry.best && (!fastest || entry.best<fastest)) fastest=entry.best;
        for(unsigned i=0;i<fieldSize;++i) {
            auto id=race.order[i];
            auto& entry=race.entries[id];
            float top=y+136+i*spacing,mid=top+(spacing-55)*.5f;
            ui.rect(x,top,w,spacing-3,id?V4{.086f,.115f,.165f,.85f}:V4{.96f,.322f,.074f,.96f});
            V4 text=id?ice:V4{.022f,.031f,.044f,1};
            ui.rect(x,top,5,spacing-3,id?driverColor(id):ice);
            if(entry.retired) std::snprintf(buf,sizeof buf,"-");
            else std::snprintf(buf,sizeof buf,"%u",i+1);
            ui.text(buf,x+26,mid+35,24,text,.4f,.5f,1);
            std::snprintf(buf,sizeof buf,"%02u",id?entrants[id].number:r.session.paint.number);
            ui.text(buf,x+83,mid+34,17,id?muted:text,.28f,.5f);
            auto name=id?entrants[id].name:r.driver[0]?r.driver.data():"Tú";
            ui.text(name,x+122,mid+34,std::min(21.f,(race.mixed?162:270)/ui.measure(name,1,0)),text,0);
            if(race.mixed) ui.text(spec(entry.model).name,x+400,mid+33,15,id?muted:text,0,1);
            if(entry.best && entry.best==fastest) ui.circle({x+433,mid+26},4.8f,id?aqua:text);
            ui.text(entry.best?d.stamp(entry.best,true):"-",x+588,mid+34,20.8f,
                    id && entry.best==fastest?aqua:text,-.2f,1,1);
            if(entry.penalty>0) {
                std::snprintf(buf,sizeof buf,"+%.1f s",entry.penalty);
                ui.text(buf,x+693,mid+33,16.5f,id?orange:text,.04f,1);
            } else if(!corrected && r.session.weekend.strategy) {
                std::snprintf(buf,sizeof buf,"%u",entry.stops);
                ui.text(buf,x+693,mid+33,16.5f,id?muted:text,.04f,1);
            }
            if(entry.retired) std::snprintf(buf,sizeof buf,"Abandono");
            else if(entry.finish) std::snprintf(buf,sizeof buf,"%s",d.stamp(entry.finish,true));
            else if(race.laps*track.length()-entry.progress<.5f) std::snprintf(buf,sizeof buf,"<1 m");
            else std::snprintf(buf,sizeof buf,"%.0f m",race.laps*track.length()-entry.progress);
            ui.text(buf,x+w-17,mid+34,21.6f,text,-.22f,1,entry.finish?1:0);
        }
        if(sport.active()) {
            const float top=y+410;
            ui.rect(x,top,w,53,{.034f,.093f,.123f,1});
            ui.rect(x,top,4,53,aqua);
            auto metric=[&](float dx,const char* label,const char* value,V4 color) {
                ui.text(label,x+dx,top+18,11.6f,muted,.62f);
                float available=dx==16?266:dx==296?185:dx==503?111:216;
                ui.text(value,x+dx,top+41,std::min(17.f,available/ui.measure(value,1,.003f)),color,.04f);
            };
            if(sport.season) {
                std::snprintf(buf,sizeof buf,"%s   /   T%u",r.session.event.title(),sport.season);
                metric(16,r.session.event.round==2?"CLASIFICACIÓN FINAL":"CLASIFICACIÓN GENERAL",buf,ice);
                std::snprintf(buf,sizeof buf,"P%u     %u pts   (+%u)",sport.rank,sport.total,sport.points);
                metric(296,"POSICIÓN Y PUNTOS",buf,aqua);
                if(sport.seriesBonus) {
                    std::snprintf(buf,sizeof buf,"+%u CR",sport.seriesBonus);
                    metric(503,sport.rank==1?"CAMPEÓN":"PREMIO",buf,orange);
                }
            }
            if(sport.team) {
                auto& sponsor=sponsors.at(sport.team);
                if(sport.remaining) std::snprintf(buf,sizeof buf,"%s    /    Quedan %u",sponsor.brand,sport.remaining);
                else std::snprintf(buf,sizeof buf,"%s    /    Fin de contrato",sponsor.brand);
                metric(sport.season?638:16,sponsor.team,buf,ice);
                std::snprintf(buf,sizeof buf,"+%u CR",sport.sponsorBonus);
                ui.text(buf,x+w-14,top+18,13.1f,sport.sponsorBonus?gain:muted,.05f,1);
                if(!sport.season) metric(312,"OBJETIVO DEL CONTRATO",sponsor.goal,sport.sponsorBonus?gain:muted);
            }
        }
        if(race.reward.reputation && race.reputationAfter) {
            // A receipt contains the balance at commit. Another profile or
            // a later payment must not change this finish's promotion.
            Career earned{.reputation=*race.reputationAfter};
            auto before=earned.reputation-race.reward.reputation;
            unsigned floor=earned.rankFloor(),next=earned.nextRank();
            bool promoted=before<floor;
            V4 highlight=promoted || !next?V4{1.f,.73f,.24f,1.f}:aqua;
            std::snprintf(buf,sizeof buf,"%s%s",promoted?"Ascenso a ":"",earned.rank());
            ui.text(buf,x+4,y+484,15.4f,highlight,.22f);
            if(next) std::snprintf(buf,sizeof buf,"%u / %u REP    /    %s",unsigned(earned.reputation),next,earned.nextRankName());
            else std::snprintf(buf,sizeof buf,"%lld REP    /    Rango máximo",static_cast<long long>(earned.reputation));
            ui.text(buf,x+w-4,y+484,std::min(14.1f,238.f/ui.measure(buf,1,0)),muted,.18f,1);
            auto portion=[&](std::int64_t balance) {
                return next?saturate(float(balance-floor)/(next-floor)):1.f;
            };
            constexpr float span=390.f;
            ui.rect(x+223,y+476,span,5,faint);
            ui.rect(x+223,y+476,span*portion(earned.reputation),5,highlight);
            if(!promoted && next) ui.rect(x+223,y+476,span*portion(before),5,{.14f,.55f,.54f,1});
        }
    }
    if(pending) {
        double left=std::max(0.,player.finish-race.seconds);
        float done=saturate(float(1-left/std::max(.1,player.penalty)));
        ui.rect(x,y+496,w,82,V4{.042f,.075f,.107f,1});
        ui.rect(x,y+496,w*done,3,orange);
        ui.text(r.paused?"En pausa":"Esperando a los demás pilotos",x+18,y+545,20,ice,.32f);
        auto resume=r.touch.screen?"CONTINUAR":r.padHints?"MENÚ    CONTINUAR":"P    CONTINUAR";
        std::snprintf(buf,sizeof buf,"Hasta %.1f s",std::ceil(left*10)*.1);
        ui.text(r.paused?resume:buf,x+w-18,y+545,20,r.paused?orange:aqua,.25f,1);
        return ui.count;
    }
    if(r.touch.screen) {
        auto b=layout.inspect;
        ui.rect(b.x,b.y,b.w,b.h,V4{.068f,.127f,.167f,1});
        ui.text("REPETICIÓN TV",b.x+b.w*.5f,b.y+49,18,aqua,.46f,.5f);
    } else {
        auto b=layout.inspect;
        ui.rect(b.x,b.y,b.w,b.h,V4{.068f,.127f,.167f,1});
        ui.text(r.padHints?"ABAJO   INSPECCIÓN":"J    INSPECCIÓN",b.x+b.w*.5f,b.y+28,14,aqua,.45f,.5f);
        ui.rect(b.x+14,b.y+b.h*.5f,b.w-28,1,faint);
        ui.text(r.padHints?"Y    REPETICIÓN TV":"E    REPETICIÓN TV",b.x+b.w*.5f,b.y+65,14,ice,.45f,.5f);
    }
    for(bool repeat:{false,true}) {
        auto b=repeat?layout.retry:layout.home;
        ui.rect(b.x,b.y,b.w,b.h,repeat?orange:V4{.127f,.16f,.218f,1});
        auto label=repeat?r.touch.screen?"REINICIAR":r.padHints?"A    REINICIAR":"ENTER    REINICIAR":
                          r.touch.screen?"GARAJE":"B    GARAJE";
        ui.text(label,b.x+b.w*.5f,b.y+49,19,repeat?V4{.01f,.02f,.03f,1}:ice,.46f,.5f);
    }
    return ui.count;
}
}
