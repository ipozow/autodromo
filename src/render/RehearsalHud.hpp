// Part of the HUD painter. Shared cues keep phone and desktop measurements
// in metres, referenced to the same station even while the laps diverge.
double drillGap(const DrillView& d) {
    return d.analysis.compared?shownGap(d.seconds,d.analysis.reference.duration):d.gap;
}
double approachGap(const Advice& a) {
    return shownGap(a.own.toApex,a.reference.toApex);
}
const char* stoppedDrill(DrillPhase p) {
    switch(p) {
        case DrillPhase::impact:return "Impacto en el ensayo";
        case DrillPhase::reverse:return "Sentido contrario";
        case DrillPhase::timeout:return "Tiempo agotado";
        case DrillPhase::limits:return "Fuera de pista";
        default:return "Ensayo completado";
    }
}
V4 drillCue(const Request& r,char (&text)[96]) {
    const auto& d=r.lesson;
    if(d.phase==DrillPhase::ready) {
        std::snprintf(text,sizeof text,"SALIDA EN %d    /    %.0f km/h",int(std::ceil(d.countdown)),r.pose.kmh());
        return orange;
    }
    if(d.done()) {
        std::snprintf(text,sizeof text,"%s",stoppedDrill(d.phase));
        return d.phase==DrillPhase::result?aqua:orange;
    }
    if(d.brakeIn>std::max(4.f,.14f*r.pose.speed)) {
        std::snprintf(text,sizeof text,"FRENA EN %.0f m",d.brakeIn);
        return ice;
    }
    if(d.brakeIn>=-std::max(6.f,r.pose.speed*.38f) && d.toApex>=0 && r.pose.brake<.18f) {
        std::snprintf(text,sizeof text,"FRENA");
        return orange;
    }
    const auto& ref=d.analysis.reference;
    if(d.toApex>0) {
        std::snprintf(text,sizeof text,"VÉRTICE EN %.0f m    /    %.0f km/h",d.toApex,ref.apexKmh);
    } else if(ref.throttleAfter>=0 && -d.toApex>=ref.throttleAfter && r.pose.throttle<.48f) {
        std::snprintf(text,sizeof text,"ACELERA CON SUAVIDAD");
    } else {
        std::snprintf(text,sizeof text,"SALIDA EN %.0f m    /    %.0f km/h",d.remaining,ref.exitKmh);
    }
    return aqua;
}
// Point the driver to the next attainable medal. A perfect technique
// still needs a representative speed through the whole timing window.
void techniqueAdvice(char (&line)[88],const DrillView& d) {
    const auto& task=exercises[d.exercise.round];
    const auto& a=d.analysis;
    auto& p=a.own;
    auto& target=a.reference;
    auto maximum=std::min(unsigned(d.medal),2u);
    double miss=task.error(a);
    if(d.medal==Medal::gold) {
        std::snprintf(line,sizeof line,"Oro conseguido. Repite para afianzar.");
    } else if(miss<=task.bands()[maximum]) {
        std::snprintf(line,sizeof line,"Buen control. Recorta %.3f s.",
            p.duration-target.duration*task.timeFactor[maximum]);
    } else if(task.skill==Technique::braking) {
        if(p.brakeBefore<0) std::snprintf(line,sizeof line,"Frena al cruzar las barras naranjas.");
        else std::snprintf(line,sizeof line,"Frena %.1f m %s.",miss,
             p.brakeBefore>target.brakeBefore?"más tarde":"antes");
    } else if(task.skill==Technique::apex)
        std::snprintf(line,sizeof line,"Busca el vértice %.1f m a la %s.",miss,
                      p.offset>target.offset?"izquierda":"derecha");
    else
        std::snprintf(line,sizeof line,"Abre el giro. Busca %.0f km/h al salir.",target.exitKmh);
}
const char* schoolStanding(const DrillView& d) {
    if(d.saving) return "Guardando";
    if(d.failed) return "Sin guardar";
    if(d.medal==Medal::none) return "Sin medalla";
    return medalName(d.medal);
}
V4 awarded(Medal m) {
    return m==Medal::gold?V4{1.f,.825f,.325f,1}:m==Medal::silver?V4{.805f,.89f,.992f,1}:
           m==Medal::bronze?V4{.97f,.62f,.43f,1}:muted;
}
// This side of the report uses a single station axis for both drivers,
// even when their timestamps differ by seconds. The shaded band covers
// the quarter of the corner with the largest gap change.
void drillTrace(Painter& ui,const Track& track,const DrillView& d,float x,float y) {
    auto& t=*d.trace;
    auto split=t.highlight();
    bool significant=std::abs(split.change)>.025f;
    V4 tone=significant?difference(split.change):muted;
    char text[96];
    constexpr float span=266;
    constexpr unsigned last=TurnTrace::count-1;
    auto fraction=[](unsigned n){return float(n)/last;};
    ui.rect(x-24,y+19,1,254,faint);
    ui.text("TRAZADAS",x,y+34,12.3f,ice,.84f);
    auto legend=[&](float end,const char* title,V4 color) {
        auto n=ui.measure(title,11.5f,.25f);
        ui.rect(end-n-16,y+28,11,2.5f,color);
        ui.text(title,end,y+34,11.5f,color,.25f,1);
    };
    legend(x+163,"TÚ",ice);
    legend(x+span,d.reference(),cyan);
    ui.rect(x,y+47,span,97,{.67f,.78f,.88f,.058f});
    traceMap(ui,track,t,V2{x+6,y+52},true,t.apex,t.apex,significant?&split:nullptr);
    ui.text("VELOCIDAD",x,y+165,11.1f,muted,.63f);
    auto& a=d.analysis;
    if(a.own.brakeBefore>=0 && a.reference.brakeBefore>=0 && !d.studying())
        std::snprintf(text,sizeof text,"Freno a %.0f / %.0f m del vértice",a.own.brakeBefore,a.reference.brakeBefore);
    else std::snprintf(text,sizeof text,"Vértice   %.0f / %.0f km/h",t.apexKmh,t.referenceApexKmh);
    ui.text(text,x+span,y+165,11.5f,muted,.11f,1);
    const float left=x+span*fraction(split.first),right=x+span*fraction(split.last);
    ui.rect(x,y+174,span,58,{.67f,.78f,.88f,.058f});
    if(significant) {
        ui.rect(left,y+174,right-left,58,{tone.x,tone.y,tone.z,.15f});
        ui.rect(left,y+231,right-left,2,tone);
    }
    ui.rect(x+span*(t.apex-t.start)/t.length-.65f,y+172,1.3f,62,orange);
    float low=t.lap.front().kmh,high=low;
    for(unsigned i=0;i<=last;++i) {
        low=std::min({low,t.lap[i].kmh,t.reference[i].kmh});
        high=std::max({high,t.lap[i].kmh,t.reference[i].kmh});
    }
    auto plot=[&](const auto& series,float width,V4 color) {
        auto at=[&](unsigned n) {
            float dy=(series[n].kmh-.5f*(high+low))/std::max(10.f,high-low);
            return V2{x+fraction(n)*span,y+203.f-48.f*dy};
        };
        for(unsigned i=1;i<=last;++i) ui.line(at(i-1),at(i),width,color);
    };
    plot(t.reference,3.4f,cyan);
    plot(t.lap,1.44f,ice);
    if(significant) {
        std::snprintf(text,sizeof text,"%.0f–%.0f m desde la entrada",t.length*fraction(split.first),t.length*fraction(split.last));
        ui.text(split.change>0?"MAYOR PÉRDIDA":"MAYOR GANANCIA",x,y+256,11.4f,tone,.67f);
        ui.text(text,x,y+274,12.f,ice,.02f);
        std::snprintf(text,sizeof text,"%+.3f s",split.change);
        ui.text(text,x+span,y+269,17.1f,tone,.04f,1,1);
    } else {
        ui.text("RITMO ESTABLE",x,y+256,11.4f,aqua,.67f);
        ui.text("Dentro de 25 ms por tramo",x,y+274,12.f,ice,.02f);
    }
}
void drillHud(Painter& ui,const Track& track,const Request& r,float w,float h) {
    const auto& d=r.lesson;
    Display clock;
    char line[96];
    auto color=drillCue(r,line);
    const DrillLayout report(w,h,d);
    const float mid=report.center;
    auto name=track.turns()[d.turn-1].name;
    constexpr V4 plate{.028f,.045f,.068f,.94f};
    constexpr V4 soft{.095f,.135f,.19f,.94f};
    if(d.done()) {
        float y=report.top;
        ui.rect(mid-270,y,report.width,292,plate);
        ui.rect(mid-270,y,report.width,3,color);
        if(report.chart) drillTrace(ui,track,d,mid+283,y);
        char title[96];
        std::snprintf(title,sizeof title,"C%02u   /   %s     /     INTENTO %02u",d.turn,name,d.attempt);
        ui.text(title,mid-242,y+35,15,ice,.4f);
        if(d.studying()) ui.text(schoolStanding(d),mid+242,y+35,15,awarded(d.medal),.24f,1);
        else ui.text("ENTRENAMIENTO",mid+242,y+35,11.5f,aqua,.8f,1);
        ui.rect(mid-242,y+51,484,1,faint);
        if(d.phase==DrillPhase::result) {
            auto& a=d.analysis;
            ui.text(clock.stamp(d.seconds,true),mid-242,y+101,36,ice,-.4f,0,1);
            ui.text(clock.change(drillGap(d)),mid+235,y+99,29,difference(drillGap(d)),.08f,1,1);
            auto field=[&](float x,const char* label,const char* value,V4 tone) {
                ui.text(label,x,y+134,11,muted,.8f);
                ui.text(value,x,y+159,18,tone,.1f);
            };
            auto entry=approachGap(a),exit=drillGap(d)-entry;
            field(mid-241,"ENTRADA",clock.change(entry),difference(entry));
            field(mid-113,"SALIDA",clock.change(exit),difference(exit));
            field(mid+14,d.reference(),clock.stamp(a.reference.duration,true),cyan);
            field(mid+142,"MEJOR ENSAYO",clock.stamp(d.best,true),ice);
            char action[88]{};
            if(d.studying()) techniqueAdvice(action,d);
            else drivingAdvice(action,a);
            ui.text(action,mid-242,y+198,19,ice,.05f);
            if(d.studying()) {
                auto& task=exercises[d.exercise.round];
                if(task.skill==Technique::braking && a.own.brakeBefore<0)
                    std::snprintf(line,sizeof line,"Sin frenada   /   Referencia    %.1f m antes del vértice",a.reference.brakeBefore);
                else if(task.skill==Technique::braking)
                    std::snprintf(line,sizeof line,"Frenaste   %.1f m antes del vértice    /    Guía   %.1f m",a.own.brakeBefore,a.reference.brakeBefore);
                else if(task.skill==Technique::apex)
                    std::snprintf(line,sizeof line,"Desvío en el vértice   %.2f m    /    Oro   %.2f m o menos",task.error(a),task.bands()[2]);
                else std::snprintf(line,sizeof line,"Velocidad de salida    %.1f km/h    /    Guía   %.1f km/h",a.own.exitKmh,a.reference.exitKmh);
            } else std::snprintf(line,sizeof line,"Vértice    %.0f / %.0f km/h       Salida    %.0f / %.0f km/h",
                          a.own.apexKmh,a.reference.apexKmh,a.own.exitKmh,a.reference.exitKmh);
            ui.text(line,mid-242,y+224,14,muted);
        } else {
            ui.text(line,mid,y+137,28,ice,.03f,.5f,1);
            ui.text(d.studying()?"Vuelve a intentarlo desde la misma marca.":"El intento no afecta tu vuelta original.",mid,y+180,16,muted,0,.5f);
        }
        ui.rect(mid-242,y+242,484,1,faint);
        ui.text(r.padHints?"IZQ.    REINTENTAR":"R    REINTENTAR",mid-242,y+272,13,aqua,.64f);
        ui.text(d.studying()?(r.padHints?"MENÚ    ESCUELA":"P    VOLVER A ESCUELA"):(r.padHints?"MENÚ    TIEMPOS":"P    VOLVER A TIEMPOS"),mid+242,y+272,13,ice,.48f,1);
        return;
    }
    ui.rect(27,98,262,144,plate);
    ui.rect(27,98,3,144,aqua);
    char text[96];
    std::snprintf(text,sizeof text,"ENSAYO %02u    /    C%02u",d.attempt,d.turn);
    ui.text(text,43,121,11.6f,aqua,.69f);
    ui.text(name,43,148,std::min(18.f,18.f*228.f/std::max(1.f,ui.measure(name,18.f))),ice);
    ui.text(d.reference(),43,177,11.5f,muted,.62f);
    ui.text(clock.stamp(d.analysis.reference.duration,true),273,177,16,cyan,.05f,1);
    ui.text(clock.stamp(d.seconds,true),43,214,24,ice,-.18f,0,1);
    if(d.phase==DrillPhase::turn) ui.text(clock.change(drillGap(d)),273,211,18,difference(drillGap(d)),.05f,1);
    ui.rect(43,228,230,3,faint);
    ui.rect(43,228,230*d.progress,3,aqua);
    if(d.studying()) {
        const auto& task=exercises[d.exercise.round];
        ui.rect(27,249,262,88,plate);
        ui.rect(27,249,3,88,orange);
        ui.text(task.title(),43,274,16,ice,.1f);
        if(task.skill==Technique::braking)
            std::snprintf(text,sizeof text,"Barras naranjas    %.0f m antes",d.analysis.reference.brakeBefore);
        else if(task.skill==Technique::apex)
            std::snprintf(text,sizeof text,"Pasa por el centro del círculo");
        else std::snprintf(text,sizeof text,"Busca %.0f km/h en la bandera",d.analysis.reference.exitKmh);
        ui.text(text,43,298,13.6f,muted,.03f);
        auto next=std::min(unsigned(d.record),2u);
        std::snprintf(text,sizeof text,"%s    /    Límite  %.3f s",medalName(Medal(next+1)),d.analysis.reference.duration*task.timeFactor[next]);
        ui.text(text,43,320,13,awarded(Medal(next+1)),.14f);
    }
    float y=h-114;
    ui.rect(mid-186,y,372,83,plate);
    ui.rect(mid-186,y,372,2.5f,color);
    ui.text(line,mid,y+32,17.1f,color,.18f,.5f,1);
    if(d.phase==DrillPhase::turn) {
        ui.rect(mid-154,y+56,308,4,soft);
        auto position=[&](float offset){return mid+142*std::clamp(offset/8.f,-1.f,1.f);};
        ui.rect(position(d.targetOffset)-4,y+48,8,19,cyan);
        ui.circle({position(d.offset),y+58},5.8f,ice);
        ui.text("I",mid-170,y+63,11,muted);
        ui.text("D",mid+164,y+63,11,muted);
    } else {
        ui.text(d.studying()?(r.padHints?"IZQ.    REINTENTAR      MENÚ    ESCUELA":"R    REINTENTAR      P    ESCUELA"):
            (r.padHints?"IZQ.    REINTENTAR      MENÚ    TIEMPOS":"R    REINTENTAR      P    VOLVER A TIEMPOS"),mid,y+63,11.8f,muted,.4f,.5f);
    }
}
void phoneDrill(Painter& ui,const Request& r,const phone::Layout& layout,float y) {
    auto left=layout.box(phone::Action::times),right=layout.box(phone::Action::replay);
    const auto& d=r.lesson;
    char text[96];
    Display clock;
    std::snprintf(text,sizeof text,d.studying()?"C%02u    /    ESCUELA":"C%02u    /    TIEMPOS",d.turn);
    for(auto b:{left,right}) {
        ui.rect(b.x,b.y,b.w,b.h,ink);
        ui.rect(b.x,b.y,b.w,2,aqua);
    }
    ui.text(text,left.x+8,left.y+16,10.5f,aqua,.52f);
    ui.text(clock.stamp(d.seconds,true),left.x+8,left.y+39,17.5f,ice,.1f);
    ui.text("REINTENTAR",right.x+8,right.y+16,10.5f,aqua,.52f);
    ui.text(clock.change(drillGap(d)),right.x+8,right.y+39,17,difference(drillGap(d)),.1f);
    auto color=drillCue(r,text);
    float cx=layout.left+.5f*layout.w;
    if(d.done()) {
        float top=layout.top+layout.h*.5f-62;
        ui.rect(cx-152,top,304,117,ink);
        ui.rect(cx-152,top,304,2,color);
        if(d.analysis.compared) {
            char advice[88]{};
            if(d.studying()) techniqueAdvice(advice,d);
            else drivingAdvice(advice,d.analysis);
            ui.text(advice,cx,top+30,15*std::min(1.f,282.f/std::max(1.f,ui.measure(advice,15,0))),ice,0,.5f);
            std::snprintf(text,sizeof text,"Entrada  %+.3f      Salida  %+.3f",approachGap(d.analysis),drillGap(d)-approachGap(d.analysis));
            ui.text(text,cx,top+56,13.7f,aqua,0,.5f);
            std::snprintf(text,sizeof text,"Vértice   %.0f / %.0f km/h",d.analysis.own.apexKmh,d.analysis.reference.apexKmh);
            if(d.studying()) ui.text(schoolStanding(d),cx,top+80,14,awarded(d.medal),.5f,.5f);
            else {
                auto split=d.trace?d.trace->highlight():TurnTrace::Split{};
                if(std::abs(split.change)>.025f) {
                    float step=d.trace->length/(TurnTrace::count-1);
                    std::snprintf(text,sizeof text,"%.0f–%.0f m desde la entrada    %+.3f s",step*split.first,step*split.last,split.change);
                }
                ui.text(text,cx,top+79,12,ice,0,.5f);
            }
        } else ui.text(text,cx,top+50,16,color,0,.5f);
        ui.text(d.studying()?"ESCUELA    /    REINTENTAR":"TIEMPOS    /    REINTENTAR",cx,top+101,10,muted,.4f,.5f);
    } else {
        ui.rect(cx-120,y-30,240,26,ink);
        ui.rect(cx-120,y-6,240*d.progress,2,aqua);
        ui.text(text,cx,y-13,11.5f,color,.18f,.5f);
    }
}
