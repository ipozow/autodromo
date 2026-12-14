#include "RaceHud.hpp"
#include "GarageLayout.hpp"

namespace autodromo::hud {
namespace {
void gapLabel(std::span<char> out,const RaceEntry& e,const RaceEntry& player,bool compact) {
    auto gap=e.progress-player.progress;
    if(e.finish) std::snprintf(out.data(),out.size(),"META");
    else if(e.lapsApart) std::snprintf(out.data(),out.size(),compact?"%d V":"%+d V",compact?std::abs(e.lapsApart):-e.lapsApart);
    else if(std::abs(gap)<1) std::snprintf(out.data(),out.size(),"< 1 m");
    else if(std::abs(gap)<12 || !e.interval)
        std::snprintf(out.data(),out.size(),compact?"%.0f m":"%+.0f m",compact?std::abs(gap):-gap);
    else std::snprintf(out.data(),out.size(),compact?"%.2f s":"%+.2f s",compact?std::abs(e.interval):e.interval);
}
void signals(Painter& ui,const Request& req,float cx,float y,float scale) {
    const auto& race=req.race;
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
        if(!id) std::snprintf(buf,sizeof buf,"#%02u",entrants[id].number);
        else gapLabel(buf,e,player,false);
        ui.text(buf,x+w-10,row+17,12.5f,id?muted:ice,.21f,1);
    }
    if(player.last>0) {
        float top=left+fieldSize*24+4;
        ui.rect(x,top,w,50,ink);
        ui.text("ÚLTIMA",x+13,top+16,10.8f,muted,.61f);
        ui.text(d.stamp(player.last,true),x+12,top+40,17,ice,-.24f,0,1);
        ui.text("MEJOR",x+134,top+16,10.8f,aqua,.61f);
        ui.text(d.stamp(player.best,true),x+133,top+40,17,ice,-.24f,0,1);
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
unsigned results(std::span<OverlayVertex> vertices,const Atlas& atlas,const Request& r,const Track& track) {
    ResultsLayout layout(r.width,r.height,r.touch.screen);
    Painter ui{vertices,atlas,layout.scale};
    auto& race=r.race;
    float x=layout.home.x,y=layout.home.y-496;
    constexpr float w=878;
    Display d;
    char buf[128];
    ui.rect(0,0,r.width/layout.scale,r.height/layout.scale,{.009f,.018f,.029f,.79f});
    ui.rect(x-28,y-24,w+56,627,{.017f,.026f,.039f,.96f});
    emblem(ui,x,y+3,23,orange);
    ui.text(race.position==1?"VICTORIA":"FIN DE CARRERA",x+49,y+26,26,ice,.49f,0,1);
    std::snprintf(buf,sizeof buf,"%s   /   %s",track.name(),spec(r.car).title);
    ui.text(buf,x+w,y+25,16.6f,muted,.68f,1);
    ui.rect(x,y+45,w,1,faint);
    std::snprintf(buf,sizeof buf,"%u %s    /    %s    /    %s",race.laps,race.laps==1?"vuelta":"vueltas",
                  r.session.difficulty(),r.session.lineup());
    ui.text(buf,x,y+79,18.5f,aqua,.12f);
    ui.text("Clasificación al cruzar la meta",x+w,y+79,18,ice,.18f,1);
    ui.text("POS.",x+10,y+122,13.8f,muted,.44f);
    ui.text("PILOTO",x+122,y+122,13.8f,muted,.58f);
    ui.text("MEJOR VUELTA",x+588,y+122,13.8f,muted,.58f,1);
    ui.text("TIEMPO / RESTANTE",x+w-17,y+122,13.8f,muted,.58f,1);
    double fastest=0;
    for(auto& entry:race.entries) if(entry.best && (!fastest || entry.best<fastest)) fastest=entry.best;
    for(unsigned i=0;i<fieldSize;++i) {
        auto id=race.order[i];
        auto& entry=race.entries[id];
        float top=y+136+i*55;
        ui.rect(x,top,w,52,id?V4{.086f,.115f,.165f,.85f}:V4{.96f,.322f,.074f,.96f});
        V4 text=id?ice:V4{.022f,.031f,.044f,1};
        ui.rect(x,top,5,52,id?driverColor(id):ice);
        std::snprintf(buf,sizeof buf,"%u",i+1);
        ui.text(buf,x+26,top+35,24,text,.4f,.5f,1);
        std::snprintf(buf,sizeof buf,"%02u",entrants[id].number);
        ui.text(buf,x+83,top+34,17,id?muted:text,.28f,.5f);
        auto name=id?entrants[id].name:r.driver[0]?r.driver.data():"Tú";
        ui.text(name,x+122,top+34,std::min(21.f,(race.mixed?162:270)/ui.measure(name,1,0)),text,0);
        if(race.mixed) ui.text(spec(entry.model).name,x+400,top+33,15,id?muted:text,0,1);
        if(entry.best && entry.best==fastest) ui.circle({x+433,top+26},4.8f,id?aqua:text);
        ui.text(entry.best?d.stamp(entry.best,true):"-",x+588,top+34,20.8f,
                id && entry.best==fastest?aqua:text,-.2f,1,1);
        if(entry.finish) std::snprintf(buf,sizeof buf,"%s",d.stamp(entry.finish,true));
        else std::snprintf(buf,sizeof buf,"%.0f m",std::max(0.f,race.laps*track.length()-entry.progress));
        ui.text(buf,x+w-17,top+34,21.6f,text,-.22f,1,entry.finish?1:0);
    }
    for(bool repeat:{false,true}) {
        auto b=repeat?layout.retry:layout.home;
        ui.rect(b.x,b.y,b.w,b.h,repeat?orange:V4{.127f,.16f,.218f,1});
        auto label=repeat?r.touch.screen?"REPETIR CARRERA":r.padHints?"A    REPETIR CARRERA":"ENTER    REPETIR CARRERA":
                          r.touch.screen?"GARAJE":r.padHints?"B    GARAJE":"P    GARAJE";
        ui.text(label,b.x+b.w*.5f,b.y+49,19,repeat?V4{.01f,.02f,.03f,1}:ice,.46f,.5f);
    }
    return ui.count;
}
}
