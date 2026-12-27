#include "RaceHud.hpp"
#include "GarageLayout.hpp"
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
    if(race.countdown()) {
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
    for(auto& car:r.race.opponents) {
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
    ui.rect(x,y,w,85,ink);
    ui.rect(x,y,3,85,orange);
    ui.text("POSICIÓN",x+14,y+21,10.9f,muted,.89f);
    std::snprintf(buf,sizeof buf,"%u",race.position);
    ui.text(buf,x+12,y+67,45,ice,0,0,1);
    std::snprintf(buf,sizeof buf,"/ %u",fieldSize);
    ui.text(buf,x+48,y+65,17,muted,.38f);
    ui.rect(x+86,y+12,1,61,faint);
    std::snprintf(buf,sizeof buf,"VUELTA   %u / %u",player.lap,race.laps);
    ui.text(buf,x+101,y+27,14,aqua,.64f);
    ui.text(d.stamp(std::max(0.,race.seconds),true),x+100,y+60,24,ice,-.41f,0,1);
    auto left=y+89;
    ui.rect(x,left,w,fieldSize*24,{.012f,.02f,.034f,.76f});
    for(unsigned k=0;k<fieldSize;++k) {
        unsigned id=race.order[k];
        auto& e=race.entries[id];
        float row=left+24*k;
        if(!id) ui.rect(x,row,w,24,V4{1,.36f,.075f,.25f});
        ui.rect(x+4,row+3,3.4f,18,id?driverColor(id):orange);
        std::snprintf(buf,sizeof buf,"%u",k+1);
        ui.text(buf,x+14,row+17,13.2f,ice,.1f);
        auto name=id?entrants[id].name:req.driver[0]?req.driver.data():"Tú";
        ui.text(name,x+39,row+17,std::min(13.7f,113/ui.measure(name,1,0)),id?ice:orange,0);
        if(!id && e.penalty>0) std::snprintf(buf,sizeof buf,"+%.1f s",e.penalty);
        else if(!id) std::snprintf(buf,sizeof buf,"#%02u",entrants[id].number);
        else gapLabel(buf,e,player,false);
        ui.text(buf,x+w-10,row+17,12.5f,id?muted:ice,.21f,1);
    }
    if(player.last>0) {
        float top=left+fieldSize*24+4;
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
    std::snprintf(buf,sizeof buf,"P%u",race.position);
    ui.text(buf,lap.x+8,lap.y+34,25,ice,-.26f,0,1);
    std::snprintf(buf,sizeof buf,"VUELTA   %u / %u",player.lap,race.laps);
    ui.text(buf,lap.x+55,lap.y+18,10.6f,aqua,.43f);
    ui.text(d.stamp(std::max(0.,race.seconds),true),lap.x+54,lap.y+40,16,ice,0,0,1);
    unsigned row=race.position>1?race.position-2:1;
    unsigned id=race.order[row];
    ui.text(race.position==1?"DETRÁS":"DELANTE",ranking.x+10,ranking.y+17,10.5f,aqua,.58f);
    ui.rect(ranking.x+10,ranking.y+25,3,17,driverColor(id));
    ui.text(entrants[id].name,ranking.x+18,ranking.y+39,14.6f,ice,-.11f);
    gapLabel(buf,race.entries[id],player,true);
    ui.text(buf,ranking.x+ranking.w-9,ranking.y+39,13,muted,-.2f,1);
    float cx=l.left+l.w/2;
    signals(ui,r,cx,l.top+52,.68f);
    proximity(ui,r,cx,l.top+l.h*.53f,12,l.w*.335f);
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
    bool pending=race.pending();
    bool corrected=std::ranges::any_of(race.entries,[](const RaceEntry& e){return e.penalty>0;});
    // Behind the provisional table the player has stopped at the stripe.
    // Hide the simulation while the remaining drivers are crossing it.
    if(pending) ui.gradient(0,0,r.width/layout.scale,r.height/layout.scale,
                            {.014f,.034f,.053f,1},{.003f,.008f,.014f,1},true);
    else ui.rect(0,0,r.width/layout.scale,r.height/layout.scale,{.009f,.018f,.029f,r.retired?.24f:.75f});
    ui.rect(x-28,y-24,w+56,r.retired?165:627,{.017f,.026f,.039f,.96f});
    emblem(ui,x,y+3,23,orange);
    ui.text(pending?"RESULTADO PROVISIONAL":retired?"DAÑOS CRÍTICOS":
            race.position==1?"VICTORIA":"FIN DE CARRERA",x+49,y+26,26,ice,.49f,0,1);
    std::snprintf(buf,sizeof buf,"%s   /   %s",track.name(),spec(r.car).title);
    ui.text(buf,x+w,y+25,16.6f,muted,.68f,1);
    ui.rect(x,y+45,w,1,faint);
    if(r.retired) {
        ui.text("Fin de la tanda",x,y+82,22,orange,.26f);
        ui.text("El auto no puede seguir. Reinicia la sesión para salir con el auto reparado.",x,y+116,18,muted);
    } else {
        std::snprintf(buf,sizeof buf,"%u %s    /    %s    /    %s    /    %s",race.laps,race.laps==1?"vuelta":"vueltas",
                      r.session.difficulty(),r.session.lineup(),weatherTitle(r.session.weather));
        ui.text(buf,x,y+79,17,aqua,.12f);
        if(pending) std::snprintf(buf,sizeof buf,"Cruce   %s    /    +%.1f s",d.stamp(player.crossing,true),player.penalty);
        else if(retired) std::snprintf(buf,sizeof buf,"Abandono por daños");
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
        double fastest=0;
        for(auto& entry:race.entries) if(entry.best && (!fastest || entry.best<fastest)) fastest=entry.best;
        for(unsigned i=0;i<fieldSize;++i) {
            auto id=race.order[i];
            auto& entry=race.entries[id];
            float top=y+136+i*55;
            ui.rect(x,top,w,52,id?V4{.086f,.115f,.165f,.85f}:V4{.96f,.322f,.074f,.96f});
            V4 text=id?ice:V4{.022f,.031f,.044f,1};
            ui.rect(x,top,5,52,id?driverColor(id):ice);
            if(entry.retired) std::snprintf(buf,sizeof buf,"-");
            else std::snprintf(buf,sizeof buf,"%u",i+1);
            ui.text(buf,x+26,top+35,24,text,.4f,.5f,1);
            std::snprintf(buf,sizeof buf,"%02u",entrants[id].number);
            ui.text(buf,x+83,top+34,17,id?muted:text,.28f,.5f);
            auto name=id?entrants[id].name:r.driver[0]?r.driver.data():"Tú";
            ui.text(name,x+122,top+34,std::min(21.f,(race.mixed?162:270)/ui.measure(name,1,0)),text,0);
            if(race.mixed) ui.text(spec(entry.model).name,x+400,top+33,15,id?muted:text,0,1);
            if(entry.best && entry.best==fastest) ui.circle({x+433,top+26},4.8f,id?aqua:text);
            ui.text(entry.best?d.stamp(entry.best,true):"-",x+588,top+34,20.8f,
                    id && entry.best==fastest?aqua:text,-.2f,1,1);
            if(entry.penalty>0) {
                std::snprintf(buf,sizeof buf,"+%.1f s",entry.penalty);
                ui.text(buf,x+693,top+33,16.5f,id?orange:text,.04f,1);
            }
            if(entry.retired) std::snprintf(buf,sizeof buf,"Abandono");
            else if(entry.finish) std::snprintf(buf,sizeof buf,"%s",d.stamp(entry.finish,true));
            else if(race.laps*track.length()-entry.progress<.5f) std::snprintf(buf,sizeof buf,"<1 m");
            else std::snprintf(buf,sizeof buf,"%.0f m",race.laps*track.length()-entry.progress);
            ui.text(buf,x+w-17,top+34,21.6f,text,-.22f,1,entry.finish?1:0);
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
        auto resume=r.padHints?"MENÚ    CONTINUAR":"P    CONTINUAR";
        std::snprintf(buf,sizeof buf,"Hasta %.1f s",std::ceil(left*10)*.1);
        ui.text(r.paused?resume:buf,x+w-18,y+545,20,r.paused?orange:aqua,.25f,1);
        return ui.count;
    }
    if(!r.touch.screen) {
        auto b=layout.inspect;
        ui.rect(b.x,b.y,b.w,b.h,V4{.068f,.127f,.167f,1});
        ui.text(r.padHints?"ABAJO   INSPECCIÓN":"J    INSPECCIÓN",b.x+b.w*.5f,b.y+49,18,aqua,.45f,.5f);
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
