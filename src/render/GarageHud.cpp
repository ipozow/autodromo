#include "Painter.hpp"
#include "ClockDisplay.hpp"
#include "GarageLayout.hpp"
#include "Guide.hpp"
#include <ctime>

namespace autodromo {
void drawHub(hud::Painter&,const GarageView&,const GarageLayout&,bool touch,bool pad);
namespace {
using namespace hud;
using Box=phone::Box;
using A=GarageAction;
using Page=GaragePage;
constexpr V4 deep{.024f,.033f,.048f,1};
constexpr V4 control{.102f,.129f,.167f,.98f};
constexpr V4 mid{.149f,.18f,.228f,.97f};
constexpr V4 smoke{.63f,.698f,.783f,1};
constexpr V4 lineColor{.71f,.81f,.95f,.195f};
constexpr V4 active{1.f,.332f,.097f,1};
constexpr V4 lightOrange{1.f,.51f,.209f,1};
constexpr V4 clear{.02f,.03f,.052f,0};
float cx(Box b){return b.x+b.w*.5f;}
float cy(Box b){return b.y+b.h*.5f;}
const char* circuitTitle(Circuit id) {return circuitInfo(id).title;}
struct Screen {
    Painter ui;
    const GarageView& m;
    GarageLayout layout;
    float x,y,w,h,right,bottom,fullW,fullH;
    bool touch,pad;
    Display clock;
    Screen(std::span<OverlayVertex> vertices,const Atlas& atlas,const Request& request)
        :ui{vertices,atlas,1},m(*request.garage),layout(m,request.width,request.height,request.touch.screen),
         x(layout.x+38),y(layout.y),w(layout.w-76),h(layout.h),right(x+w),bottom(y+h),
         fullW(request.width/layout.scale),fullH(request.height/layout.scale),
         touch(bool(request.touch.screen)),pad(request.padHints) {
        ui.scale=layout.scale;
    }
    bool hot(A a,unsigned i=0) const {return m.hover==GarageHit{a,i};}
    void label(std::string_view text,float left,float base,float size,float room,V4 color=ice,
               float spacing=0,float align=0,int face=0) {
        auto width=ui.measure(text,size,spacing,face);
        if(width>room) {size*=room/width;spacing*=room/width;}
        ui.text(text,left,base,size,color,spacing,align,face);
    }
    void chevron(float x0,float y0,float s,int dir,V4 color=ice) {
        float dx=s*.49f*dir;
        ui.line({x0-dx,y0-s},{x0+dx,y0},2.1f,color);
        ui.line({x0+dx,y0},{x0-dx,y0+s},2.1f,color);
    }
    void pill(A a,const char* text,V4 color=ice,bool selected=false) {
        Box b=layout.box(a);
        auto fill=selected?active:hot(a)?mid:control;
        ui.rect(b.x,b.y,b.w,b.h,fill);
        label(text,cx(b),cy(b)+6.4f,18,b.w-18,selected?deep:color,.32f,.5f);
    }
    void arrow(A a,int dir,bool enabled=true) {
        auto b=layout.box(a);
        auto color=enabled?ice:faint;
        float size=std::min(b.h-6,b.w-6);
        ui.rect(cx(b)-size*.5f,cy(b)-size*.5f,size,size,hot(a) && enabled?mid:control);
        chevron(cx(b),cy(b),10,dir,color);
    }
    void primary(A a,const char* title,const char* hint) {
        auto b=layout.box(a);
        ui.gradient(b.x,b.y,b.w,b.h,hot(a)?V4{1,.66f,.29f,1}:lightOrange,hot(a)?lightOrange:active);
        float base=cy(b)+(hint?0.f:9.f);
        label(title,b.x+25,base,27,b.w-105,deep,-.48f,0,1);
        if(hint) ui.text(hint,b.x+25,base+25,14,deep,.37f);
        float to=b.x+b.w-27;
        if(a==A::start || a==A::done) {
            for(int i=0;i<2;++i) chevron(to-i*12,cy(b),11,1,deep);
        } else {
            ui.line({to-24,cy(b)},{to,cy(b)},2.2f,deep);
            ui.line({to-12,cy(b)-12},{to-12,cy(b)+12},2.2f,deep);
        }
    }
    void top() {
        ui.gradient(0,0,fullW,y+103,V4{.014f,.02f,.035f,.99f},clear,true);
        ui.rect(0,layout.bar-1,fullW,1,lineColor);
        emblem(ui,x,y+29,23,active);
        ui.text("AUTÓDROMO",x+46,y+49,21.6f,ice,1.12f);
        auto tab=[&](A a,const char* name,bool selected) {
            Box b=layout.box(a);
            if(selected || hot(a)) {
                ui.gradient(b.x,b.y,b.w,b.h,clear,V4{.92f,.96f,1,hot(a)?.139f:.062f},true);
                ui.rect(b.x,layout.bar-3,b.w,3,selected?active:smoke);
            }
            ui.text(name,cx(b),y+49,15.8f,selected || hot(a)?ice:smoke,1,.5f);
        };
        tab(A::home,"GARAJE",m.page==Page::cars || m.page==Page::routes || m.page==Page::format);
        tab(A::career,"CARRERA",m.page==Page::hub);
        tab(A::drivers,"PILOTOS",m.page==Page::drivers);
        tab(A::history,"TIEMPOS",m.page==Page::history || m.page==Page::lap);
        if(!touch) tab(A::awards,"PREMIOS",m.page==Page::awards);
        tab(A::settings,"AJUSTES",m.page==Page::settings || m.page==Page::peripherals);
        // Helmet silhouette and visor, anchored to the measured driver name.
        auto box=layout.box(A::drivers,1);
        if(hot(A::drivers,1)) ui.rect(box.x,box.y,box.w,box.h,control);
        float nx=right-26;
        auto& career=m.driver.career;
        char points[80];
        std::snprintf(points,sizeof points,"%lld CR   /   %lld REP",static_cast<long long>(career.credits),
                      static_cast<long long>(career.reputation));
        const char* balance=m.saving?"Guardando premio...":m.saveFailed?"Premio sin guardar":points;
        auto length=std::min(176.f,std::max(ui.measure(m.driver.name,18),ui.measure(balance,12.5f,.36f)));
        float center=nx-length-32;
        ui.circle({center,y+41},20,mid);
        ui.circle({center,y+40},11,ice);
        ui.rect(center-11,y+40,22,10,ice);
        ui.rect(center-2,y+38,15,6,mid);
        ui.rect(center-12,y+48,24,2,active);
        label(m.driver.name,nx,y+39,18,176,ice,.25f,1);
        label(balance,nx,y+59,12.5f,176,m.saveFailed?lightOrange:aqua,.36f,1);
        ui.line({right-11,y+39},{right-5,y+45},1.8f,muted);
        ui.line({right-5,y+45},{right+1,y+39},1.8f,muted);
    }
    void circuitMap(V2 c,float size,Circuit id) {
        const auto& points=m.maps[unsigned(id)].points;
        float scale=id==Circuit::panorama?-size:size;
        for(unsigned i=0;i<points.size();++i)
            ui.line(c+points[i]*scale,c+points[(i+1)%points.size()]*scale,2.36f,ice);
        ui.circle(c+points[0]*scale,5.4f,active);
    }
    void sun(float sx,float sy,float radius) {
        V4 color=m.light==Light::day?ice:m.light==Light::afternoon?V4{1,.817f,.472f,1}:lightOrange;
        ui.circle({sx,sy},radius*.54f,color);
        for(unsigned i=0;i<8;++i) {
            auto v=direction(i*pi*.25f);
            ui.line(V2{sx,sy}+v*radius*.72f,V2{sx,sy}+v*radius,2,color);
        }
    }
    void cloud(float sx,float sy,float s,bool storm,V4 color) {
        ui.circle({sx-12*s,sy},8*s,color);
        ui.circle({sx+11*s,sy-1*s},9*s,color);
        ui.circle({sx-2*s,sy-6*s},12.6f*s,color);
        ui.rect(sx-12*s,sy-4*s,23*s,12*s,color);
        for(int i=-1;i<=1;++i) {
            auto start=V2{sx+i*12*s,sy+13*s};
            if(!i && storm) {
                ui.tri(start+V2{-2,-4}*s,start+V2{6,-4}*s,start+V2{-6,7}*s,lightOrange);
                ui.tri(start+V2{-6,6}*s,start+V2{4,3}*s,start+V2{-6,16}*s,lightOrange);
            } else ui.line(start,start+V2{-4,7}*s,std::max(1.3f,2.5f*s),color);
        }
    }
    void peripherals() {
        if(!m.rig) return;
        using Rig=SteeringWheel;
        const auto& rig=*m.rig;
        auto& profile=rig.profile;
        auto done=layout.box(A::done);
        float lx=x+w*.5f;
        ui.text("Volante y pedales",x,y+140,31,ice,-.6f);
        auto title=rig.connected?rig.product.c_str():rig.enabled?"Buscando volante":"Volante desactivado";
        label(title,lx,y+140,26,w*.5f-110,rig.connected?aqua:muted,-.34f);
        ui.circle({right-9,y+130},6,rig.connected?aqua:rig.enabled?orange:smoke);
        constexpr const char* choices[]={"Entrada de volante","Calibrar recorridos","Giro hasta el tope",
            "Zona muerta","Curva de freno","Palanca en H","Retorno de fuerza","Restaurar perfil"};
        char buf[124]{};
        for(unsigned i=0;i<Rig::rowCount;++i) {
            auto plus=layout.box(A::axisUp,i),minus=layout.box(A::axisDown,i);
            auto b=plus;
            if(minus.w) {b.x=minus.x;b.w+=minus.w;}
            bool selected=m.choice==i,focus=hot(A::axisUp,i) || hot(A::axisDown,i);
            ui.rect(b.x,b.y,b.w,b.h,focus?mid:selected?control:ink);
            if(selected) ui.rect(b.x,b.y,4,b.h,active);
            label(choices[i],b.x+21,cy(b)+6,18.6f,b.w-223,selected?ice:smoke,.08f);
            const char* value="";
            switch(i) {
                case Rig::connect:value=rig.enabled?"Activada":"Activar";break;
                case Rig::calibrate:value=rig.learning?"Confirmar":"Iniciar";break;
                case Rig::lock:case Rig::deadZone:case Rig::brakeCurve:
                    std::snprintf(buf,sizeof buf,"%u%%",i==Rig::lock?profile.travel:
                                  i==Rig::deadZone?profile.deadZone:profile.brakeResponse);
                    value=buf;
                    break;
                case Rig::returnForce:
                    if(rig.feedback>0) {
                        std::snprintf(buf,sizeof buf,"%.0f%%",100*rig.feedback);
                        value=buf;
                    } else value="No";
                    break;
                case Rig::gearbox:value=!rig.pattern?"Sin palanca":profile.pattern?"Activada":"Activar";break;
                default:value="Restaurar";
            }
            float anchor=b.x+b.w;
            auto tint=rig.connected || !i?aqua:faint;
            if(minus.w) {
                chevron(anchor-188,cy(b),7,-1,hot(A::axisDown,i)?ice:tint);
                chevron(anchor-28,cy(b),7,1,hot(A::axisUp,i)?ice:tint);
                ui.text(value,anchor-108,cy(b)+6.3f,18,tint,.18f,.5f);
            } else ui.text(value,anchor-23,cy(b)+6.3f,17.3f,tint,.19f,1);
        }
        // The steering display follows the same calibrated axis as the car.
        float rw=right-lx,span=h-310;
        float px=lx+.228f*rw,py=y+168+span*.32f;
        V2 hub{px,py};
        float radius=std::min(86.f,span*.24f);
        float angle=rig.output.steer*2.55f;
        auto onRim=[&](float a,float t=1.f) {return hub+V2{std::sin(a),-std::cos(a)}*(t*radius);};
        ui.rect(lx,y+167,rw,span,ink);
        for(int i=-32;i<32;++i) {
            float a=i*.086f;
            auto color=a<angle && a>=0?orange:a>angle && a<0?aqua:lineColor;
            ui.line(onRim(a,1.13f),onRim(a,i%4?1.19f:1.24f),2.2f,color);
        }
        ui.circle(hub,radius,smoke);
        ui.circle(hub,radius-11,deep);
        for(auto a:{-1.63f,1.63f,3.14159f}) ui.line(hub,onRim(a+angle,.97f),11,smoke);
        ui.circle(hub,26,mid);
        ui.circle(hub,19,deep);
        ui.line(onRim(angle,.84f),onRim(angle,1.04f),7,orange);
        std::snprintf(buf,sizeof buf,"%+.0f%%",rig.output.steer*100);
        label(buf,px,py+4,13,33,ice,0,.5f);
        const char* pedals[]={"GAS","FRENO","EMBRAGUE"};
        const float samples[]={rig.output.throttle,rig.output.brake,rig.output.clutch};
        auto bars=lx+rw*.46f,length=rw*.49f;
        for(unsigned i=0;i<3;++i) {
            float ty=y+168+span*(.095f+i*.195f);
            auto color=rig.installed[i]?(i==1?orange:aqua):faint;
            ui.text(pedals[i],bars,ty+12,14,rig.installed[i]?ice:smoke,.49f);
            if(rig.installed[i]) std::snprintf(buf,sizeof buf,"%.0f%%",samples[i]*100);
            else std::snprintf(buf,sizeof buf,"Sin señal");
            ui.text(buf,bars+length,ty+12,14,smoke,.13f,1);
            ui.rect(bars,ty+25,length,10,mid);
            ui.rect(bars,ty+25,length*samples[i],10,color);
            if(rig.learning && rig.installed[i]) {
                auto peak=rig.learned.limits[i].pressed;
                ui.rect(bars+length*peak-1,ty+22,2,16,ice);
            }
        }
        float fy=y+167+span*.68f;
        ui.rect(lx+20,fy,rw-40,1,lineColor);
        if(rig.pattern) {
            auto slot=rig.raw.slot;
            if(slot>0) std::snprintf(buf,sizeof buf,"Palanca en H     %d",slot);
            else std::snprintf(buf,sizeof buf,"Palanca en H     %s",slot<0?"R":"N");
        } else std::snprintf(buf,sizeof buf,"Levas    %s",rig.raw.paddle>0?"+":rig.raw.paddle<0?"-":"En reposo");
        ui.text(buf,lx+24,fy+33,16.7f,ice,.09f);
        if(rig.degrees>0) {
            std::snprintf(buf,sizeof buf,"Giro declarado    %.0f°",rig.degrees);
            ui.text(buf,right-24,fy+33,16,smoke,.09f,1);
        }
        const char* force=rig.motor?"Retorno de fuerza en espera":
            rig.feedback>0?"Retorno de fuerza no disponible":"Retorno de fuerza desactivado";
        ui.text(force,lx+24,fy+63,15.6f,smoke,.09f);
        if(rig.motor) {
            std::snprintf(buf,sizeof buf,"Máx. %.0f%%",100*rig.feedback);
            ui.text(buf,right-24,fy+63,15,aqua,.16f,1);
        }
        if(rig.learning) std::snprintf(buf,sizeof buf,"Izq. %.0f%%    /    Der. %.0f%%",
                   100*(rig.learned.center-rig.learned.left),100*(rig.learned.right-rig.learned.center));
        label(rig.learning?buf:"La señal se muestra con la calibración aplicada.",
              lx+24,fy+89,15,rw-45,rig.learning?aqua:muted,.07f);
        const char* help=rig.learning?"Gira a ambos topes y pisa cada pedal hasta el fondo. Luego confirma.":
            !rig.enabled?"Activa el volante para usarlo mientras la ventana tenga el foco.":
            !rig.connected?"Conecta un volante compatible con Game Controller para macOS.":
            m.choice==Rig::returnForce?"Usa las flechas para elegir la intensidad de esta sesión. Máximo 30%.":
            m.choice==Rig::gearbox?"Selecciona caja manual en Carrera y engrana con el embrague.":
            m.choice==Rig::brakeCurve?"Más de 100% suaviza la frenada al comienzo del recorrido.":
            "Para calibrar, centra el volante y suelta los pedales antes de iniciar.";
        label(rig.note?rig.note:help,x,cy(done)-4,18.2f,done.x-x-28,rig.note?lightOrange:aqua,.13f);
        label(rig.note?help:pad?"Cruceta    Ajustar      A    Elegir      B    Volver":
              "Flechas    Ajustar      Enter    Elegir      Esc    Volver",x,cy(done)+24,15.5f,done.x-x-29,smoke);
        primary(A::done,"LISTO",pad?"Menú    /    Ajustes":"V    /    Ajustes");
        if(m.choice==Rig::rowCount) ui.rect(done.x,done.y,done.w,4,aqua);
    }
    void settings() {
        auto second=layout.box(A::aid);
        ui.text("Clima",x,y+144,32,ice,-.5f);
        ui.text("Ayudas y comunicación",second.x,y+144,32,ice,-.5f);
        const auto& a=m.session.aids;
        char buf[118];
        for(unsigned i=0;i<3;++i) {
            auto b=layout.box(A::weather,i);
            auto weather=Weather(i);
            bool selected=m.session.weather==weather;
            auto color=selected?V4{.102f,.219f,.242f,1}:control;
            ui.gradient(b.x,b.y,b.w,b.h,hot(A::weather,i)?mid:color,ink);
            if(m.choice==i) ui.rect(b.x,b.y,4,b.h,active);
            float iconX=b.x+57,center=cy(b);
            if(!i) sun(iconX,center,24);
            else cloud(iconX,center-4,1.05f,i==2,i==1?aqua:muted);
            const char* state[]={"Asfalto seco","Pista mojada","Agua acumulada"};
            ui.text(weatherTitle(weather),b.x+109,center-4,22,selected?aqua:ice,-.25f);
            ui.text(state[i],b.x+109,center+20,15.7f,muted,.09f);
            V2 p{b.x+b.w-38,center};
            ui.circle(p,11,selected?aqua:smoke);
            ui.circle(p,9,ink);
            if(selected) ui.circle(p,5.8f,aqua);
        }
        const char* names[]={"Trazada y velocidad","Control de tracción","Control de estabilidad","Frenos ABS","Radio de boxes"};
        const char* help[]={"Marca la línea y dónde frenar. No mueve el volante.",
            "Reduce el par si patinan las ruedas al acelerar.",
            "Frena una rueda para contener el sobreviraje.",
            "Modula la frenada al detectar un bloqueo.",
            "Avisa de rivales, estrategia y puntos de frenada."};
        const bool enabled[]={a.line,a.traction,a.stability,a.abs,m.teamRadio};
        for(unsigned i=0;i<5;++i) {
            auto b=layout.box(A::aid,i);
            bool on=enabled[i];
            ui.rect(b.x,b.y,b.w,b.h,hot(A::aid,i)?mid:control);
            if(m.choice==i+3) ui.rect(b.x,b.y,4,b.h,active);
            ui.text(names[i],b.x+26,cy(b)-2,20,ice,-.06f);
            label(help[i],b.x+26,cy(b)+20,15,b.w-140,muted,.04f);
            auto base=V2{b.x+b.w-66,cy(b)};
            auto track=on?aqua:V4{.245f,.285f,.343f,1};
            ui.rect(base.x,base.y-13,26,26,track);
            ui.circle(base,13,track);
            ui.circle(base+V2{26,0},13,track);
            ui.circle(base+V2{on?26.f:0.f,0},9.8f,on?deep:ice);
        }
        auto done=layout.box(A::done);
        std::snprintf(buf,sizeof buf,"Tiempos y fantasma    /    %s    /    %s",
                      weatherTitle(m.session.weather),a.active()?"Con ayudas":"Sin ayudas");
        float room=(m.rig?layout.box(A::peripherals).x:done.x)-x-24;
        label(buf,x,cy(done)-5,19.5f,room,aqua,.04f);
        label("Los récords se separan por clima y asistencia mecánica. La trazada es solo visual.",
              x,cy(done)+23,15.6f,room,muted);
        if(m.rig) pill(A::peripherals,pad?"Y    VOLANTE":"V    VOLANTE",aqua);
        primary(A::done,"LISTO",touch?nullptr:pad?"Menú    /    Volver":"O    /    Volver");
        if(m.choice==8) ui.rect(done.x,done.y,done.w,5,aqua);
        if(!touch && m.message.empty() && m.storage)
            ui.text(pad?"X    Guía del piloto      Cruceta    Elegir       A    Cambiar":"H    Guía del piloto       Flechas    Elegir       Enter    Cambiar",
                    right,bottom-11,13,smoke,.5f,1);
    }
    void car() {
        auto guide=layout.box(A::handbook);
        ui.rect(guide.x,guide.y,guide.w,guide.h,hot(A::handbook)?mid:ink);
        float sx=guide.x+25,sy=cy(guide);
        for(int i=0;i<3;++i) ui.rect(sx-8,sy-7+6*i,i==2?9:16,2,aqua);
        label(touch || pad?"Guía del piloto":"H   Guía del piloto",sx+20,sy+6,16.7f,guide.w-53,ice,.05f);
        const auto& car=spec(m.driver.car);
        auto order=unsigned(m.driver.car);
        const float lead=y+h*.232f;
        char buf[94];
        const char* categories[]={"DEPORTIVO","GRAN TURISMO","CIRCUITO","ELÉCTRICO"};
        static_assert(std::size(categories)==cars.size());
        ui.rect(x,lead-14,4,16,active);
        ui.text(categories[order],x+14,lead,15.1f,ice,1.92f);
        const auto& build=m.session.setup;
        bool stock=m.session.timed();
        if(m.storage && m.driver.id) {
            auto at=x+31+ui.measure(categories[order],15.1f,1.92f);
            bool owned=m.hub.stable.car(m.driver.car).owned;
            auto status=!owned?"EN PRÉSTAMO":stock?"PROPIO   /   DE SERIE":build.upgrades?
                        "PROPIO   /   MEJORADO":"EN PROPIEDAD";
            label(status,at,lead,12.4f,x+358-at,owned?aqua:muted,.91f);
        }
        std::string_view model=car.title;
        auto name=model.substr(0,model.find(' '));
        auto variant=model.substr(name.size()+1);
        float font=std::min(73.f,(w*.304f)/ui.measure(model,1,0,1));
        float base=lead+72;
        ui.text(name,x-3,base,font,ice,-1.55f,0,1);
        ui.text(variant,x+ui.measure(name,font,-1.55f,1)+12,base,font,active,-1.55f,0,1);
        if(car.electric()) std::snprintf(buf,sizeof buf,"%.0f kWh    /    RELACIÓN FIJA    /    TRACCIÓN TRASERA",car.batteryKWh);
        else std::snprintf(buf,sizeof buf,"%s     /     6 MARCHAS     /     TRACCIÓN TRASERA",car.engine);
        label(buf,x+2,base+34,13.6f,329,muted,.51f);
        float row=lead+145;
        auto attribute=[&](int id,const char* title,float number,const char* unit) {
            float xx=x+id*111.f;
            ui.text(title,xx,row,13.3f,smoke,.63f);
            std::snprintf(buf,sizeof buf,"%ld",std::lround(number));
            ui.text(buf,xx,row+36,29.3f,ice,-.9f,0,1);
            ui.text(unit,xx+ui.measure(buf,29.3f,-.9f,1)+6,row+36,14.4f,muted,.2f);
        };
        const float ratio=stock?1.f:build.torque();
        attribute(0,"POTENCIA",car.peakKW()*ratio,"kW");
        attribute(1,"PAR",car.peakTorque()*ratio,"Nm");
        attribute(2,"MASA",car.mass,"kg");
        if(m.session.timed()) {
            auto ref=layout.box(A::ghost);
            if(hot(A::ghost)) ui.rect(ref.x,ref.y,ref.w,ref.h,control);
            ui.rect(x,ref.y+2,ref.w,1.1f,lineColor);
            auto ghost=m.ghost==GhostMode::previous?"Vuelta anterior":m.ghost==GhostMode::best?"Mejor personal":"Oculto";
            ui.text(touch?"FANTASMA":pad?"X   FANTASMA":"G   FANTASMA",x,cy(ref)+6,13.4f,smoke,.39f);
            label(ghost,x+ref.w-26,cy(ref)+6,17,149,m.ghost==GhostMode::hidden?smoke:aqua,0,1);
            chevron(x+ref.w-9,cy(ref),6,1,smoke);
        } else if(m.session.racing()) {
            auto ref=layout.box(A::mode,1);
            if(hot(A::mode,1)) ui.rect(ref.x,ref.y,ref.w,ref.h,control);
            ui.rect(x,ref.y+2,ref.w,1.1f,lineColor);
            ui.text(touch?"RIVALES":pad?"X   RIVALES":"G   RIVALES",x,cy(ref)+6,13.4f,smoke,.39f);
            std::snprintf(buf,sizeof buf,"%u IA   /   %s",rivals,m.session.lineup());
            label(buf,x+ref.w-26,cy(ref)+6,17,164,aqua,0,1);
            chevron(x+ref.w-9,cy(ref),6,1,smoke);
        }
        auto prev=layout.box(A::previousCar),next=layout.box(A::nextCar);
        arrow(A::previousCar,-1);
        arrow(A::nextCar,1);
        float axis=(cx(prev)+cx(next))*.5f;
        std::snprintf(buf,sizeof buf,"%02u   /   %02zu",order+1,cars.size());
        ui.text(buf,axis,cy(prev)+4,20,ice,1.27f,.5f);
        for(unsigned i=0;i<cars.size();++i)
            ui.rect(axis-45+24*i,cy(prev)+17,19,3,i==order?active:mid);
        if(m.canResume) {
            auto b=layout.box(A::resume);
            ui.rect(b.x,b.y,b.w,b.h,hot(A::resume)?mid:ink);
            ui.tri({b.x+18,cy(b)-9},{b.x+32,cy(b)},{b.x+18,cy(b)+9},aqua);
            ui.text("CONTINUAR",cx(b)+11,cy(b)-1,17.3f,ice,1,.5f);
            ui.text(spec(m.liveCar).name,cx(b)+11,cy(b)+18,14.5f,muted,.52f,.5f);
        } else if(m.itinerary()) {
            const auto goal=m.nextObjective();
            auto b=layout.box(A::nextMeeting);
            const auto& state=m.hub.stable;
            bool school=goal.tab==HubTab::school,cup=goal.tab==HubTab::cups;

            const char* title;
            if(school) {
                char grade=char('C'-int(goal.row));
                if(state.license>goal.row) std::snprintf(buf,sizeof buf,"Oro en la licencia %c",grade);
                else std::snprintf(buf,sizeof buf,"Licencia %c    /    %s",grade,circuitTitle(lessons[goal.row].circuit));
                title=buf;
            } else if(cup) {
                auto series=state.championships[goal.row].rounds;
                std::snprintf(buf,sizeof buf,"%s    /    %s",series==3?"Nueva temporada":
                              goal.row?"Internacional":"Copa del Pacífico",spec(goal.car).name);
                title=buf;
            } else title=goal.row?challenges[goal.row-1].title:"Reto semanal";
            ui.gradient(b.x,b.y,b.w,b.h,hot(A::nextMeeting)?mid:ink,deep);
            ui.rect(b.x,b.y,3,b.h,aqua);
            ui.text(touch?"PRÓXIMO OBJETIVO":pad?"B   /   PRÓXIMO OBJETIVO":"N   /   PRÓXIMO OBJETIVO",
                    b.x+19,b.y+25,12.3f,aqua,.83f);
            label(title,b.x+19,b.y+54,18.3f,b.w-67,ice,-.2f);
            chevron(b.x+b.w-23,cy(b),7,1,aqua);
        }
        if(!touch && h>712) {
            ui.text(pad?"CRUCETA    /    AUTO Y MENÚ":"FLECHAS    /    CAMBIAR AUTO",axis,cy(prev)+57,
                    12.2f,muted,.64f,.5f);
        }
        // Power, circuit outline, and personal best are all read from
        // the same selection used when starting the next simulation.
        ui.rect(0,bottom-159,fullW,fullH-bottom+159,V4{.023f,.032f,.049f,.972f});
        ui.rect(0,bottom-159,fullW,1,lineColor);
        auto track=layout.box(A::track);
        auto light=layout.box(A::light);
        auto mode=layout.box(A::mode);
        for(auto a:{A::track,A::light,A::mode}) {
            auto b=layout.box(a);
            if(hot(a)) ui.rect(b.x,b.y,b.w,b.h,control);
            if(a!=A::track) ui.rect(b.x,b.y+13,1,b.h-24,lineColor);
        }
        circuitMap({track.x+45,cy(track)},78,m.driver.circuit);
        float tx=track.x+105;
        ui.text(touch?"CIRCUITO":pad?"CIRCUITO    /    LB":"CIRCUITO    /    TAB",tx,track.y+26,13,smoke,1.07f);
        label(circuitTitle(m.driver.circuit),tx,track.y+57,23,track.w-139,ice,-.15f);
        auto& path=m.maps[unsigned(m.driver.circuit)];
        auto metres=unsigned(std::lround(path.length));
        std::snprintf(buf,sizeof buf,"%u,%03u km   /   %u curvas",metres/1000,metres%1000,path.turns);
        ui.text(buf,tx,track.y+83,15,muted,.19f);
        chevron(track.x+track.w-20,cy(track),6,1,smoke);
        float lx=light.x+24;
        ui.text(touch?"LUZ":pad?"LUZ    /    RB":"LUZ    /    K",lx,light.y+26,13,smoke,1.07f);
        ui.text(lightName(m.light),lx,light.y+57,22,ice,-.19f);
        if(m.session.weather==Weather::dry) sun(lx+9,light.y+79,8);
        else cloud(lx+9,light.y+76,.46f,m.session.weather==Weather::storm,ice);
        ui.text(weatherTitle(m.session.weather),lx+27,light.y+84,14.7f,muted,.2f);
        chevron(light.x+light.w-20,cy(light),6,1,smoke);
        float mx=mode.x+24;
        ui.text(touch?"SESIÓN":pad?"SESIÓN    /    Y":"SESIÓN    /    L",mx,mode.y+26,13,smoke,1.07f);
        ui.text(m.session.title(),mx,mode.y+57,22,ice,-.19f);
        chevron(mode.x+mode.w-18,cy(mode),6,1,smoke);
        if(m.session.timed() && m.history.best) {
            ui.text("Récord",mx,mode.y+83,15,muted);
            ui.text(clock.stamp(m.history.best,true),mx+62,mode.y+83,17.6f,aqua,.04f,0,1);
        } else if(m.session.racing()) {
            std::snprintf(buf,sizeof buf,"%u %s   /   %s",m.session.laps,m.session.laps==1?"vuelta":"vueltas",m.session.difficulty());
            label(buf,mx,mode.y+83,15,mode.w-46,muted);
        } else ui.text(m.session.timed()?"Sin vueltas válidas":"Sin cronómetro",mx,mode.y+83,15,muted);
        primary(A::start,m.session.racing()?"A PARRILLA":m.canResume?"NUEVA TANDA":"SALIR A PISTA",touch?nullptr:pad?"A    /    Comenzar":"ENTER    /    Comenzar");
        if(!m.storage || !m.message.empty()) return;
        const char* tip=touch?"Arrastra para girar el auto":pad?"Menú   Clima y ayudas        Arriba   Pilotos        Abajo   Tiempos":"O   Clima y ayudas       /       U   Pilotos       F   Tiempos";
        auto aids=m.session.aids;
        if(aids.active() || aids.line) {
            std::snprintf(buf,sizeof buf,"ACTIVO    /   %s%s%s%s",aids.line?" TRAZADA   ":"",aids.traction?" TCS   ":"",aids.stability?" ESC   ":"",aids.abs?" ABS":"");
            ui.text(buf,x,bottom-11,13,aqua,.6f);
        }
        ui.text(tip,right,bottom-11,13,smoke,.38f,1);
    }
    Box option(A action,unsigned i) {
        auto b=layout.box(action,i);
        bool focus=i==m.choice;
        auto tint=hot(action,i)?mid:control;
        ui.gradient(b.x,b.y,b.w,b.h,focus?V4{.185f,.216f,.255f,1}:tint,ink,true);
        ui.rect(b.x,b.y,b.w,focus?4:1,focus?active:hot(action,i)?ice:lineColor);
        if(focus) {
            V2 p{b.x+b.w-29,b.y+32};
            ui.circle(p,11,active);
            ui.line(p+V2{-5,-1},p+V2{-1,4},2.4f,deep);
            ui.line(p+V2{-1,4},p+V2{6,-4},2.4f,deep);
        } else {
            ui.circle({b.x+b.w-29,b.y+32},10,smoke);
            ui.circle({b.x+b.w-29,b.y+32},8,tint);
        }
        return b;
    }
    void routes() {
        ui.text("Circuitos",x,y+143,35,ice,-.61f);
        pill(A::back,"Volver");
        constexpr V4 sectors[]={cyan,lightOrange,aqua};
        for(unsigned i=0;i<3;++i) {
            char buf[72];
            auto b=option(A::route,i);
            auto id=circuits[i];
            auto info=circuitInfo(id);
            auto& path=m.maps[unsigned(id)];
            auto left=b.x+23,base=b.y+b.h;
            label(info.country,left,b.y+38,16,b.w-88,i==m.choice?lightOrange:smoke,.85f);
            label(info.title,left,b.y+75,29,b.w-44,ice,-.58f,0);
            float area=b.h-221;
            float size=std::min(b.w-82,area-22);
            V2 center{cx(b),b.y+90+area*.5f};
            if(id==Circuit::panorama) size=-size;
            auto& map=path.points;
            // Elevation shares the exact same distance axis and sector
            // boundaries as the route, including the final return to zero.
            float span=b.w-46;
            ui.rect(left,base-67,span,1,lineColor);
            for(unsigned j=0;j<map.size();++j) {
                float s=float(j)/map.size(),next=float(j+1)/map.size();
                unsigned k=(j+1)%map.size();
                auto color=sectors[(s>=path.splits[0])+(s>=path.splits[1])];
                V2 a=center+map[j]*size,d=center+map[k]*size;
                ui.line(a,d,3.6f,color);
                ui.circle(a,1.8f,color);
                V2 p{left+s*span,base-69-path.elevation[j]*41};
                V2 q{left+next*span,base-69-path.elevation[k]*41};
                V4 wash=color;wash.w=.13f;
                ui.quad({p.x,base-68},p,q,{q.x,base-68},wash);
                ui.line(p,q,1.5f,color);
            }
            ui.circle(center+map[0]*size,7,deep);
            ui.circle(center+map[0]*size,4.2f,ice);
            std::snprintf(buf,sizeof buf,"%s    /    %u CURVAS",info.lengthLabel,path.turns);
            label(buf,left,base-31,15.4f,span-81,ice,.32f);
            std::snprintf(buf,sizeof buf,"%ld m",std::lround(path.relief));
            label(buf,b.x+b.w-23,base-31,15.4f,74,smoke,.26f,1);
        }
        if(!m.storage || m.driverCursor>=m.profiles.size()) return;
        ui.text(touch?"Toca un circuito para seleccionarlo":pad?"Cruceta    Elegir        A    Seleccionar":"Flechas    Elegir        Enter    Seleccionar",
                x,bottom-15,14,smoke,.27f);
        ui.text("Longitud   /   Curvas   /   Desnivel",right,bottom-15,14,smoke,.27f,1);
    }
    void modeIcon(unsigned i,V2 p,V4 color) {
        if(i==0) {
            for(int j=0;j<50;++j) ui.line(p+direction(2*pi*j/50)*31,p+direction(2*pi*(j+1)/50)*31,3.9f,color);
            ui.line(p+V2{-9,-40},p+V2{9,-40},5,color);
            ui.line(p+V2{0,-40},p+V2{0,-32},4,color);
            ui.line(p+V2{21,-22},p+V2{28,-29},5,color);
            ui.line(p,p+V2{12,-18},3,color);
            ui.circle(p,4,color);
        } else if(i==1) {
            auto point=[&](float j,float k) {return p+V2{-27+j*10-k*1.5f,-27+k*11+3*std::sin(j*1.06f)};};
            ui.line(point(0,0),point(0,5.6f),4,color);
            for(int j=0;j<6;++j) for(int k=0;k<4;++k) {
                auto square=color;
                if((j+k)%2) square.w=.14f;
                ui.quad(point(j,k),point(j+1,k),point(j+1,k+1),point(j,k+1),square);
            }
        } else {
            auto point=[&](int j,float side) {
                float t=j/40.f;
                return p+V2{(7+27*t*t)*side+14*std::sin(6*t),-29+62*t};
            };
            for(int j=0;j<40;++j) {
                for(int side:{-1,1}) ui.line(point(j,side),point(j+1,side),3.2f,color);
                if((j/6)%2==0) ui.line(point(j,0),point(j+1,0),2,color);
            }
        }
    }
    void format() {
        ui.text("Modalidad",x,y+143,35,ice,-.61f);
        if(!touch) ui.text(pad?"Cruceta    Elegir        A    Aceptar":"Flechas    Elegir        Enter    Aceptar",
                           right,y+140,15,smoke,.42f,1);
        constexpr const char* first[]={"Bate tu mejor tiempo","Compite contra cinco rivales","Aprende el trazado"};
        const char* second[]={"Sectores y auto fantasma",
            m.session.mixed?"Los cuatro modelos en pista":"Mismo auto para toda la parrilla","Sin cronómetro ni rivales"};
        for(unsigned i=0;i<3;++i) {
            auto b=option(A::rule,i);
            bool focus=i==m.choice;
            SessionConfig rule{Discipline(i)};
            modeIcon(i,{cx(b),cy(b)-63},focus?lightOrange:muted);
            label(rule.title(),cx(b),cy(b)+31,32,b.w-45,ice,-.55f,.5f);
            label(first[i],cx(b),cy(b)+75,18.4f,b.w-30,ice,.02f,.5f);
            label(second[i],cx(b),cy(b)+101,16,b.w-30,smoke,.06f,.5f);
            if(i<2) {
                auto prize=i?raceReward({1,1,m.session.laps,m.session.level,1,false}):lapReward();
                char amount[90];
                std::snprintf(amount,sizeof amount,"%s    +%u CR    +%u REP",i?"Victoria":"Vuelta válida",
                              prize.credits,prize.reputation);
                label(amount,cx(b),cy(b)+140,15,b.w-30,aqua,.1f,.5f);
            }
        }
        if(m.session.racing()) {
            auto setting=[&](A action,const char* title,const char* value) {
                auto b=layout.box(action);
                ui.rect(b.x,b.y,b.w,b.h,hot(action)?mid:control);
                ui.text(title,b.x+23,cy(b)-7,13.2f,smoke,.83f);
                ui.text(value,b.x+23,cy(b)+23,24,aqua,-.17f);
                chevron(b.x+b.w-27,cy(b),8,1);
            };
            char buf[50];
            std::snprintf(buf,sizeof buf,"%u %s",m.session.laps,m.session.laps==1?"vuelta":"vueltas");
            setting(A::lapCount,touch?"DISTANCIA":pad?"LB    DISTANCIA":"ARRIBA    DISTANCIA",buf);
            setting(A::difficulty,touch?"DIFICULTAD":pad?"RB    DIFICULTAD":"ABAJO    DIFICULTAD",m.session.difficulty());
            setting(A::lineup,touch?"PARRILLA":pad?"X    PARRILLA":"G    PARRILLA",m.session.lineup());
        }
        primary(A::done,"ACEPTAR",nullptr);
    }
    void pageBar(unsigned first,unsigned total,unsigned limit) {
        bool hasNext=first+limit<total;
        arrow(A::previous,-1,first>0);
        arrow(A::next,1,hasNext);
        auto a=layout.box(A::previous),b=layout.box(A::next);
        char text[40];
        std::snprintf(text,sizeof text,"%u / %u",1+first/limit,std::max(1u,(total+limit-1)/limit));
        label(text,(cx(a)+cx(b))*.5f,cy(a)+7,20,128,ice,.4f,.5f);
    }
    void drivers() {
        ui.text("Pilotos locales",x,y+143,35,ice,-.61f);
        if(!touch) ui.text(pad?"LB    /    Premios del piloto activo":"J    /    Premios del piloto activo",right,y+140,16,smoke,.22f,1);
        if(!m.storage) return;
        for(unsigned i=0;i<m.driverRows && i+m.firstDriver<m.profiles.size();++i) {
            auto b=layout.box(A::driver,i);
            auto& card=m.profiles[i+m.firstDriver];
            auto& p=card.driver;
            bool focus=m.driverCursor==i+m.firstDriver,current=m.driver.id==p.id;
            ui.rect(b.x,b.y,b.w,b.h,hot(A::driver,i)?mid:focus?control:V4{.069f,.091f,.125f,.911f});
            if(focus) ui.rect(b.x,b.y,4,b.h,active);
            auto center=cy(b);
            float avatar=b.x+36;
            ui.circle({avatar,center},19,current?active:mid);
            auto first=std::string_view(p.name).substr(0,(unsigned char)p.name.front()>=128?2:1);
            ui.text(first,avatar,center+6,18,current?deep:ice,0,.5f);
            label(p.name,b.x+74,center+7,22,b.w*.368f,ice,.06f);
            float col=b.x+b.w*.51f;
            ui.text(spec(p.car).name,col,center-3,16.3f,ice,.03f);
            ui.text(circuitTitle(p.circuit),col,center+17,14.2f,smoke,.01f);
            if(card.laps) {
                label(clock.stamp(card.best,true),b.x+b.w-47,center-1,17.7f,119,aqua,0,1,1);
                char count[40];
                std::snprintf(count,sizeof count,"%u %s",card.laps,card.laps==1?"vuelta":"vueltas");
                ui.text(count,b.x+b.w-47,center+17,13.1f,smoke,.12f,1);
            } else ui.text("Sin tiempos",b.x+b.w-47,center+5,14.4f,smoke,0,1);
            chevron(b.x+b.w-23,center,7,1,focus?ice:smoke);
        }
        pageBar(m.firstDriver,unsigned(m.profiles.size()),m.driverRows);
        pill(A::rename,touch?"Renombrar piloto activo":pad?"X    Renombrar activo":"R    Renombrar activo");
        primary(A::add,"NUEVO PILOTO",touch?nullptr:pad?"Y    /    Crear perfil":"N    /    Crear perfil");
        auto b=layout.box(A::add);
        const auto& focused=m.profiles[m.driverCursor].driver;
        const auto& c=focused.career;
        float top=y+172;
        float height=b.y-top-20;
        ui.gradient(b.x,top,b.w,height,V4{.037f,.055f,.083f,.98f},V4{.045f,.063f,.087f,.82f},true);
        float l=b.x+23,r=b.x+b.w-23,size=r-l;
        char metric[90];
        ui.text(focused.id==m.driver.id?"PILOTO ACTIVO":"PERFIL DE PILOTO",l,top+31,13.1f,smoke,1.13f);
        label(focused.name,l,top+70,30,size,ice,-.24f);
        ui.text(c.rank(),l,top+105,21,aqua,-.07f);
        auto next=c.nextRank();
        if(next) std::snprintf(metric,sizeof metric,"%lld / %u REP",static_cast<long long>(c.reputation),next);
        else std::snprintf(metric,sizeof metric,"%lld REP",static_cast<long long>(c.reputation));
        label(metric,r,top+105,15,size*.47f,muted,.3f,1);
        ui.rect(l,top+122,size,5,mid);
        float progress=next?float(c.reputation-c.rankFloor())/(next-c.rankFloor()):1.f;
        ui.rect(l,top+122,size*progress,5,aqua);
        std::snprintf(metric,sizeof metric,"%lld CR",static_cast<long long>(c.credits));
        ui.text("CRÉDITOS",l,top+167,13.4f,smoke,1.14f);
        label(metric,r,top+168,23,size*.65f,ice,-.2f,1,1);
        const char* descriptions[]={"Victorias","Podios","Carreras terminadas","Vueltas de contrarreloj"};
        unsigned values[]={c.wins,c.podiums,c.races,c.laps};
        float row=(height-191)*.25f;
        for(unsigned i=0;i<4;++i) {
            auto yy=top+184+i*row;
            ui.rect(l,yy,size,1,lineColor);
            ui.text(descriptions[i],l,yy+row*.5f+6,15.6f,muted);
            std::snprintf(metric,sizeof metric,"%u",values[i]);
            label(metric,r,yy+row*.5f+6,17,size*.36f,ice,0,1);
        }
    }
    void awards() {
        const auto& c=m.driver.career;
        auto done=layout.box(A::done);
        float top=y+167,height=done.y-top-20,left=x+w*.337f,rw=right-left;
        float cw=left-x-19,l=x+23,r=x+cw-23;
        constexpr V4 gold{1.f,.796f,.392f,1},silver{.815f,.858f,.933f,1},bronze{.987f,.575f,.358f,1};
        char buf[160];
        ui.text("Mi trayectoria",x,y+143,34.5f,ice,-.62f);
        ui.text("HISTORIAL DE PREMIOS",left,y+140,15.4f,smoke,1.16f);
        label(m.driver.name,right,y+142,23,rw-215,ice,-.12f,1);
        ui.gradient(x,top,cw,height,V4{.083f,.116f,.17f,1},V4{.035f,.056f,.083f,1},true);
        ui.gradient(x,top,cw,4,aqua,V4{.165f,.38f,.69f,1});
        ui.text("RANGO",l,top+35,13.3f,smoke,1.46f);
        label(c.rank(),l,top+76,33,r-l-76,ice,-.75f);
        // A shield with one chevron per level, built at display resolution.
        V2 shield{r-30,top+54};
        ui.quad(shield+V2{-28,-29},shield+V2{28,-29},shield+V2{24,13},shield+V2{-24,13},deep);
        ui.tri(shield+V2{-24,13},shield+V2{24,13},shield+V2{0,30},deep);
        for(unsigned j=0;j<c.rankNumber();++j) {
            V2 a=shield+V2{0,9.f-5.4f*j};
            V4 col=c.nextRank()?aqua:gold;
            ui.line(a+V2{-16,8},a,3,col);
            ui.line(a,a+V2{16,8},3,col);
        }
        unsigned next=c.nextRank();
        if(next) std::snprintf(buf,sizeof buf,"%lld / %u REP",static_cast<long long>(c.reputation),next);
        else std::snprintf(buf,sizeof buf,"%lld REP",static_cast<long long>(c.reputation));
        label(buf,l,top+115,20,r-l,ice,.2f);
        ui.rect(l,top+130,r-l,6,mid);
        float fraction=next?float(c.reputation-c.rankFloor())/(next-c.rankFloor()):1.f;
        ui.rect(l,top+130,(r-l)*fraction,6,next?aqua:gold);
        if(next) {
            auto gap=next-unsigned(c.reputation);
            std::snprintf(buf,sizeof buf,"%s %u REP para %s",gap==1?"Falta":"Faltan",gap,c.nextRankName());
        } else std::snprintf(buf,sizeof buf,"Rango máximo");
        label(buf,l,top+161,15.6f,r-l,muted,.13f);
        float stripe=top+183;
        ui.rect(l,stripe,r-l,1,lineColor);
        ui.text("CRÉDITOS",l,stripe+37,13.3f,smoke,1.46f);
        std::snprintf(buf,sizeof buf,"%lld CR",static_cast<long long>(c.credits));
        label(buf,r,stripe+39,25.5f,r-l-105,gold,-.25f,1,1);
        ui.rect(l,stripe+57,r-l,1,lineColor);
        float cell=(r-l)*.5f,hh=(height-246)*.5f;
        const unsigned values[]{c.wins,c.podiums,c.races,c.laps};
        const char* titles[]{"Victorias","Podios","Carreras","Vueltas crono"};
        for(unsigned i=0;i<4;++i) {
            float px=l+(i%2)*cell,py=stripe+57+(i/2+.5f)*hh;
            std::snprintf(buf,sizeof buf,"%u",values[i]);
            label(buf,px,py+1,24,cell-8,ice,-.25f,0,1);
            label(titles[i],px,py+21,14.4f,cell-8,smoke);
        }
        if(m.awards.entries.empty()) {
            float center=left+.5f*rw,base=top+.5f*height;
            ui.gradient(left,top,rw,height,V4{.07f,.095f,.135f,.75f},V4{.055f,.077f,.098f,.4f},true);
            emblem(ui,center-28,base-94,37,active);
            label("Todavía no hay premios recientes",center,base,27,rw-34,ice,-.3f,.5f);
            label("Termina una carrera o completa una vuelta válida",center,base+39,18,rw-34,smoke,.1f,.5f);
            label("en contrarreloj para registrar tu primer premio.",center,base+66,18,rw-34,smoke,.1f,.5f);
        } else {
            float step=(height+5)/m.awardRows;
            for(unsigned i=0;i<m.awards.entries.size() && i<m.awardRows;++i) {
                const auto& entry=m.awards.entries[i];
                const bool race=entry.kind==AwardKind::race;
                float row=top+i*step,midY=row+(step-5)*.5f;
                V4 medal=!race?aqua:entry.position==1?gold:entry.position==2?silver:entry.position==3?bronze:smoke;
                ui.rect(left,row,rw,step-5,i==0?control:V4{.069f,.091f,.125f,.911f});
                ui.rect(left,row,3,step-5,medal);
                if(race) std::snprintf(buf,sizeof buf,"P%u",entry.position);
                else std::snprintf(buf,sizeof buf,"TT");
                label(buf,left+37,midY+8,23,48,medal,-.4f,.5f,1);
                float details=left+71,start=right-246,location=details+.46f*(start-details);
                const char* title=!race?(entry.personalBest?"Récord actual":"Contrarreloj"):
                                  entry.position==1?"Victoria":entry.position<=3?"Podio":"Carrera";
                if(entry.seconds>0) std::snprintf(buf,sizeof buf,"%s   %s",title,clock.stamp(entry.seconds,true));
                else std::snprintf(buf,sizeof buf,"%s",title);
                label(buf,details,midY-4,17.6f,location-details-15,entry.personalBest?aqua:ice,-.08f);
                std::time_t when=std::time_t(entry.date);
                std::tm local{};
                buf[0]=0;
                if(entry.date>0 && localtime_r(&when,&local)) std::strftime(buf,sizeof buf,"%d/%m/%y   %H:%M",&local);
                label(buf,details,midY+18,14.7f,location-details-15,smoke);
                if(entry.details) {
                    std::snprintf(buf,sizeof buf,"%s   /   %s",circuitTitle(entry.circuit),spec(entry.car).name);
                    label(buf,location,midY-4,16.2f,start-location-13,ice,.01f);
                    if(race) {
                        SessionConfig config;
                        config.level=entry.level;
                        std::snprintf(buf,sizeof buf,"%s  /  %s  /  %u V%s",weatherTitle(entry.weather),
                                      config.difficulty(),entry.laps,entry.clean?"  /  Limpia":"");
                    } else std::snprintf(buf,sizeof buf,"%s  /  %s",weatherTitle(entry.weather),
                                         entry.assisted?"Con ayudas":"Sin ayudas");
                    label(buf,location,midY+18,14.7f,start-location-13,smoke);
                }
                std::snprintf(buf,sizeof buf,"+%u CR",entry.reward.credits);
                label(buf,right-142,midY-4,19,112,gold,-.12f,1,1);
                std::snprintf(buf,sizeof buf,"+%u REP",entry.reward.reputation);
                label(buf,right-19,midY-4,19,112,aqua,-.12f,1,1);
                if(entry.promotion) std::snprintf(buf,sizeof buf,"Ascenso a %s",entry.promotion);
                else std::snprintf(buf,sizeof buf,"%lld REP acumulados",static_cast<long long>(entry.reputationAfter));
                label(buf,right-19,midY+18,14.3f,235,entry.promotion?gold:smoke,.05f,1);
            }
        }
        auto lap=lapReward();
        bool pages=m.awards.total>m.awardRows;
        float room=w-(pages?502:278);
        if(pages) pageBar(m.firstAward,m.awards.total,m.awardRows);
        std::snprintf(buf,sizeof buf,"Cada vuelta válida de contrarreloj suma %u CR y %u REP.",lap.credits,lap.reputation);
        label(buf,x,done.y+27,18,room,ice,-.06f);
        label("En carrera cuentan la posición, las vueltas y el nivel. Manejar limpio da más REP.",
              x,done.y+54,16,room,smoke,.01f);
        primary(A::done,"VOLVER",pad?"A    /    Garaje":"J    /    Garaje");
    }
    void history() {
        auto track=layout.box(A::track);
        ui.text("Mis tiempos",x,y+143,34.7f,ice,-.55f);
        char buf[94];
        if(m.history.total)
            std::snprintf(buf,sizeof buf,"%u %s    /    Mejor   %s",m.history.total,m.history.total==1?"vuelta":"vueltas",
                           clock.stamp(m.history.best,true));
        else std::snprintf(buf,sizeof buf,"Sin vueltas válidas");
        label(buf,x,y+174,17,400,m.history.total?aqua:smoke,.22f);
        std::snprintf(buf,sizeof buf,"%s    /    %s",weatherTitle(m.session.weather),m.session.aids.active()?"Con ayudas":"Sin ayudas");
        label(buf,x,y+196,13.7f,400,muted,.53f);
        auto b=layout.box(A::previousCar),a=layout.box(A::nextCar);
        arrow(A::previousCar,-1);
        arrow(A::nextCar,1);
        label(spec(m.driver.car).name,(cx(a)+cx(b))*.5f,cy(b)+7,22,160,ice,0,.5f);
        ui.rect(track.x,track.y,track.w,track.h,hot(A::track)?mid:control);
        circuitMap({track.x+39,cy(track)},43,m.driver.circuit);
        label(circuitTitle(m.driver.circuit),track.x+81,cy(track)+7,20.3f,track.w-126,ice);
        chevron(track.x+track.w-26,cy(track),8,1);
        const float offset[]={.087f,.288f,.466f,.607f,.748f,.899f};
        const char* headings[]={"FECHA","VUELTA","S1","S2","S3","DIFERENCIA"};
        if(m.history.total) {
            for(unsigned i=0;i<6;++i) ui.text(headings[i],x+w*offset[i],y+223,14.5f,muted,1,i?.5f:0);
            ui.rect(x,y+234,w,1,lineColor);
            for(unsigned i=0;i<m.history.laps.size();++i) {
                auto& lap=m.history.laps[i];
                auto& times=lap.times;
                auto area=layout.box(A::lap,i);
                const bool best=times.lap==m.history.best,focus=i==m.lapCursor;
                float base=cy(area)+7;
                ui.rect(area.x,area.y,area.w,area.h,hot(A::lap,i)?mid:focus?control:V4{.076f,.097f,.124f,.78f});
                if(focus) ui.rect(area.x,area.y,4,area.h,active);
                std::snprintf(buf,sizeof buf,"#%u",m.history.total-i-m.firstLap);
                label(buf,x+16,base,15,w*.064f,smoke);
                std::time_t when=std::time_t(lap.date);
                std::tm local{};
                if(lap.date>0 && localtime_r(&when,&local)) std::strftime(buf,sizeof buf,"%d/%m/%y   %H:%M",&local);
                else std::snprintf(buf,sizeof buf,"Importada");
                label(buf,x+w*offset[0],base,16.5f,.12f*w,muted);
                label(clock.stamp(times.lap,true),x+w*offset[1],base,23.4f,w*.134f,best?aqua:ice,.12f,.5f,1);
                SectorClock split(times.sectors);
                for(unsigned s=0;s<3;++s) {
                    bool fastest=m.history.fastestSectors[s]==times.sectors[s];
                    label(clock.stamp(split[s]),x+w*offset[2+s],base,20.3f,w*.125f,fastest?aqua:ice,.1f,.5f,1);
                }
                if(best) ui.text("RÉCORD",x+w*offset[5],base,16,aqua,.89f,.5f);
                else if(!shownGap(times.lap,m.history.best)) ui.text("EMPATE",x+w*offset[5],base,15.5f,muted,.67f,.5f);
                else label(clock.change(shownGap(times.lap,m.history.best)),x+w*offset[5],base,19,.114f*w,smoke,.12f,.5f,1);
                chevron(right-23,cy(area),7,1,focus?ice:smoke);
            }
            pageBar(m.firstLap,m.history.total,m.lapRows);
            ui.text(touch?"Toca una vuelta para ver sus curvas":pad?"A    Ver curvas       RB / Y    Página":"ENTER    Ver curvas         1 / 2    Página",
                    x+w*.505f,bottom-55,16.5f,muted,.14f,.5f);
        } else {
            float middle=layout.x+layout.w*.5f;
            float cy=y+h*.54f;
            circuitMap({middle,cy-42},102,m.driver.circuit);
            ui.text("Aún no hay tiempos",middle,cy+56,30,ice,-.23f,.5f);
            ui.text("Completa una vuelta válida en contrarreloj con este auto y circuito.",middle,cy+97,18,muted,.18f,.5f);
        }
        pill(A::back,"Volver al garaje");
    }
    void lap() {
        if(m.lapCursor>=m.history.laps.size()) return;
        const auto& lap=m.history.laps[m.lapCursor].times;
        const auto& info=m.maps[unsigned(m.driver.circuit)];
        ui.text(clock.stamp(lap.lap,true),x,y+151,43,aqua,-.77f,0,1);
        char buf[128];
        std::snprintf(buf,sizeof buf,"%s     /     %s",spec(m.driver.car).name,circuitTitle(m.driver.circuit));
        ui.text(buf,x+251,y+146,22.4f,ice,.03f);
        pill(A::back,"Volver a tiempos");
        float gap=22;
        float width=(w-2*gap)/3;
        for(unsigned s=0;s<3;++s) {
            float left=x+s*(width+gap);
            ui.rect(left,y+188,width,64,control);
            std::snprintf(buf,sizeof buf,"SECTOR  %u",s+1);
            ui.text(buf,left+18,y+226,15.7f,muted,.83f);
            ui.text(clock.stamp(SectorClock(lap.sectors)[s]),left+width-18,y+229,24,
                    lap.sectors[s]==m.history.fastestSectors[s]?aqua:ice,.06f,1,1);
        }
        auto rows=(info.turns+2)/3;
        float step=std::min(62.f,(h-319)/rows);
        for(unsigned i=0;i<info.turns;++i) {
            float left=x+(i/rows)*(width+gap);
            float yy=y+274+step*(i%rows);
            float baseline=yy+step*.5f+6;
            ui.rect(left,yy+step-1,width,1,lineColor);
            std::snprintf(buf,sizeof buf,"%02u",i+1);
            ui.text(buf,left+9,baseline,15,lightOrange,.4f);
            label(info.names[i],left+51,baseline,17.7f,width-184,ice);
            label(clock.stamp(lap.corners[i]),left+width-14,baseline,18.6f,110,muted,.1f,1,1);
        }
    }
    void invitation() {
        auto center=x+w*.5f;
        auto cancel=layout.box(A::back);
        chevron(cancel.x+12,cy(cancel),8,-1);
        ui.text("Cancelar",cancel.x+36,cy(cancel)+6,17,ice);
        ui.text("Código de sala",center,y+73,35,ice,-.44f,.5f,1);
        ui.text("Introduce los ocho números que aparecen en la pantalla del anfitrión.",
                center,y+106,16,muted,.12f,.5f);
        for(unsigned i=0;i<8;++i) {
            float x0=center-241+58*i+(i>=4?24.f:0);
            bool here=i==m.input.size() || m.replaceName;
            ui.rect(x0,y+137,52,66,here?mid:control);
            ui.rect(x0,y+201,52,2,here?active:i<m.input.size()?aqua:smoke);
            if(i<m.input.size()) ui.text(std::string_view(m.input).substr(i,1),x0+26,y+181,32,ice,0,.5f);
        }
        for(unsigned i=0;i<12;++i) {
            auto action=i==9?A::erase:i==11?A::accept:A::character;
            unsigned k=i==10?9:i;
            unsigned slot=action==A::character?k:0;
            auto b=layout.box(action,slot);
            bool focus=pad && i==m.letter;
            bool done=i==11 && m.input.size()==8;
            ui.rect(b.x,b.y,b.w,b.h,focus?ice:done?active:hot(action,slot)?mid:control);
            auto title=i==9?"Borrar":i==11?"Consultar":keyCaps[k];
            label(title,cx(b),cy(b)+(action==A::character?9:6),action==A::character?26:19,b.w-20,
                  focus || done?deep:i==11?muted:ice,.08f,.5f);
        }
        if(m.message.empty())
            ui.text("Comprueba el auto y el circuito antes de unirte.",center,bottom-17,16,muted,.12f,.5f);
    }
    void edit() {
        auto left=layout.box(A::character).x;
        auto fieldW=816.f;
        bool host=m.page==Page::server;
        auto prompt=host?"Servidor de la liga":m.page==Page::create?"Nuevo piloto":"Renombrar piloto";
        ui.text(prompt,x+w*.5f,y+77,34,ice,-.46f,.5f);
        auto cancel=layout.box(A::back);
        chevron(cancel.x+12,cy(cancel),8,-1);
        ui.text("Cancelar",cancel.x+36,cy(cancel)+6,17,ice);
        ui.rect(left,y+104,fieldW,72,control);
        ui.rect(left,y+174,fieldW,2,active);
        float textX=left+20;
        float type=host?22.f:27.f;
        std::string_view input=m.input;
        if(host) {
            // The URL alphabet is ASCII. Keep the insertion point and
            // end of long host names visible on the smallest safe area.
            if(input.size()>110) input.remove_prefix(input.size()-110);
            while(ui.measure(input,type)>fieldW-167) input.remove_prefix(1);
            if(input.size()!=m.input.size()) {
                ui.text("...",textX,y+150,type,muted);
                textX+=24;
            }
        }
        auto width=ui.measure(input,type);
        if(m.replaceName) ui.rect(textX-3,y+119,width+9,40,V4{.147f,.362f,.515f,1});
        auto empty=host?"liga.ejemplo.com":"Nombre del piloto";
        ui.text(input.empty()?std::string_view(empty):input,textX,y+150,type,input.empty()?smoke:ice);
        if(!m.replaceName) ui.rect(textX+2+width,y+121,2,36,lightOrange);
        auto length=std::count_if(m.input.begin(),m.input.end(),[](unsigned char c){return (c&0xc0)!=0x80;});
        char buf[40];
        std::snprintf(buf,sizeof buf,"%d / %d",int(length),host?int(online::maxOrigin):int(RecordBook::nameLimit));
        ui.text(buf,left+fieldW-20,y+147,17,muted,.61f,1);
        for(unsigned i=0;i<40;++i) {
            auto b=layout.box(A::character,i);
            bool focus=pad && m.letter==i;
            ui.rect(b.x,b.y,b.w,b.h,focus?ice:hot(A::character,i)?mid:control);
            ui.text(editorKey(m,i),cx(b),cy(b)+8.8f,25,focus?deep:ice,0,.5f);
        }
        const char* labels[]={host?"https://":"Aa",host?"Servidor local":"Espacio","Borrar","Guardar"};
        for(unsigned i=0;i<4;++i) {
            auto b=layout.box(lastRow[i]);
            bool focus=pad && m.letter==40+i;
            pill(lastRow[i],labels[i],ice,i==3 || (i==0 && m.lower && !host));
            if(focus) ui.rect(b.x,b.y,b.w,5,aqua);
        }
        if(m.message.empty() && host)
            ui.text("Usa un dominio sin ruta. Guardar la dirección no inicia la conexión.",
                    x+w*.5f,bottom-15,16,muted,.12f,.5f);
        else if(m.message.empty() && !touch)
            ui.text(pad?"A    Escribir       X    Borrar       Menú    Guardar":"Escribe con el teclado y pulsa Enter para guardar",
                    x+w*.5f,bottom-15,16,muted,.12f,.5f);
    }
    unsigned handbook() {
        auto n=unsigned(*m.guide);
        const auto& page=guidePages[n];
        ui.rect(0,0,fullW,fullH,V4{.017f,.026f,.043f,.94f});
        emblem(ui,x,y+30,23,active);
        ui.text("GUÍA DEL PILOTO",x+48,y+49,21.5f,ice,1.2f);
        float left=x+333,width=right-left;
        label(touch?"Toca un tema para ver los pasos":pad?"Cruceta    Elegir tema        A    Abrir sección        B    Volver":
              "Flechas    Elegir tema        Intro    Abrir sección        Esc    Volver",right,y+47,16,width,smoke,.14f,1);
        ui.rect(0,y+81,fullW,1,lineColor);
        char buf[96];
        for(unsigned i=0;i<hubTitles.size();++i) {
            auto b=layout.box(A::chapter,i);
            bool selected=i==n;
            auto fill=selected?mid:hot(A::chapter,i)?control:V4{.08f,.121f,.173f,.58f};
            ui.rect(b.x,b.y,b.w,b.h,fill);
            if(selected) ui.rect(b.x,b.y,4,b.h,active);
            std::snprintf(buf,sizeof buf,"%02u",i+1);
            ui.text(buf,b.x+24,cy(b)+5,14.4f,selected?lightOrange:smoke,.5f);
            ui.text(guidePages[i].name,b.x+67,cy(b)+6,18.5f,selected?ice:muted,.07f);
            if(selected) chevron(b.x+b.w-22,cy(b),7,1,aqua);
        }
        std::snprintf(buf,sizeof buf,"%02u    /    %s",n+1,hubTitles[n]);
        ui.text(buf,left,y+125,14,aqua,1.18f);
        label(page.title,left,y+172,35,width-230,ice,-.67f,0,1);
        auto venue=*m.guide==HubTab::school?lessons.front().circuit:m.driver.circuit;
        circuitMap({right-52,y+149},83,venue);
        label(circuitTitle(venue),right-115,y+146,15.3f,131,ice,.31f,1);
        const auto& map=m.maps[unsigned(venue)];
        std::snprintf(buf,sizeof buf,"%.3f km",map.length/1000);
        label(buf,right-115,y+167,14.2f,120,smoke,.23f,1);
        float top=y+208,step=(h-339)/3;
        for(unsigned i=0;i<3;++i) {
            auto& s=page.steps[i];
            float at=top+i*step;
            ui.rect(left,at,width,1,lineColor);
            float base=at+.415f*step;
            ui.circle({left+17,base-5},15,mid);
            std::snprintf(buf,sizeof buf,"%u",i+1);
            ui.text(buf,left+17,base+.5f,15.5f,ice,0,.5f);
            label(s.title,left+52,base+2,22.2f,width-253,ice,-.06f);
            label(s.line,left+52,base+32,17.4f,width-58,smoke,.1f);
            ui.rect(right-173,base-25,173,37,control);
            label(s.shortcut(touch,pad),right-86.5f,base,16.5f,155,aqua,.08f,.5f);
        }
        ui.rect(left,top+3*step,width,1,lineColor);
        pill(A::back,touch?"Volver":pad?"B    Volver":"Esc    Volver");
        auto b=layout.box(A::visit);
        float tipX=layout.box(A::back).x+242;
        ui.text("CONSEJO",tipX,cy(b)-9,13.4f,lightOrange,1.24f);
        label(page.tip,tipX,cy(b)+17,16.8f,b.x-tipX-24,ice,.09f);
        ui.gradient(b.x,b.y,b.w,b.h,hot(A::visit)?V4{1,.66f,.29f,1}:lightOrange,active);
        std::snprintf(buf,sizeof buf,"Abrir %s",*m.guide==HubTab::online?"liga":page.name);
        label(buf,b.x+24,cy(b)+8,22.6f,b.w-67,deep,-.35f,0,1);
        chevron(b.x+b.w-27,cy(b),8,1,deep);
        return ui.count;
    }
    unsigned paint() {
        if(m.guide) return handbook();
        // Blend the left column into the stage without a hard vertical edge.
        float edge=x+w*.202f;
        ui.gradient(0,0,edge,fullH,deep,V4{.017f,.026f,.044f,.87f});
        ui.gradient(edge,0,w*.206f,fullH,V4{.017f,.026f,.044f,.87f},clear);
        if(m.page==Page::hub && m.hub.showroom() && !m.testing()) {
            ui.gradient(0,0,fullW,y+203,deep,clear,true);
            ui.gradient(0,bottom-225,fullW,fullH-bottom+225,clear,deep,true);
        } else if(m.page==Page::drivers) {
            ui.rect(0,0,fullW,fullH,V4{.012f,.024f,.043f,.57f});
            ui.gradient(0,0,x+w*.72f,fullH,deep,clear);
        } else if(m.page!=Page::cars) ui.rect(0,0,fullW,fullH,V4{.016f,.027f,.042f,.923f});
        if(!m.editing()) top();
        switch(m.page) {
            case Page::hub: drawHub(ui,m,layout,touch,pad);break;
            case Page::cars: car();break;
            case Page::drivers: drivers();break;
            case Page::routes: routes();break;
            case Page::format: format();break;
            case Page::settings: settings();break;
            case Page::peripherals: peripherals();break;
            case Page::awards: awards();break;
            case Page::history: history();break;
            case Page::lap: lap();break;
            case Page::invitation: invitation();break;
            case Page::create: case Page::rename: case Page::server: edit();break;
        }
        if(!m.message.empty() || !m.storage) {
            auto warning=m.message.empty()?"Modo invitado. Los tiempos no se guardarán.":m.message.c_str();
            ui.text(warning,x+w*.5f,bottom-10,16.3f,lightOrange,.34f,.5f);
        }
        return ui.count;
    }
};
}
unsigned drawGarage(std::span<OverlayVertex> vertices,const Atlas& atlas,const Request& request) {
    return Screen(vertices,atlas,request).paint();
}
}
