#pragma once
#include "Painter.hpp"
#include "PhotoLayout.hpp"

namespace autodromo::hud {
inline unsigned photoHud(std::span<OverlayVertex> buffer,const Atlas& atlas,const Request& r) {
    const auto& p=r.photo;
    PhotoLayout l(r.width,r.height);
    Painter ui{buffer,atlas,l.scale};
    float x=l.x,y=l.y,right=x+l.width,cx=l.w*.5f;
    constexpr V4 paper{.017f,.032f,.056f,.89f},night{.004f,.011f,.022f,.98f};
    char buf[120];
    if(p.thirds && !p.hidden) {
        for(int i:{1,2}) {
            ui.rect(i*l.w/3,0,.84f,l.h,faint);
            ui.rect(0,i*l.h/3,l.w,.84f,faint);
        }
    }
    if(!p.hidden) {
        ui.gradient(0,l.h-105,l.w,105,{0,0,0,0},{0,0,0,.66f},true);
        ui.rect(x,y,l.width,l.first-y,night);
        ui.rect(x,y,4,38,orange);
        ui.text("MODO FOTO",x+16,y+25,16.2f,ice,1.04f,0,1);
        std::snprintf(buf,sizeof buf,"%02u / 05",p.preset+1);
        ui.text(buf,right-14,y+24,12.5f,aqua,.42f,1);
        std::snprintf(buf,sizeof buf,"FOCO   %.2f m",p.plane);
        ui.text(buf,x+16,y+54,11.2f,muted,.39f);
        std::snprintf(buf,sizeof buf,"%u x %u",r.width,r.height);
        ui.text(buf,right-14,y+54,11.2f,ice,.22f,1);
        float end=l.first+Photo::controls*l.row;
        ui.rect(x,l.first,l.width,l.foot-l.first,paper);
        for(unsigned i=0;i<Photo::controls;++i) {
            bool selected=p.selected==i;
            float start=l.first+i*l.row;
            auto color=selected?night:ice;
            if(selected) {
                ui.rect(x,start,l.width,l.row,ice);
                const auto& d=p.dials[i];
                ui.rect(x,start+l.row-3,l.width*saturate((p.value[i]-d.min)/(d.max-d.min)),3,orange);
            } else if(i) ui.rect(x+16,start,l.width-32,.55f,{1,1,1,.12f});
            ui.text("-",x+16,start+22,16,selected?night:muted,0,.5f,1);
            ui.text("+",right-16,start+22,16,selected?night:muted,0,.5f,1);
            ui.text(p.dials[i].label,x+36,start+22,13.8f,color,.11f);
            if(i==Photo::shutter && !p.denominator()) std::snprintf(buf,sizeof buf,"Fijo");
            else std::snprintf(buf,sizeof buf,p.dials[i].format,i==Photo::shutter?float(p.denominator()):p.value[i]);
            ui.text(buf,right-36,start+22,13.8f,selected?night:aqua,0,1);
        }
        float progress=std::min(1.f,float(p.sample)/Photo::samples);
        ui.rect(x,end+6,l.width,2,faint);
        ui.rect(x,end+6,l.width*progress,2,aqua);
        ui.rect(x,l.foot,l.width*.5f-1,44,night);
        ui.rect(x+l.width*.5f+1,l.foot,l.width*.5f-1,44,night);
        ui.text(r.padHints?"RB    PLANO":"C    PLANO",x+l.width*.25f,l.foot+27,12,ice,.56f,.5f);
        ui.text(r.padHints?"LB    GUÍAS":"I    GUÍAS",x+l.width*.75f,l.foot+27,12,p.thirds?aqua:ice,.56f,.5f);
        ui.rect(x,l.saveY,l.width,44,orange);
        ui.text(p.requested?"PROCESANDO":r.padHints?"A     GUARDAR PNG":"ENTER     GUARDAR PNG",
                x+l.width*.5f,l.saveY+27,13.2f,night,.53f,.5f,1);
        ui.rect(l.w-164,y,136,39,paper);
        ui.text(r.padHints?"B    VOLVER":"J    VOLVER",l.w-96,y+24,12.4f,ice,.55f,.5f);
        if(r.padHints) {
            ui.rect(l.w-164,y+46,136,39,paper);
            ui.text("MENÚ   VIDEO",l.w-96,y+70,12.4f,ice,.47f,.5f);
        }
        const char* help=r.padHints?
            "ARRIBA / ABAJO    AJUSTE        IZQ / DER    VALOR        Y    RESTABLECER        X    OCULTAR":
            "W / S    AJUSTE        A / D    VALOR        ARRASTRAR    ÓRBITA        R    RESTABLECER        H    OCULTAR";
        ui.text(help,cx,l.h-29,12.4f,ice,.53f,.5f);
    }
    if(p.result!=Photo::Result::none || p.requested) {
        bool error=p.result==Photo::Result::error;
        float left=l.w-397,top=l.h-137;
        ui.rect(left,top,369,66,night);
        ui.rect(left,top,4,66,error?loss:aqua);
        const char* label=error?"NO SE PUDO GUARDAR":p.requested?"REVELANDO":"IMÁGENES  /  AUTODROMO";
        ui.text(label,left+19,top+25,12.6f,error?loss:aqua,.59f);
        std::snprintf(buf,sizeof buf,"%u / %u",std::min(Photo::samples,p.sample),Photo::samples);
        ui.text(error?"Comprueba el espacio y los permisos":p.requested?buf:p.file.data(),
                left+19,top+49,14.5f,ice,.22f);
    }
    return ui.count;
}
}
