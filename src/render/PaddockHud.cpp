#include "Painter.hpp"
#include "GarageLayout.hpp"
#include "ClockDisplay.hpp"

namespace autodromo {
namespace {
using namespace hud;
using A=GarageAction;
using Box=phone::Box;
constexpr V4 midnight{.027f,.044f,.071f,.94f};
constexpr V4 slab{.077f,.101f,.144f,.98f};
constexpr V4 focus{.128f,.166f,.214f,.97f};
constexpr V4 faintLine{.46f,.62f,.75f,.24f};
constexpr V4 amber{1,.66f,.28f,1};
constexpr V4 carbon{.052f,.071f,.09f,1};
constexpr const char* parts[]{"Motor","Frenos","Neumáticos"};
constexpr const char* sectionNames[]{"Licencias","Campeonatos","Autos y mejoras","Reglajes","Personalización","Contratos","Contrarreloj","Fin de semana","Multijugador"};
float midY(Box b) {return b.y+b.h*.5f;}
template<class... T> std::string format(const char* pattern,T... args) {
    char buffer[180];
    std::snprintf(buffer,sizeof buffer,pattern,args...);
    return buffer;
}
constexpr V4 medalColor(Medal m) {
    return m==Medal::gold?V4{1,.797f,.326f,1}:m==Medal::silver?V4{.805f,.89f,.992f,1}:V4{.969f,.617f,.416f,1};
}
struct Card {std::string title,value;Medal medal{};};
Card option(const GarageView& m,unsigned row) {
    auto& s=m.session;
    auto& hub=m.hub;
    auto& state=hub.stable;
    auto car=m.driver.car;
    auto& owned=state.car(car);
    auto clockCard=[&](Event event,std::string title,std::string pending) {
        Display display;
        double best=state.best(event);
        auto medal=objective(event).grade(best);
        if(medal==Medal::none) return Card{title,pending};
        return Card{title,format("%s   /   %s",medalName(medal),display.stamp(best,true)),medal};
    };
    switch(hub.tab) {
        case HubTab::school:
            if(hub.advanced) {
                unsigned id=hub.tier*3+row;
                auto& task=exercises[id];
                Medal earned=state.training[id];
                return {format("%c%u     %s",'C'-int(hub.tier),row+1,task.title()),
                        earned==Medal::none?"Practicar":medalName(earned),earned};
            }
            return clockCard({EventKind::school,row},lessons[row].title,
                             row<state.license?"Aprobada":row==state.license?"Disponible":"Bloqueada");
        case HubTab::cups: {
            auto& table=state.season(row,hub.records() && row==hub.row?hub.seasonsBack:0);
            return {row?"Internacional":"Copa del Pacífico",
                    hub.records()?format("Temporada %02u",table.season):format("%u / 3",table.rounds)};
        }
        case HubTab::dealer: {
            if(row<cars.size()) return {spec(Car(row)).name,state.car(Car(row)).owned?"En garaje":format("%u CR",prices[row])};
            unsigned bit=1u<<(row-4);
            return {parts[row-4],!(owned.upgrades&bit)?format("%u CR",price(car,Item(bit))):
                    s.setup.upgrades&bit?"Instalada":"Guardada"};
        }
        case HubTab::workshop:
            if(hub.advanced) {
                auto& t=s.setup.tune;
                switch(row) {
                    case 0:return {"Freno delantero",format("%.0f %%",200*t.brakeShare(true))};
                    case 1:return {"Presión trasera",format("%d kPa",s.setup.cold(2))};
                    case 2:return {"Compresión",format("%+.1f %%",7.5*t.bump)};
                    case 3:return {"Rebote",format("%+.1f %%",7.5*t.rebound)};
                    case 4:return {"Estabilizadoras",t.bars?format("%s +%d %%",t.bars>0?"Del.":"Tras.",9*std::abs(t.bars)):"De serie"};
                    case 5:return {"Bloqueo en retención",format("%+d %%",14*t.coast)};
                    case 6:return {"Carga delantera",format("%d %%",42+t.aero)};
                    default:return {"Relación final",format("%.3f   /   1",t.finalDrive(spec(car)))};
                }
            }
            switch(row) {
                case 0:return {"Caja",spec(car).electric()?"Relación fija":s.setup.shiftLabel()};
                case 1:return {"Suspensión",format("%+.0f %%",(s.setup.springRate()-1)*100)};
                case 2:return {"Bloqueo diferencial",format("%+.0f %%",(s.setup.lockRate()-1)*100)};
                case 3:return {"Carga aerodinámica",format("%+.0f %%",(s.setup.downforce()-1)*100)};
                case 4:return {"Presión en frío",s.setup.tune.rearPressure?
                    format("%d / %d kPa",s.setup.cold(0),s.setup.cold(2)):format("%u kPa",s.setup.pressure)};
                case 5:return spec(car).electric()?Card{"Batería","100 %"}:Card{"Combustible",format("%u L",s.setup.fuel)};
                case 6:return {"Neumático",compoundName(s.setup.compound)};
                default:return {"Restaurar de serie","Ajustar"};
            }
        case HubTab::design:
            switch(row) {
                case 0:return {"Pintura",paints[s.paint.color].name};
                case 1:return {"Diseño",decals[s.paint.design]};
                case 2:return {"Dorsal",format("%02u",s.paint.number)};
                case 3:return {"Número en el auto",s.sponsor?"De equipo":badges[s.paint.badge]};
                case 4:return {"Acabado",paintFinishes[s.paint.finish]};
                case 5:return {"Color secundario",s.paint.accent?paints[s.paint.accent].name:"Automático"};
                case 6:return {"Llantas",paints[s.paint.rims].name};
                default:return {"Pinzas de freno",paints[s.paint.calipers].name};
            }
        case HubTab::teams:
            return {sponsors[row+1].team,state.team==row+1?"En vigor":state.license>row?"Disponible":format("Licencia %c",'C'-int(row))};
        case HubTab::challenges:
            if(!row) return clockCard({EventKind::weekly,state.week},"Reto semanal",
                                      format("%u CR",objective({EventKind::weekly,state.week}).bonus));
            return clockCard({EventKind::challenge,row-1},challenges[row-1].title,format("%u CR",challenges[row-1].bonus));
        case HubTab::rules:
            switch(row) {
                case 0:return {"Clasificación",s.weekend.qualifying?"Vuelta lanzada":"Sin sesión"};
                case 1:return {"Parrilla",s.lineup()};
                case 2:return {"Comisarios",s.weekend.stewards?"Activos":"No"};
                case 3:return {"Parada en boxes",s.weekend.strategy?pitTitle(s.weekend.pit):"Sin paradas"};
                case 4:return {"Clima y luz",s.weekend.changing?"Dinámicos":"Fijos"};
                case 5:return {"Vueltas",std::to_string(s.laps)};
                case 6:return {"Dificultad",s.difficulty()};
                default:return {"Próximo juego",compoundName(s.weekend.tires)};
            }
        case HubTab::online: {
            const auto& l=hub.league;
            Display clock;
            switch(row) {
                case League::times:return {"Clasificación",l.weekly?"Semanal":"Histórica"};
                case League::publish:{
                    double lap=m.history.online(l.weekly);
                    return {"Publicar mi vuelta",lap?clock.stamp(lap,true):"Sin marca"};
                }
                case League::ghost:return {"Elegir fantasma",l.selected()?format("P%u    %s",l.selected()->place,l.selected()->name.c_str()):"Sin selección"};
                case League::cached:return {"Fantasma guardado","Sin conexión"};
                case League::duel:return {"Duelo en vivo",l.access.mode==online::Match::host?"Crear sala":
                              l.access.mode==online::Match::visit?"Con código":"Puntuable"};
                case League::server:return {"Servidor",l.origin.starts_with("https://")?"HTTPS":"Local"};
                case League::available:return {"Parrillas abiertas",l.queue()?format("%u / %zu",l.opening,l.board.openings.size()):
                                !l.loaded?"Consultar":l.board.openings.empty()?"Sin pilotos":"Actualizar"};
                default:return {"Ranking de duelos",l.board.skillRank?format("P%u",l.board.skillRank):"Elo"};
            }
        }
    }
    return {};
}
// The calendar and scorecard share the same three meeting numbers. The
// player can compare seasons without changing the active event or car.
V4 finishColor(unsigned place) {
    return place==1?medalColor(Medal::gold):place==2?medalColor(Medal::silver):
           place==3?medalColor(Medal::bronze):muted;
}
void calendar(Painter& ui,const GarageLayout& l,const Hub& hub,const Standings& table,const auto& text) {
    auto second=l.box(A::item,1);
    float x=second.x,w=second.w,top=second.y+second.h+32;
    float step=std::min(51.f,(l.y+l.h-(hub.records()?158.f:119.f)-top)/3.15f);
    text("CALENDARIO",x,top,12.5f,w*.48f,muted,1.21f);
    text(format("TEMPORADA   %02u",table.season),x+w,top,12.5f,w*.49f,aqua,.69f,1);
    for(unsigned i=0;i<3;++i) {
        auto event=meeting({hub.row?EventKind::world:EventKind::regional,i});
        unsigned place=table.places[i][0];
        float base=top+step*(i+1);
        bool next=i==table.rounds;
        V4 colour=next?aqua:place?finishColor(place):muted;
        ui.rect(x,base-step*.58f,w,1,faintLine);
        text(format("%02u",i+1),x+2,base,16,30,colour,.22f,0,1);
        text(circuitInfo(event.circuit).title,x+39,base,16,w*.48f,next?ice:muted);
        text(event.evolving?"Variable":weatherTitle(event.weather),x+w*.595f,base,14,w*.22f,muted);
        text(place?format("P%u",place):format("%u v.",event.laps),x+w-3,base,15.8f,.15f*w,colour,.1f,1,1);
    }
}
void scorecard(Painter& ui,const GarageView& m,const GarageLayout& l,float x,float w,const auto& text) {
    const auto& hub=m.hub;
    const auto& current=hub.stable.championships[hub.row];
    const auto& earlier=hub.stable.archive[hub.row];
    const auto& table=hub.stable.season(hub.row,hub.seasonsBack);
    float y=l.y;
    text(format("CLASIFICACIÓN    /    TEMPORADA %02u",table.season),x,y+186,13,w*.66f,aqua,1.04f);
    text(table.season!=current.season?"ARCHIVO":table.rounds==3?"FINAL":"EN CURSO",x+w,y+186,13,w*.27f,muted,.8f,1);
    text(hub.event().title(),x,y+227,29,w,ice,-.35f,0,1);
    auto ids=table.order();
    text("POS.",x+10,y+263,12,44,muted,.3f);
    text("PILOTO",x+69,y+263,12,w*.20f,muted,.74f);
    auto stage=[&](unsigned i){return x+w*(.47f+.098f*i);};
    for(unsigned i=0;i<3;++i)
        text(format("%02u",i+1),stage(i),y+263,12,47,muted,.41f,.5f);
    text("PTS",x+w*.837f,y+263,12,57,muted,.51f,1);
    text("DIF.",x+w-13,y+263,12,52,muted,.41f,1);
    float step=std::min(51.f,(l.h-433.f)/6.f);
    for(unsigned pos=0;pos<6;++pos) {
        unsigned id=ids[pos];
        float top=y+274+pos*step,base=top+.5f*step+5;
        V4 tint=id?ice:aqua;
        ui.gradient(x,top,w,step-2,id?slab:V4{.076f,.233f,.226f,1},id?midnight:V4{.06f,.115f,.143f,1});
        ui.rect(x,top,3,step-2,id?(table.rounds?finishColor(pos+1):focus):aqua);
        text(table.rounds?std::to_string(pos+1):"-",x+26,base,18,32,tint,0,.5f,1);
        auto name=id?std::string_view(entrants[id].name):std::string_view(m.driver.name);
        text(name.empty()?"Tú":name,x+69,base,16.6f,w*.41f-70,tint,.05f,0,1);
        for(unsigned i=0;i<3;++i) {
            unsigned rank=table.places[i][id];
            auto middle=stage(i);
            if(rank && rank<=3) {
                auto colour=finishColor(rank);
                colour.w=.134f;
                ui.rect(middle-19,base-17,38,24,colour);
            }
            text(rank?std::to_string(rank):"-",middle,base,15.6f,42,rank?finishColor(rank):muted,0,.5f,1);
        }
        text(std::to_string(table.points[id]),x+w*.837f,base+1,19,54,tint,.08f,1,1);
        auto gap=table.points[ids[0]]-table.points[id];
        text(!table.rounds || !pos?"-":gap?format("-%u",gap):"=",x+w-13,base,15,w*.11f,muted,.05f,1);
    }
    float note=y+274+6*step+22;
    text("El desempate se decide por mejores puestos y luego por la última carrera.",x,note,13.7f,w,muted,.04f);
    unsigned titles=0,podiums=0,wins=0;
    auto count=[&](const Standings& year) {
        if(year.rounds==3 && year.position()==1) ++titles;
        wins+=year.finishes(0,1);
        podiums+=year.finishes(0,1)+year.finishes(0,2)+year.finishes(0,3);
    };
    for(auto& year:earlier) count(year);
    count(current);
    auto q=l.box(A::item,1);
    text(format("Total    /    %u %s    /    %u %s    /    %u %s",titles,titles==1?"título":"títulos",
                wins,wins==1?"victoria":"victorias",podiums,podiums==1?"podio":"podios"),
         q.x,note,14.3f,q.w,titles?finishColor(1):aqua,.17f);
}
}

void drawHub(hud::Painter& ui,const GarageView& m,const GarageLayout& l,bool touch,bool pad) {
    using namespace hud;
    auto& hub=m.hub;
    auto& stable=hub.stable;
    auto car=m.driver.car;
    auto& equipment=stable.car(car);
    auto& s=m.session;
    auto event=hub.event();
    unsigned index=hub.row;
    const float x=l.x+38,y=l.y,r=l.x+l.w-38,b=l.y+l.h;
    auto text=[&](std::string_view label,float left,float base,float size,float width,V4 color=ice,
                  float tracking=0.f,float align=0.f,int face=0) {
        float scale=std::min(1.f,width/std::max(1.f,ui.measure(label,size,tracking,face)));
        ui.text(label,left,base,size*scale,color,tracking*scale,align,face);
    };
    auto hot=[&](A action,unsigned i=0){return m.hover==GarageHit{action,i};};
    for(unsigned i=0;i<hubTitles.size();++i) {
        auto q=l.box(A::section,i);
        bool on=i==unsigned(hub.tab);
        ui.rect(q.x,q.y,q.w-1,q.h,on?focus:hot(A::section,i)?slab:midnight);
        if(on) ui.rect(q.x,q.y+q.h-2,q.w-1,2,aqua);
        text(hubTitles[i],q.x+q.w*.5f,midY(q)+5,14,q.w-10,on?aqua:ice,.65f,.5f);
    }
    auto first=l.box(A::item);
    float side=first.w;
    if(hub.tab==HubTab::workshop || hub.tab==HubTab::school || hub.tab==HubTab::cups) {
        bool school=hub.tab==HubTab::school,cups=hub.tab==HubTab::cups;
        const char* section=cups?(hub.advanced?"Palmarés":"Campeonatos"):school?(hub.advanced?"Ejercicios":"Licencias"):(hub.advanced?"Dinámica":"Reglajes");
        text(section,x,y+196,29,side-194,ice,-.4f,0,1);
        auto q=l.box(A::tuning);
        ui.rect(q.x,q.y,q.w,q.h,hot(A::tuning)?focus:slab);
        auto target=cups?(hub.advanced?"Copa":"Posiciones"):school?(hub.advanced?"Licencias":"Ejercicios"):(hub.advanced?"Reglajes":"Dinámica");
        auto label=format("%s%s",touch?"":pad?"Y    ":"L    ",target);
        text(label,q.x+q.w*.5f-7,midY(q)+5,16,q.w-35,aqua,.15f,.5f);
        V2 tip{q.x+q.w-18,midY(q)};
        for(float delta:{-5.f,5.f}) ui.line(tip-V2{5,delta},tip,1.7f,aqua);
    } else {
        text(sectionNames[unsigned(hub.tab)],x,y+196,29,side-120,ice,-.4f,0,1);
        text(stable.credential(),x+side-2,y+194,15,110,aqua,.34f,1);
    }
    for(unsigned i=0;i<hub.count();++i) {
        auto q=l.box(A::item,i);
        auto line=option(m,i);
        bool on=i==index;
        V4 end=on?V4{.12f,.19f,.215f,.98f}:hot(A::item,i)?focus:slab;
        ui.gradient(q.x,q.y,q.w,q.h,end,midnight);
        if(on) ui.rect(q.x,q.y,3,q.h,orange);
        auto center=midY(q);
        text(line.title,q.x+19,center+6,17,side*.55f,on?ice:muted,.08f);
        text(line.value,q.x+side-15,center+5,15,side*.38f,
             line.medal!=Medal::none?medalColor(line.medal):on?aqua:muted,.14f,1);
        if(hub.tab==HubTab::design && (i==0 || i>=5)) {
            auto id=i==0?s.paint.color:i==5?s.paint.accent:i==6?s.paint.rims:s.paint.calipers;
            if(id) {
                auto c=paints[id].rgb;
                float dx=q.x+side*.605f;
                ui.rect(dx-1,center-7,14,14,muted);
                ui.rect(dx,center-6,12,12,V4{float(c>>16),float(c>>8&255),float(c&255),255}/255.f);
            }
        }
    }
    const float a=x+side+40,w=r-a;
    const auto info=[&](const char* label,std::string_view title,std::string_view subtitle) {
        text(label,a,y+191,13,w,aqua,1.32f);
        text(title,a,y+239,35,w,ice,-.38f,0,1);
        text(subtitle,a,y+273,17,w,muted,.14f);
        ui.rect(a,y+296,w,1,faintLine);
    };
    auto metric=[&](unsigned i,unsigned count,const char* label,std::string_view value,V4 color=ice) {
        float width=w/count,left=a+width*i;
        text(label,left,y+339,12,width-12,muted,.96f);
        text(value,left,y+379,25,width-14,color,0,0,1);
    };
    auto notice=[&](std::string_view title,std::string_view tip,V4 color=aqua) {
        ui.gradient(a-16,b-204,w+16,83,midnight,V4{.048f,.068f,.10f,.84f});
        ui.rect(a-16,b-204,2,83,color);
        text(title,a+4,b-172,17,w-(hub.tab==HubTab::workshop && hub.advanced?186:24),ice,.05f);
        text(tip,a+4,b-143,15,w-24,muted,.06f);
    };
    std::string action;
    bool enabled=true;
    if(event.kind==EventKind::exercise) {
        auto& drill=exercises[event.round];
        auto goal=objective(event);
        auto medal=stable.training[event.round];
        auto cleared=std::ranges::count_if(stable.training,[](Medal rank){return rank!=Medal::none;});
        text(format("ESCUELA   /   LICENCIA %c    /    %u DE 9 SUPERADOS",'C'-int(hub.tier),unsigned(cleared)),
             a,y+191,13,w-194,aqua,1.06f);
        text(drill.corner,a,y+242,34,w-194,ice,-.3f,0,1);
        text(format("%s   /   C%02u",circuitInfo(goal.circuit).title,drill.turn),
             a,y+276,18,w-184,muted);
        text(format("%s    /    %s",spec(goal.car).name,weatherTitle(goal.weather)),a,y+303,16,w-184,ice);
        const auto& map=m.maps[unsigned(goal.circuit)];
        auto n=unsigned(map.points.size());
        unsigned apex=unsigned(std::lround(map.apex.at(drill.turn-1)*n))%n;
        auto point=[&](unsigned i){return V2{r-93,y+242}+map.points[i%n]*137.f;};
        if(map.turns) {
            for(unsigned i=0;i<n;++i) ui.line(point(i),point(i+1),2.7f,muted);
            for(unsigned i=apex+n-5;i<apex+n+3;++i) ui.line(point(i),point(i+1),4.3f,aqua);
            ui.circle(point(apex),7.3f,ice);
            ui.circle(point(apex),4.5f,orange);
        }
        ui.rect(a,y+327,w,1,faintLine);
        for(unsigned i=0;i<3;++i) {
            auto rank=Medal(i+1);
            V4 tone=medalColor(rank);
            float left=a+w*i/3,cap=w/3-18;
            if(medal>=rank) {
                ui.gradient(left,y+342,cap,91,V4{tone.x,tone.y,tone.z,.18f},V4{});
                ui.rect(left,y+342,2,91,tone);
            }
            float x0=left+10;
            text(medalName(rank),x0,y+361,14,cap-8,tone,.36f);
            auto band=drill.bands()[i];
            std::string value=drill.skill==Technique::exit?format("%.0f %% o más",100-band):
                    format("± %.*f m",drill.skill==Technique::apex?2:0,band);
            text(value,x0,y+395,22,cap-8,ice,.0f,0,1);
            text(format("Tiempo  +%.0f %% máx.",100*(drill.timeFactor[i]-1)),x0,y+423,13,cap-8,muted,.06f);
        }
        notice(drill.skill==Technique::braking?"Frena cerca de la marca del instructor":drill.skill==Technique::apex?
               "Pasa por la línea del instructor en el vértice":"Iguala la velocidad del instructor al salir de la curva",drill.hint);
        action="Empezar ejercicio";
    } else if(event.againstClock()) {
        auto goal=objective(event);
        Display clock;
        info(event.kind==EventKind::weekly?"RETO SEMANAL   /   UTC":event.kind==EventKind::school?"ESCUELA   /   VUELTA VÁLIDA":"DESAFÍO   /   VUELTA VÁLIDA",
             circuitInfo(goal.circuit).title,format("%s    /    %s    /    De serie    /    %u curvas    /    %s %u CR",
             spec(goal.car).name,weatherTitle(goal.weather),circuitInfo(goal.circuit).turns,
             stable.best(event)?"Premio cobrado":"Primer premio",goal.bonus));
        const auto won=goal.grade(stable.best(event));
        for(unsigned i=0;i<3;++i) {
            const char* names[]{"BRONCE","PLATA","ORO"};
            auto rank=Medal(i+1);
            V4 shade=medalColor(rank);
            float left=a+i*w/3;
            if(won>=rank) {
                ui.gradient(left-1,y+309,w/3-10,77,V4{shade.x,shade.y,shade.z,.121f},V4{0,0,0,0});
                ui.rect(left-1,y+309,2,77,shade);
            }
            float offset=won>=rank?12:0;
            text(names[i],left+offset,y+335,12,w/3-24,shade,.96f);
            double limit=i==0?goal.target:i==1?goal.silver():goal.gold;
            text(clock.stamp(limit,true),left+offset,y+374,25,w/3-24,won>=rank?shade:ice,0,0,1);
        }
        auto& outline=m.maps[unsigned(goal.circuit)];
        auto length=outline.points.size();
        float top=y+398,height=b-217-top;
        if(outline.relief<.5f) {
            text("TRAZADO",a,y+418,12,w,muted,.94f);
            text(circuitInfo(goal.circuit).lengthLabel,a+102,y+419,17,w-102,ice,.12f);
            for(unsigned i=0;i<length;++i) {
                auto point=[&](unsigned j){return V2{r-87,top+height*.5f}+outline.points[j]*height*1.75f;};
                ui.line(point(i),point((i+1)%length),2.2f,aqua);
            }
        } else if(height>17) for(unsigned i=1;i<length;++i) {
            auto p=[&](unsigned j){return V2{a+w*j/(length-1),top+height*(1-outline.elevation[j])};};
            auto point=p(i);
            ui.line({point.x,top+height},point,w/length,V4{.27f,.91f,.85f,.09f});
            ui.line(p(i-1),point,2,aqua);
        }
        enabled=stable.eligible(event,goal.car);
        const char* next=won==Medal::gold?"Oro conseguido. Mejora tu tiempo en otra vuelta válida.":
                         won==Medal::silver?"Te queda el oro. Sigue al instructor o supera tu mejor vuelta.":
                         won==Medal::bronze?"Ve por la plata. Practica la curva donde más tiempo pierdes.":
                         "Consigue al menos el bronce en una vuelta válida.";
        notice(goal.tip,enabled?next:"Supera la licencia anterior para desbloquear esta prueba.");
        action=enabled?"Salir a pista":"Bloqueado";
    } else if(hub.records()) {
        calendar(ui,l,hub,stable.season(index,hub.seasonsBack),text);
        scorecard(ui,m,l,a,w,text);
        action="Volver a la copa";
    } else if(event.series()) {
        auto& table=stable.championships[index];
        calendar(ui,l,hub,table,text);
        bool end=table.rounds==3;
        auto round=meeting({event.kind,std::min(2u,table.rounds)});
        info(index?"CAMPEONATO   /   INTERNACIONAL":"CAMPEONATO   /   REGIONAL",event.title(),
             format("Temporada %u    /    %s    /    %s",table.season,spec(car).name,divisionName(division(car,s.setup))));
        metric(0,3,"TU POSICIÓN",table.rounds?format("P%u",table.position()):"-",aqua);
        metric(1,3,"PUNTOS",std::to_string(table.points[0]));
        metric(2,3,"PRUEBAS",format("%u / 3",table.rounds));
        auto order=table.order();
        for(unsigned pos=0;pos<order.size();++pos) {
            unsigned id=order[pos];
            float dx=a+w*pos/order.size();
            text(entrants[id].tag,dx,y+413,12,w/6-4,id?muted:aqua,.35f);
            text(std::to_string(table.points[id]),dx,y+434,17,w/6-4,id?ice:aqua,.08f);
        }
        enabled=end || stable.eligible(event,car);
        if(end) notice(table.position()==1?"Título de campeón":format("Campeonato finalizado    /    P%u",table.position()),
                       "Al iniciar otra temporada podrás consultar esta en Posiciones.",finishColor(table.position()));
        else notice(format("Prueba %u   /   %s     /     %u v.     /     %s",table.rounds+1,circuitInfo(round.circuit).title,round.laps,
                           round.evolving?"Clima dinámico":weatherTitle(round.weather)),
                    !equipment.owned?"Elige un auto propio. Encuentra tu Cala R4 en Tienda.":
                    !enabled?(index?"Completa la copa regional y aprueba la licencia A.":"Aprueba la licencia C para competir."):
                    round.laps>1?"Clasificación y una parada obligatoria. Omitirla añade 25 s.":"Vuelta lanzada y carrera sin paradas.");
        action=end?"Nueva temporada":enabled?"Competir":"Bloqueado";
    } else if(hub.showroom()) {
        text(spec(car).title,a,y+194,26,.32f*w,ice,.48f,0,1);
        float badge=hub.supportsTests()?r-193:r;
        if(!hub.comparing())
            text(format("%s    /    %u kW/t",divisionName(division(car,s.setup)),powerIndex(car,s.setup)),
                 badge,y+192,15,badge-a-.34f*w,aqua,.12f,1);
        auto button=[&](A id,const char* key,const char* label) {
            auto q=l.box(id);
            ui.rect(q.x,q.y,q.w,q.h,hot(id)?focus:slab);
            auto name=touch?std::string(label):format("%s    %s",key,label);
            text(name,q.x+q.w*.5f,midY(q)+5,16,q.w-21,aqua,.15f,.5f);
        };
        if(hub.supportsTests()) button(A::compare,pad?(hub.comparing()?"B":"X"):"J",hub.comparing()?"Ver auto":"Pruebas");
        if(hub.comparing()) {
            button(A::changeSurface,pad?"X":"C",weatherTitle(hub.surface));
            auto bit=hub.previewPart();
            bool changed=m.rigFor(0)!=m.rigFor(1);
            auto legend=[&](float left,std::string_view label,V4 color) {
                ui.rect(left,y+227,18,3,color);
                text(label,left+26,y+233,14,w*.215f,color,.12f);
            };
            legend(a,bit?"Con mejora":changed?"Tu reglaje":"De serie",aqua);
            if(changed) legend(a+.24f*w,bit?"Sin mejora":"De serie",muted);
            text("240 Hz    /    Automático con ayudas",r,y+233,13,w*.50f,muted,.18f,1);
            if(!m.measured() || !hub.trials[0]->result.complete || !hub.trials[1]->result.complete) {
                ui.rect(a,y+255,w,1,faintLine);
                text(!m.measured()?"Midiendo en pista...":"Prueba incompleta",a,y+314,27,w,ice,0,0,1);
                text(!m.measured()?"Aceleración, frenada y giro sostenido":"Prueba otros reglajes o cambia el clima.",
                     a,y+352,17,w,muted);
            } else {
                auto& base=hub.trials[0]->result;
                auto& trial=hub.trials[1]->result;
                float top=y+257,bottom=b-335,left=a+72;
                float limit=50*std::ceil(std::max(base.launch.kmh.back(),trial.launch.kmh.back())/50);
                for(unsigned i=0;i<3;++i) {
                    float row=std::lerp(bottom,top,.5f*i);
                    ui.rect(left,row,r-left,1,faintLine);
                    text(i?format("%.0f",i*limit*.5f):"km/h",left-12,row+4,13,60,muted,.1f,1);
                }
                for(int i=0;i<=5;++i) {
                    float pos=std::lerp(left,r,.2f*i);
                    ui.rect(pos,top,1,bottom-top,faintLine);
                    text(format("%d s",2*i),pos,bottom+18,12,52,muted,.0f,i==5?1.f:.5f);
                }
                auto graph=[&](const ProvingGround::Launch& run,V4 color,float width) {
                    V2 prev{left,bottom};
                    for(unsigned i=1;i<run.kmh.size();++i) {
                        V2 point{std::lerp(left,r,i*.05f),std::lerp(bottom,top,run.kmh[i]/limit)};
                        ui.line(prev,point,width,color);
                        prev=point;
                    }
                    ui.circle(prev,width+1,color);
                };
                if(changed) graph(base.launch,muted,4.5f);
                graph(trial.launch,aqua,2.3f);
                auto value=[&](unsigned i,const char* label,const char* unit,int digits,double from,double to) {
                    float x0=a+i*w*.25f;
                    float cap=w*.24f;
                    text(label,x0,b-283,12,cap,muted,.7f);
                    text(format("%.*f %s",digits,to,unit),x0,b-250,24,cap,ice,0,0,1);
                    double delta=std::round(to*std::pow(10.,digits))-std::round(from*std::pow(10.,digits));
                    if(changed && delta!=0) {
                        bool improved=(i==2)==(delta>0);
                        text(format("%+.*f %s",digits,delta/std::pow(10.,digits),unit),
                             x0,b-225,15,cap,improved?aqua:amber,.15f);
                    } else text(changed?"Sin cambio":"Referencia",x0,b-225,13,cap,muted,.12f);
                };
                value(0,"0-100 KM/H","s",2,base.launch.to100kmh,trial.launch.to100kmh);
                value(1,"100-0 KM/H","m",1,base.cold.metres,trial.cold.metres);
                value(2,"GIRO SOSTENIDO","g",2,base.lateral.g,trial.lateral.g);
                value(3,"3 FRENADAS","°C",0,base.hotC,trial.hotC);
            }
        }
        std::string title,tip;
        if(hub.tab==HubTab::dealer) {
            unsigned bit=index<4?0:1u<<(index-4);
            bool owned=bit?equipment.upgrades&bit:equipment.owned;
            auto cost=price(car,Item(bit));
            if(bit) {
                title=bit==powerKit?"Motor    /    +5,5 % de par":bit==brakeKit?"Frenos    /    Mayor resistencia al calor":"Neumáticos    /    +3,6 % de agarre";
                tip=equipment.owned?"Se aplica en práctica y carrera. Contrarreloj usa piezas de serie.":"Compra el auto antes de instalar esta mejora.";
            } else {
                title=format("%s      /      %.0f kW      /      %.0f kg      /      %.0f Nm",spec(car).engine,spec(car).peakKW(),spec(car).mass,spec(car).peakTorque());
                tip=owned?"Auto propio. Puedes inscribirlo en campeonatos.":"Pruébalo en una sesión libre desde Garaje.";
            }
            enabled=owned || (m.driver.career.credits>=cost && (!bit || equipment.owned));
            action=owned?(bit?(s.setup.upgrades&bit?"Desmontar":"Instalar"):"Seleccionar auto"):format("Comprar   %u CR",cost);
            if(!owned && m.driver.career.credits<cost)
                tip=format("Te faltan %lld CR. Suma créditos en Escuela, Carreras y Retos.",(long long)(cost-m.driver.career.credits));
        } else if(hub.tab==HubTab::design) {
            title=format("%s    /    %s    /    %s",paints[s.paint.color].name,paintFinishes[s.paint.finish],decals[s.paint.design]);
            if(s.paint.hasNumber(s.sponsor)) title+=format("    /    #%02u",s.paint.number);
            tip=touch?"Desliza el auto para girarlo. Usa los botones para cambiar el diseño.":"Gira el auto con el ratón o C. Cambia cada valor con las flechas.";
            if(index==3) tip=s.sponsor?"El patrocinador exige el dorsal mientras dure el contrato.":
                "Automático muestra el dorsal con un diseño o al elegir un número distinto de 07.";
            if(index==4) tip="El tornasol cambia de tono con la luz. Elige su reflejo en Color secundario.";
            if(index==5) tip="Cambia las bandas del diseño y el reflejo tornasol. El color de equipo se conserva.";
            action="Volver al garaje";
        } else if(hub.advanced) {
            constexpr const char* help[]{
                "Mueve la frenada hacia atrás para facilitar el giro. Si la zaga se bloquea, vuelve hacia delante.",
                "Ajusta solo el eje trasero. La presión en caliente depende del uso y del ambiente.",
                "Menos compresión permite que la rueda suba más rápido sobre un piano.",
                "Reduce el rebote si la rueda no recupera el contacto entre dos baches seguidos.",
                "Más rigidez delante favorece el subviraje. Más rigidez detrás ayuda a girar.",
                "Un diferencial más abierto en retención facilita el giro al soltar el acelerador.",
                "Carga más el morro para ganar respuesta en curvas rápidas. Vigila el agarre trasero.",
                "Una relación corta multiplica el par en las ruedas y alcanza antes el corte de revoluciones."};
            auto& t=s.setup.tune;
            auto& model=spec(car);
            auto axles=[](float front,float rear) {
                return format("Delante   %.0f %%      /      Detrás   %.0f %%",front*100,rear*100);
            };
            switch(index) {
                case 0:title=axles(2*t.brakeShare(true),2*t.brakeShare(false));break;
                case 1:title=format("Delante   %d kPa      /      Detrás   %d kPa",s.setup.cold(0),s.setup.cold(2));break;
                case 2:case 3:title=format("Compresión   %.1f %%      /      Rebote   %.1f %%",t.compression()*100,t.extension()*100);break;
                case 4:title=format("Barras    /    Del.   %+d %%      Tras.   %+d %%",9*t.bars,-9*t.bars);break;
                case 5:title=format("Acople    /    Gas   %.0f %%      Retención   %.0f %%",100*s.setup.lockRate(),100*s.setup.lockRate(0));break;
                case 6:title=axles(.42f+t.aeroShift(),.58f-t.aeroShift());break;
                default: {
                    float limit=model.redline*tau*Vehicle::radius*3.6f/(60*model.topGearRatio()*t.finalDrive(model));
                    title=format("Corte teórico en %dª    /    %.0f km/h",model.topGear(),limit);
                    break;
                }
            }
            tip=help[index];
            action="Volver al garaje";
        } else {
            constexpr const char* help[]{
                "Usa [ y ] para cambiar. En manual, mantén Q para desembragar.",
                "Más dureza reduce el balanceo y dificulta absorber los pianos.",
                "Más bloqueo reduce la diferencia de giro entre las ruedas traseras.",
                "Más carga mejora el paso por curva y aumenta la resistencia al avance.",
                "La presión aumenta con la temperatura. Evita los extremos.",
                "Una parada repone el combustible y cambia las cuatro cubiertas.",
                "Elige el compuesto según la pista y la duración de la carrera.",
                "Las flechas restauran el reglaje y desmontan las mejoras sin perderlas."};
            title="Reglaje para práctica y carrera";
            tip=help[index];
            if(index==6) {
                float film=wetness(s.weather);
                auto set=s.setup.compound;
                title=format("%s    /    Adherencia %.0f %%    /    Desgaste %.0f %%",
                             compoundName(set),100*Tread::friction(set,film,80),100*Tread::wearRate(set,film));
                switch(set) {
                    case Compound::touring:tip="De calle. Frena antes y entra con menos velocidad. Gran duración.";break;
                    case Compound::rain:tip="Evacúa agua. Se sobrecalienta si se seca la pista.";break;
                    case Compound::soft:tip="Una vuelta rápida en seco. Evita el agua y vigila la temperatura.";break;
                    case Compound::endurance:tip="Para tandas largas en seco. Pierde agarre con agua.";break;
                    default:tip="Referencia al 100 %. Versátil con cambios de clima y llovizna.";break;
                }
            }
            if(index==5) {
                float km=.001f*m.maps[unsigned(m.driver.circuit)].length;
                float use=Stint::rate(car,wetness(s.weather),s.setup);
                bool ev=spec(car).electric();
                float range=(ev?spec(car).batteryKWh:s.setup.fuel)/use;
                title=format(ev?"%.1f km de alcance   /   %.1f kWh por vuelta":"%.1f km de alcance   /   %.2f L por vuelta",
                             range,km*use);
                tip=range<km+.23f?"Riesgo de quedarte sin combustible en la primera vuelta.":
                    format("Estimación para %s. El consumo depende de tu ritmo y del clima.",circuitInfo(m.driver.circuit).title);
            }
            action="Volver al garaje";
        }
        notice(title,tip);
        if(hub.tab==HubTab::workshop && hub.advanced) {
            int position=s.setup.tune.*ChassisSettings::controls().at(index);
            for(int i=-4;i<=4;++i) {
                bool select=position==i;
                ui.rect(r-163+(i+4)*16,b-183-(select?4:0),12,select?19:11,select?aqua:i?faintLine:muted);
            }
        }
    } else if(hub.tab==HubTab::teams) {
        auto sponsor=sponsors[index+1];
        info("EQUIPO    /    PATROCINIO",sponsor.team,format("Patrocinador   /   %s",sponsor.brand));
        metric(0,3,"BONO POR CARRERA",format("%u CR",sponsor.bonus),aqua);
        metric(1,3,"DURACIÓN","3 carreras");
        metric(2,3,"LICENCIA",format("%c",'C'-int(sponsor.level-1)));
        text(sponsor.goal,a,y+421,21,w,ice);
        auto current=sponsors[stable.team];
        notice(stable.team?format("%s   /   Quedan %u carreras",current.team,stable.remaining):"Sin contrato en vigor",
               "Solo cuentan las carreras terminadas con comisarios activos.");
        enabled=!stable.remaining && stable.license>=sponsor.level;
        action=stable.remaining?"Contrato en vigor":enabled?"Firmar contrato":"Bloqueado";
    } else if(hub.tab==HubTab::rules) {
        info("CARRERA   /   REGLAMENTO",circuitInfo(m.driver.circuit).title,
             format("%s    /    %s    /    %s",spec(car).name,s.lineup(),s.difficulty()));
        metric(0,3,"VUELTAS",std::to_string(s.laps),aqua);
        metric(1,3,"CLASIFICACIÓN",s.weekend.qualifying?"1 vuelta":"Sin sesión");
        metric(2,3,"PARADAS",s.weekend.required(s.laps)?"1 obligatoria":s.weekend.strategy?"Opcionales":"Ninguna");
        constexpr const char* help[]{
            "Una vuelta lanzada por piloto. Z te envía al fondo de la parrilla.",
            "Por clase agrupa a los autos según potencia y peso.",
            "Bandera amarilla a 80 km/h. Superar el límite durante 3 s añade 3 s.",
            "Z pide o cancela una parada. Omitir una obligatoria añade 25 s.",
            "La pista conserva el agua y se seca después del chaparrón.",
            "Con estrategia, las pruebas de tres y cinco vueltas exigen una parada.",
            "La dificultad modifica las decisiones de los rivales.",
            "En automático, el equipo elige según el agua y la distancia restante."};
        notice(option(m,index).title,help[index]);
        action="Iniciar carrera";
    } else if(hub.tab==HubTab::online) {
        auto& league=hub.league;
        auto& board=league.board;
        bool ready=!league.guest.empty() && league.source==index;
        auto host=league.origin.empty()?std::string(online::localHost):league.origin;
        bool local=host.starts_with("http://127.");
        text(local?"LIGA LOCAL":"LIGA GLOBAL",a,y+190,13,w*.33f,aqua,1.4f);
        auto shortHost=host.size()<=42?host:host.substr(0,15)+"..."+host.substr(host.size()-24);
        text(shortHost,r,y+190,13,w*.63f,muted,.22f,1);
        auto* open=index==League::available?league.queue():nullptr;
        bool friendly=index==League::duel && league.access.friendly();
        bool create=league.access.mode==online::Match::host;
        auto group=open?open->category:friendly && league.meeting?*league.meeting:online::Category::from(m.key());
        auto heading=index==League::ladder?"Ranking de duelos":index==League::available && !open?"Parrillas abiertas":circuitInfo(group.circuit).title;
        text(heading,a,y+231,29,w*.67f,ice,-.2f,0,1);
        text(league.loaded?format("Deportividad   %u / 100",board.rating):"Deportividad   -",r,y+228,16,w*.32f,aqua,.02f,1);
        if(index==League::ladder) text(league.loaded?format("Tu Elo    %u    /    %u puntuables",board.skill,board.rated):"Todos los circuitos",
                          a,y+258,15,w*.63f,muted,.12f);
        else if(index==League::available && !open) text("Todas las categorías    /    1 contra 1",a,y+258,15,w*.63f,muted,.12f);
        else text(format("%s    /    %s    /    %s",spec(group.car).name,weatherTitle(group.weather),
                    group.assisted?"Con ayudas":"Sin ayudas"),a,y+258,15,w*.63f,muted,.12f);
        if(league.loaded) text(format("%u victorias   /   %u duelos",board.wins,board.starts),r,y+258,14,w*.35f,muted,.03f,1);
        ui.rect(a,y+275,w,1,faintLine);
        if(index==League::server) {
            text("DIRECCIÓN DE LA LIGA",a,y+305,13,w*.58f,aqua,.94f);
            for(unsigned offset=0;offset<host.size();offset+=60)
                text(host.substr(offset,60),a,y+342+24.f*(offset/60),19,w,ice,.02f);
            if(host.size()<=60) {
                text("Cada piloto guarda su propia dirección y su identidad de liga.",a,y+383,16,w,muted,.04f);
                text("Puedes volver al servidor local desde el teclado.",a,y+411,16,w,muted,.04f);
            }
        } else if(friendly) {
            text("AMISTOSO    /    1 CONTRA 1",a,y+304,13,w*.62f,aqua,.94f);
            text("1 vuelta    /    Auto de serie",r,y+304,13,w*.38f,muted,.05f,1);
            auto& code=league.access.invitation;
            auto title=league.meeting?"Sala   "+code.substr(0,4)+"   "+code.substr(4):
                       create?"Crear una sala":"Unirme con código";
            text(title,a,y+359,28,w,ice,.16f,0,1);
            text(create?"Recibirás un código de ocho números para tu rival.":league.meeting?
                "Usarás la categoría elegida por el anfitrión.":"Pide al anfitrión su código y usa el mismo servidor.",
                a,y+403,16,w,muted,.04f);
            text("El resultado no afecta al Elo ni a la deportividad.",a,y+432,15,w,aqua,.04f);
        } else if(index==League::duel) {
            text("DUELO    /    1 CONTRA 1",a,y+304,13,w*.6f,aqua,.94f);
            text("1 vuelta    /    De serie    /    Caja automática",r,y+304,13,w*.52f,muted,.05f,1);
            metric(0,3,"PUNTOS ELO",league.loaded?format("%u",board.skill):"-",aqua);
            metric(1,3,"PUESTO EN LIGA",board.skillRank?format("%u / %u",board.skillRank,board.competitors):"-");
            metric(2,3,"PUNTUABLES",league.loaded?format("%u",board.rated):"-");
            text(league.loaded?"La búsqueda prioriza nivel y deportividad similares.":"Consulta la tabla para actualizar tu puesto en la liga.",
                 a,y+416,16,w,ice,.05f);
            text("El Elo cambia si hay ganador, pasan 30 s y ambos superan los 100 m.",a,y+444,14,w,muted,.04f);
        } else if((index==League::available && board.openings.empty()) || (index==League::ladder && board.league.empty())) {
            auto title=index==League::available?"Parrillas abiertas":"Liga de pilotos";
            if(league.loaded) title=index==League::available?"Sin rivales en espera":"Aún no hay resultados";
            text(title,a,y+335,24,w,ice,.06f,0,1);
            text(index==League::available?"Consulta las categorías o abre una parrilla en Duelo en vivo.":
                          "Para entrar en el ranking, completa un duelo puntuable.",a,y+372,16,w,muted,.04f);
            text(index==League::available?"Se mantiene el auto de serie y la caja automática.":"El Elo y la deportividad se calculan por separado.",
                 a,y+407,15,w,aqua,.05f);
        } else if(index==League::available || index==League::ladder || (league.loaded && league.selected())) {
            auto count=unsigned(index==League::available?board.openings.size():index==League::ladder?board.league.size():board.items.size());
            auto [cursor,topRow,rows,rowHeight]=l.roster;
            auto label=index==League::available?"CIRCUITO    /    AUTO    /    CLIMA":index==League::ladder?"PILOTO    /    VICTORIAS    /    DEP.":
                       league.weekly?"ENVÍOS DE LA SEMANA":"MEJORES VUELTAS";
            text(label,a,y+301,12,w*.54f,muted,.86f);
            auto place=index==League::ladder?board.skillRank:board.rank;
            auto pilots=index==League::ladder?board.competitors:board.total;
            auto rank=place?format("Tu puesto   %u / %u",place,pilots):format("%u pilotos",pilots);
            text(index==League::available?(count==1?"1 categoría":format("%u categorías",count)):rank,r,y+301,13,w*.45f,aqua,.16f,1);
            Display clock;
            for(unsigned j=0;j<rows;++j) {
                auto k=topRow+j;
                auto rect=l.box(A::standing,k);
                float base=midY(rect)+5;
                bool chosen=cursor==k && (index!=League::available || open);
                if(chosen || hot(A::standing,k))
                    ui.rect(rect.x,rect.y,rect.w,rowHeight-2,chosen?focus:slab);
                if(chosen) ui.rect(rect.x,rect.y,2,rowHeight-2,orange);
                if(index==League::available) {
                    auto& waiting=board.openings[k];
                    auto c=waiting.category;
                    text(circuitInfo(c.circuit).title,a+4,base,16,w*.31f,chosen?aqua:ice,.06f);
                    text(spec(c.car).name,a+w*.33f,base,15,w*.16f,ice);
                    text(weatherTitle(c.weather),a+w*.50f,base,14,w*.15f,muted);
                    text(c.assisted?"Ayudas":"Sin ayudas",a+w*.66f,base,14,w*.11f,muted);
                    text(format("%u en espera",waiting.waiting),r-8,base,14,w*.20f,waiting.compatible?aqua:ice,.06f,1);
                } else if(index==League::ladder) {
                    auto& row=board.league[k];
                    text(format("%02u",row.place),a+4,base,15,w*.12f,chosen?orange:muted,.08f);
                    text(row.name,a+w*.14f,base,16,w*.34f,row.mine?aqua:ice,.14f);
                    text(format("%u / %u",row.wins,row.starts),a+w*.50f,base,14,w*.14f,muted);
                    text(format("%u",row.rating),a+w*.68f,base,14,w*.09f,muted);
                    text(format("%u Elo",row.skill),r-9,base,16,w*.22f,chosen?aqua:ice,.16f,1,1);
                } else {
                    auto& row=board.items[k];
                    text(format("%02u",row.place),a+4,base,15,w*.12f,chosen?orange:muted,.08f);
                    text(row.name,a+w*.14f,base,16,w*.42f,chosen?aqua:ice,.14f);
                    text(format("%u  DEP",row.rating),a+w*.59f,base,13,w*.15f,muted,.25f);
                    text(clock.stamp(row.seconds,true),r-9,base,16,w*.24f,chosen?aqua:ice,.16f,1,1);
                }
            }
        } else {
            text(league.loaded?"Aún no hay tiempos":"Liga de pilotos",a,y+335,24,w,ice,.06f,0,1);
            text(league.loaded?"Publica una vuelta válida para abrir la clasificación.":
                 "Consulta los tiempos de tu categoría o busca una carrera en vivo.",a,y+372,16,w,muted,.04f);
            text(local?"Servidor local    /    python3 server/autodromo.py":"La conexión se inicia al confirmar una acción.",a,y+407,15,w,aqua,.05f);
        }
        constexpr const char* titles[]{"Tabla de tiempos","Verificar y publicar vuelta","Descargar fantasma",
                                        "Cargar última descarga","Duelo puntuable    /    Usa las flechas para jugar con amigos","Elegir una liga",
                                        "Buscar una parrilla","Ranking de la liga"};
        constexpr const char* tips[]{"Cambia de tabla con las flechas. La semana empieza el lunes UTC.",
            "Envía tu nombre y los mandos de la sesión. La liga calcula el tiempo y publica el fantasma.",
            "Elige un piloto con las flechas. La descarga sustituye al rival guardado de esta categoría.",
            "Puedes correr sin conexión contra el último rival guardado de esta categoría.",
            "Se comparte tu nombre. Caja automática y autos de serie. Abandonar resta 10 puntos.",
            "Usa la dirección HTTPS del organizador. La conexión se inicia al consultar la tabla o competir.",
            "Actualiza la lista y usa las flechas para elegir una categoría.",
            "Las flechas recorren los puestos. El ranking reúne todos los duelos puntuables."};
        constexpr const char* actions[]{"Consultar tiempos","Publicar vuelta","Descargar vuelta","Cargar fantasma","Buscar rival","Editar servidor",
                                        "Actualizar parrillas","Actualizar ranking"};
        static_assert(std::size(titles)==League::count && std::size(tips)==League::count &&
                      std::size(actions)==League::count);
        enabled=!league.busy && (index!=League::publish || m.history.online(league.weekly)>0) && (index!=League::ghost || league.selected());
        action=league.busy?"Conectando...":ready?"Salir a pista":open?"Buscar rival":actions[index];
        if(index==League::ladder && league.ranked<board.league.size()) {
            auto& driver=board.league[league.ranked];
            auto name=driver.mine?driver.name+"   /   Tú":driver.name;
            notice(name,format("%u puntuables    /    %u victorias en %u duelos    /    Deportividad %u de 100",
                               driver.rated,driver.wins,driver.starts,driver.rating));
        } else if(friendly) {
            if(!league.busy) action=create?"Crear sala":league.meeting?"Unirme a la sala":"Ingresar código";
            notice("Sala por invitación","El rival verá tu nombre de piloto. Usa las flechas para cambiar de modalidad.");
        } else if(open) notice(open->compatible?"Nivel compatible":"Búsqueda ampliada",
                        "Compartes tu nombre. Si cambia la parrilla, esperarás otro rival en esta categoría.");
        else notice(ready?"Rival    /    "+league.guest:std::string(titles[index]),
               ready?"Tu récord y tus créditos se conservan. G cambia la referencia en pista.":
               index==League::publish && !enabled && !league.busy?"Marca una vuelta nueva en Contrarreloj con este auto, circuito, clima y ayudas.":tips[index]);
    }
    auto button=[&](A id,std::string_view caption,bool primary=false) {
        auto box=l.box(id);
        bool on=primary && enabled;
        ui.rect(box.x,box.y,box.w,box.h,on?(hot(id)?amber:orange):hot(id)?focus:slab);
        text(caption,box.x+box.w*.5f,midY(box)+7,primary?21:18,box.w-24,on?carbon:primary?muted:ice,.25f,.5f,primary);
    };
    button(A::back,"Volver");
    if(hub.adjustable()) {button(A::less,"-");button(A::more,"+");}
    button(A::apply,action,true);
    if(hub.records() && hub.adjustable()) {
        text(touch?"Usa - y + para cambiar de temporada":"Izq. / Der.    Temporada       Arriba / Abajo    Copa",
             x+198,b-57,14,r-x-680,muted,.17f);
    } else if(event.kind==EventKind::exercise) {
        text(pad?"Izq. / Der.    Licencia       A    Empezar":touch?"Usa - y + para cambiar de licencia":"Izq. / Der.    Licencia       Enter    Empezar",
             x+198,b-57,14,r-x-680,muted,.17f);
    } else if(!touch) text(pad?"LB  /  RB    Sección       Cruceta    Elegir       A    Confirmar":
                     "Q  /  E    Sección       Flechas    Elegir       Enter    Confirmar",
                     x+198,b-57,13.8f,r-x-(hub.adjustable()?680:540),muted,.15f);
}
}
