#include "Painter.hpp"
#include "ClockDisplay.hpp"
#include "GarageLayout.hpp"
#include <ctime>

namespace autodromo {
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
            ui.text(name,cx(b),y+49,17,selected || hot(a)?ice:smoke,1,.5f);
        };
        tab(A::home,"GARAJE",m.page==Page::cars || m.page==Page::routes || m.page==Page::format);
        tab(A::drivers,"PILOTOS",m.page==Page::drivers);
        tab(A::history,"TIEMPOS",m.page==Page::history || m.page==Page::lap);
        // Helmet silhouette and visor, anchored to the measured driver name.
        auto box=layout.box(A::drivers,1);
        if(hot(A::drivers,1)) ui.rect(box.x,box.y,box.w,box.h,control);
        float nx=right-26;
        auto length=std::min(176.f,ui.measure(m.driver.name,19));
        float center=nx-length-32;
        ui.circle({center,y+41},20,mid);
        ui.circle({center,y+40},11,ice);
        ui.rect(center-11,y+40,22,10,ice);
        ui.rect(center-2,y+38,15,6,mid);
        ui.rect(center-12,y+48,24,2,active);
        label(m.driver.name,nx,y+48,19,176,ice,.25f,1);
        ui.line({right-11,y+39},{right-5,y+45},1.8f,muted);
        ui.line({right-5,y+45},{right+1,y+39},1.8f,muted);
    }
    void circuitMap(V2 c,float size) {
        auto& outline=m.maps[unsigned(m.driver.circuit)];
        const auto& points=outline.points;
        float scale=m.driver.circuit==Circuit::panorama?-size:size;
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
    void car() {
        const auto& car=spec(m.driver.car);
        auto order=unsigned(m.driver.car);
        const float lead=y+h*.232f;
        char buf[94];
        const char* categories[]={"DEPORTIVO","GRAN TURISMO","CIRCUITO"};
        ui.rect(x,lead-14,4,16,active);
        ui.text(categories[order],x+14,lead,15.1f,ice,1.92f);
        std::string_view model=car.title;
        auto name=model.substr(0,model.find(' '));
        auto variant=model.substr(name.size()+1);
        float font=std::min(73.f,(w*.304f)/ui.measure(model,1,0,1));
        float base=lead+72;
        ui.text(name,x-3,base,font,ice,-1.55f,0,1);
        ui.text(variant,x+ui.measure(name,font,-1.55f,1)+12,base,font,active,-1.55f,0,1);
        std::snprintf(buf,sizeof buf,"%s     /     6 MARCHAS     /     TRACCIÓN TRASERA",car.engine);
        label(buf,x+2,base+34,13.6f,329,muted,.51f);
        float row=lead+145;
        auto attribute=[&](int id,const char* title,float number,const char* unit) {
            float xx=x+id*111.f;
            ui.text(title,xx,row,13.3f,smoke,.63f);
            std::snprintf(buf,sizeof buf,"%ld",std::lround(number));
            ui.text(buf,xx,row+36,29.3f,ice,-.9f,0,1);
            ui.text(unit,xx+ui.measure(buf,29.3f,-.9f,1)+6,row+36,14.4f,muted,.2f);
        };
        attribute(0,"POTENCIA",car.peakKW(),"kW");
        attribute(1,"PAR",car.peakTorque(),"Nm");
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
        std::snprintf(buf,sizeof buf,"0%u   /   03",order+1);
        ui.text(buf,axis,cy(prev)+4,20,ice,1.27f,.5f);
        for(unsigned i=0;i<3;++i)
            ui.rect(axis-44+31*i,cy(prev)+17,26,3,i==order?active:mid);
        if(m.canResume) {
            auto b=layout.box(A::resume);
            ui.rect(b.x,b.y,b.w,b.h,hot(A::resume)?mid:ink);
            ui.tri({b.x+18,cy(b)-9},{b.x+32,cy(b)},{b.x+18,cy(b)+9},aqua);
            ui.text("CONTINUAR",cx(b)+11,cy(b)-1,17.3f,ice,1,.5f);
            ui.text(spec(m.liveCar).name,cx(b)+11,cy(b)+18,14.5f,muted,.52f,.5f);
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
        circuitMap({track.x+45,cy(track)},78);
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
        constexpr const char* lightNames[]={"Día","Tarde","Atardecer"};
        ui.text(lightNames[unsigned(m.light)],lx,light.y+57,22,ice,-.19f);
        sun(lx+10,light.y+80,10);
        for(int i=0;i<3;++i) ui.rect(lx+33+25*i,light.y+79,20,3,i==int(m.light)?active:mid);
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
        const char* tip=touch?"Arrastra para girar el auto":pad?"Arriba   Pilotos        Abajo   Tiempos":"Arrastra para girar el auto      /      U   Pilotos      F   Tiempos";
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
        if(!m.storage) return;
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
            m.session.mixed?"Dos autos de cada modelo":"Mismo auto para toda la parrilla","Sin cronómetro ni rivales"};
        for(unsigned i=0;i<3;++i) {
            auto b=option(A::rule,i);
            bool focus=i==m.choice;
            SessionConfig rule{Discipline(i)};
            modeIcon(i,{cx(b),cy(b)-63},focus?lightOrange:muted);
            label(rule.title(),cx(b),cy(b)+31,32,b.w-45,ice,-.55f,.5f);
            label(first[i],cx(b),cy(b)+75,18.4f,b.w-30,ice,.02f,.5f);
            label(second[i],cx(b),cy(b)+101,16,b.w-30,smoke,.06f,.5f);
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
        ui.text("PILOTO ACTIVO",b.x,b.y-105,14.7f,smoke,1.2f);
        label(m.driver.name,b.x,b.y-59,34,b.w-12,ice,-.25f);
        ui.text("Los tiempos se guardan en este dispositivo.",b.x,b.y-25,15.4f,muted);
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
        auto b=layout.box(A::previousCar),a=layout.box(A::nextCar);
        arrow(A::previousCar,-1);
        arrow(A::nextCar,1);
        label(spec(m.driver.car).name,(cx(a)+cx(b))*.5f,cy(b)+7,22,160,ice,0,.5f);
        ui.rect(track.x,track.y,track.w,track.h,hot(A::track)?mid:control);
        circuitMap({track.x+39,cy(track)},43);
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
            circuitMap({middle,cy-42},102);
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
    void edit() {
        auto left=layout.box(A::character).x;
        auto fieldW=816.f;
        auto prompt=m.page==Page::create?"Nuevo piloto":"Renombrar piloto";
        ui.text(prompt,x+w*.5f,y+77,34,ice,-.46f,.5f);
        auto cancel=layout.box(A::back);
        chevron(cancel.x+12,cy(cancel),8,-1);
        ui.text("Cancelar",cancel.x+36,cy(cancel)+6,17,ice);
        ui.rect(left,y+104,fieldW,72,control);
        ui.rect(left,y+174,fieldW,2,active);
        float textX=left+20;
        if(m.replaceName) ui.rect(textX-3,y+119,ui.measure(m.input,27)+9,40,V4{.147f,.362f,.515f,1});
        ui.text(m.input.empty()?"Nombre del piloto":m.input,textX,y+150,27,m.input.empty()?smoke:ice);
        if(!m.replaceName) ui.rect(textX+2+ui.measure(m.input,27),y+121,2,36,lightOrange);
        auto length=std::count_if(m.input.begin(),m.input.end(),[](unsigned char c){return (c&0xc0)!=0x80;});
        char buf[40];
        std::snprintf(buf,sizeof buf,"%d / 16",int(length));
        ui.text(buf,left+fieldW-20,y+147,17,muted,.61f,1);
        for(unsigned i=0;i<40;++i) {
            auto b=layout.box(A::character,i);
            bool focus=pad && m.letter==i;
            ui.rect(b.x,b.y,b.w,b.h,focus?ice:hot(A::character,i)?mid:control);
            ui.text((m.lower?lowerCaps:keyCaps)[i],cx(b),cy(b)+8.8f,25,focus?deep:ice,0,.5f);
        }
        const char* labels[]={"Aa","Espacio","Borrar","Guardar"};
        for(unsigned i=0;i<4;++i) {
            auto b=layout.box(lastRow[i]);
            bool focus=pad && m.letter==40+i;
            pill(lastRow[i],labels[i],ice,i==3 || (i==0 && m.lower));
            if(focus) ui.rect(b.x,b.y,b.w,5,aqua);
        }
        if(m.message.empty() && !touch)
            ui.text(pad?"A    Escribir       X    Borrar       Menú    Guardar":"Escribe con el teclado y pulsa Enter para guardar",
                    x+w*.5f,bottom-15,16,muted,.12f,.5f);
    }
    unsigned paint() {
        // Blend the left column into the stage without a hard vertical edge.
        float edge=x+w*.202f;
        ui.gradient(0,0,edge,fullH,deep,V4{.017f,.026f,.044f,.87f});
        ui.gradient(edge,0,w*.206f,fullH,V4{.017f,.026f,.044f,.87f},clear);
        if(m.page==Page::drivers) {
            ui.rect(0,0,fullW,fullH,V4{.012f,.024f,.043f,.57f});
            ui.gradient(0,0,x+w*.72f,fullH,deep,clear);
        } else if(m.page!=Page::cars) ui.rect(0,0,fullW,fullH,V4{.016f,.027f,.042f,.923f});
        if(!m.editing()) top();
        switch(m.page) {
            case Page::cars: car();break;
            case Page::drivers: drivers();break;
            case Page::routes: routes();break;
            case Page::format: format();break;
            case Page::history: history();break;
            case Page::lap: lap();break;
            case Page::create: case Page::rename: edit();break;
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
