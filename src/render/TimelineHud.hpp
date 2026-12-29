#pragma once
#include "Painter.hpp"
#include "Timeline.hpp"

namespace autodromo::hud {
inline unsigned timelineHud(std::span<OverlayVertex> buffer,const Atlas& atlas,const Request& view,
                            const char* lens,const char* pilot) {
    auto& e=*view.edit;
    Timeline l(view.width,view.height);
    Painter ui{buffer,atlas,l.scale};
    Display time;
    constexpr V4 night{.004f,.012f,.023f,.97f},shade{.016f,.029f,.048f,.90f};
    constexpr const char* labels[]={"Entrada","Salida","Cámara","Piloto","Ritmo","Gráficos","Sonido"};
    static_assert(std::size(labels)==MovieEdit::controls);
    float x=l.x,y=l.y,right=x+l.width,cx=x+l.width*.5f,edge=l.w-x;
    char buf[120];
    bool pad=view.padHints;
    ui.rect(x,y,l.width,l.first-y,night);
    ui.rect(x,y,4,38,orange);
    ui.text("EDICIÓN",x+18,y+26,17.5f,ice,.91f,0,1);
    ui.text("MP4",right-16,y+25,13.9f,aqua,.66f,1);
    ui.text("1920 x 1080    /    60 FPS",x+18,y+54,12.7f,muted,.37f);
    ui.text(e.stereo?"AAC":"MUDO",right-16,y+54,12.7f,muted,.37f,1);
    ui.rect(x,l.first,l.width,l.info-l.first,shade);
    for(unsigned i=0;i<MovieEdit::controls;++i) {
        bool selected=i==e.selected && !e.busy();
        auto top=l.first+l.row*i,base=top+24;
        auto color=selected?night:muted;
        if(selected) {
            ui.rect(x,top,l.width,l.row,ice);
            ui.rect(x,top,4,l.row,orange);
        } else if(i) ui.rect(x+16,top,l.width-32,.6f,{1,1,1,.12f});
        ui.text("-",x+18,base,17,color,0,.5f,1);
        ui.text("+",right-18,base,17,color,0,.5f,1);
        ui.text(labels[i],x+38,base,14,color,.18f);
        const char* value="";
        switch(i) {
            case MovieEdit::start:value=time.stamp(e.in,true);break;
            case MovieEdit::end:value=time.stamp(e.out,true);break;
            case MovieEdit::angle:value=lens;break;
            case MovieEdit::subject:value=pilot;break;
            case MovieEdit::rate:
                std::snprintf(buf,sizeof buf,"%g x",e.take.speed());
                value=buf;
                break;
            case MovieEdit::graphics:value=e.overlay?"TV":"LIMPIO";break;
            case MovieEdit::sound:value=e.stereo?"ESTÉREO":"SIN AUDIO";break;
        }
        ui.text(value,right-38,base,std::min(14.f,128/std::max(.1f,ui.measure(value,1,0))),selected?night:aqua,0,1);
    }
    ui.rect(x,l.info,l.width,45,night);
    ui.text(time.stamp(double(e.frames())/e.fps,true),x+17,l.info+28,15.6f,ice,.34f);
    std::snprintf(buf,sizeof buf,"%.1f MB APROX.",e.estimateMB());
    ui.text(buf,right-16,l.info+27,11.7f,muted,.27f,1);
    if(e.busy()) {
        float progress=saturate(float(e.progress)/e.frames());
        ui.rect(x,l.play,l.width,93,night);
        ui.rect(x,l.play,l.width,4,shade);
        ui.rect(x,l.play,l.width*progress,4,aqua);
        auto status=e.result==MovieEdit::stopping?"CANCELANDO":progress==1?"FINALIZANDO":"EXPORTANDO";
        std::snprintf(buf,sizeof buf,"%s     %.0f %%",status,100.f*progress);
        ui.text(buf,cx,l.play+40,15.4f,aqua,.74f,.5f,1);
        std::snprintf(buf,sizeof buf,"%u   /   %d    FOTOGRAMAS",e.progress,e.frames());
        ui.text(buf,cx,l.play+67,11.8f,muted,.45f,.5f);
    } else {
        ui.rect(x,l.play,l.width,42,shade);
        ui.text(pad?"X    VISTA PREVIA":"ESPACIO    VISTA PREVIA",cx,l.play+26,12.7f,ice,.65f,.5f);
        ui.rect(x,l.save,l.width,45,orange);
        ui.text(pad?"A    EXPORTAR MP4":"ENTER    EXPORTAR MP4",cx,l.save+28,13.5f,night,.57f,.5f,1);
    }
    ui.rect(edge-154,y,154,41,shade);
    auto back=e.busy()?(pad?"B   CANCELAR":"ESC   CANCELAR"):(pad?"B   VOLVER":"ESC   VOLVER");
    ui.text(back,edge-77,y+26,12.6f,ice,.44f,.5f);
    float rail=l.rail();
    ui.gradient(0,rail-69,l.w,146,{0,0,0,0},{0,0,0,.90f},true);
    if(!e.busy() && e.result!=MovieEdit::ready) {
        bool good=e.result==MovieEdit::saved,warning=e.result==MovieEdit::cancelled;
        auto color=good?aqua:warning?muted:loss;
        auto header=good?"PELÍCULAS  /  AUTODROMO":warning?"EXPORTACIÓN CANCELADA":
                    e.result==MovieEdit::noSpace?"ESPACIO INSUFICIENTE":"ERROR AL EXPORTAR";
        auto hint=good?e.file.c_str():warning?"El original sigue disponible.":e.result==MovieEdit::noSpace?
                  "Acorta la toma o libera espacio.":"Revisa los permisos y el espacio libre.";
        ui.rect(edge-369,rail-117,369,69,night);
        ui.rect(edge-369,rail-117,4,69,color);
        ui.text(header,edge-348,rail-90,12.5f,color,.54f);
        ui.text(hint,edge-348,rail-69,13.1f,ice,.18f);
    }
    auto at=[&](double t) {return l.at(t,e.take.duration);};
    float a=at(e.in),b=at(e.out),cursor=at(e.take.cursor);
    ui.rect(x,rail-5,l.span(),10,shade);
    ui.rect(a,rail-5,b-a,10,aqua);
    for(unsigned i=0;i<view.tv.pinCount;++i) {
        float px=x+view.tv.pins[i].fraction*l.span();
        ui.rect(px-1,rail-4,2,8,orange);
    }
    ui.rect(a-5,rail-11,6,22,e.selected==MovieEdit::start?orange:ice);
    ui.rect(b-1,rail-11,6,22,e.selected==MovieEdit::end?orange:ice);
    ui.tri({cursor-6,rail-21},{cursor+6,rail-21},{cursor,rail-13},ice);
    ui.text(time.stamp(e.take.cursor,true),x,l.h-27,14.3f,ice,.22f);
    ui.text(time.stamp(e.take.duration,true),edge,l.h-27,14.3f,ice,.22f,1);
    auto keys=e.busy()?"PELÍCULAS   /   AUTODROMO":pad?
        "ARRIBA / ABAJO   AJUSTE      IZQ / DER   VALOR      RB   CÁMARA      LB   RITMO      Y   RESTABLECER":
        "W / S   AJUSTE      A / D   VALOR      ARRASTRAR   RECORTE      C   CÁMARA      T   RITMO      R   RESTABLECER";
    ui.text(keys,l.w*.5f,l.h-28,std::min(12.2f,(l.w-300)/ui.measure(keys,1,0)),ice,.27f,.5f);
    return ui.count;
}
}
