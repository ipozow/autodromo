#pragma once
#include "app/DriveSound.hpp"
#include "render/Renderer.hpp"
#include "sim/SteeringInput.hpp"
#include "spot/Ink.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

// Native footage for comparing two actual keyboard traces. This is an
// offline diagnostic and never touches a player's records or controls.
namespace autodromo::recovery {
inline constexpr int hz=FixedClock::hz,before=360,after=360,turn=152,wait=24,hold=84,compare=144;
static_assert(hz==240);
inline constexpr int realtime=180,freeze=120,frames=900;
inline constexpr int width=960,height=584,top=106;
struct Snapshot {
    Pose pose;
    DrivingKeys keys;
    TrailSnapshot trail;
    float time{},offset{};
    float drift() const {return std::atan2(-pose.lateral,pose.speed)*180.f/pi;}
};
using Trace=std::vector<Snapshot>;
inline Trace drive(const Track& track,bool correct) {
    Vehicle car(track,Car::filo);
    car.setWeather(Weather::rain);
    car.reset(-65,-4.5f);
    DrivingKeyboard input;
    SteeringInput steering;
    TireTrail trail;
    int tick=0;
    auto advance=[&] {
        auto sample=input.consume();
        if(sample.tap) steering.press(sample.tap);
        car.step(steering.apply({},sample.keys,car.state()));
        if(++tick%(hz/TireTrail::hz)==0) trail.push(car.state(),track,car.contact().segment,Weather::rain);
        return sample.keys;
    };
    input.change(DriveKey::up,true);
    while(car.state().kmh()<120 && tick<12*hz) advance();
    if(car.state().kmh()<120) throw std::runtime_error("No se alcanzó la velocidad de entrada");
    // Replay once from rest to retain the exact approach, including tyre
    // temperatures, tread water and keyboard state before the turn.
    int start=tick;
    car.reset(-65,-4.5f);
    trail.clear();
    steering.reset();
    tick=0;
    if(start+turn<before) throw std::runtime_error("Aproximación demasiado breve");
    Trace framesByTick;
    framesByTick.reserve(before+after+1);
    int lift=start+turn;
    while(tick<=lift+after) {
        if(tick==start) input.change(DriveKey::right,true);
        if(tick==lift) {
            input.change(DriveKey::up,false);
            input.change(DriveKey::right,false);
        }
        if(correct && tick==lift+wait) input.change(DriveKey::left,true);
        if(correct && tick==lift+wait+hold) input.change(DriveKey::left,false);
        int step=tick;
        auto pose=car.state();
        auto offset=car.contact().offset;
        float remainder=float(step%(hz/TireTrail::hz))/(hz/TireTrail::hz);
        auto wake=trail.snapshot(remainder);
        auto keys=advance();
        if(step>=lift-before)
            framesByTick.push_back({pose,keys,std::move(wake),float(step)/hz,offset});
    }
    return framesByTick;
}
struct Cursor {
    int tick;
    bool slow,still;
    explicit Cursor(int i) {
        slow=i>=realtime;
        int progress=i-realtime-hz;
        still=slow && progress>=compare && progress<compare+freeze;
        tick=slow?(progress<compare?progress:still?compare:progress-freeze):i*4-before;
    }
};
inline Request view(const Snapshot& state,Cursor cursor) {
    Request r;
    r.width=width;
    r.height=height;
    r.hud=r.performance=r.hints=false;
    r.selected=Circuit::bahia;
    r.selectedLight=Light::afternoon;
    r.session.weather=Weather::rain;
    r.time=state.time;
    r.car=Car::filo;
    r.pose=state.pose;
    r.trail=state.trail;
    r.motion=!cursor.slow;
    r.camera=cursor.slow?Camera::cabin:Camera::chase;
    return r;
}
struct Comparison {
    Trace a,b;
    explicit Comparison(const Track& track):a(drive(track,false)),b(drive(track,true)) {
        for(int i=0;i<=before+wait;++i) {
            if(simd_distance(a[i].pose.position,b[i].pose.position)>0 || a[i].drift()!=b[i].drift())
                throw std::runtime_error("Las entradas no coinciden");
        }
        bool kerb=false;
        for(int j=0;j<=before+after;++j) {
            const auto& point=b[j];
            if(point.pose.impact>0 || point.pose.damage.peak()>0)
                throw std::runtime_error("Contacto durante la corrección");
            for(auto& wheel:point.pose.wheels) if(wheel.surface!=Surface::asphalt) {
                if(j>=before || wheel.surface!=Surface::kerb)
                    throw std::runtime_error("La corrección salió del asfalto");
                kerb=true;
            }
        }
        if(!kerb) throw std::runtime_error("Falta el paso inicial por el piano mojado");
        auto i=before+compare;
        std::printf("Filo V8 | lift %.3f km/h, %.3f deg | +%.3f s: release %.3f, correct %.3f deg | offsets %.3f and %.3f m\n",
            a[before].pose.kmh(),a[before].drift(),float(compare)/hz,a[i].drift(),b[i].drift(),a.back().offset,b.back().offset);
        if(a[i].drift()<8 || std::abs(b[i].drift())>=2 || std::abs(b[i].pose.yawRate)>=.24f ||
           a.back().offset<=Track::halfWidth)
            throw std::runtime_error("El ensayo no reproduce el derrape");
    }
};
inline const char* cue(Cursor c) {
    if(c.tick<0) return "Ambos giran a la derecha a 120 km/h sobre el piano mojado.";
    if(c.still) return "A los 0,60 s, compara el ángulo de deriva de ambos autos.";
    if(c.tick<wait+hold) return "Ambos sueltan el acelerador. El segundo corrige a la izquierda durante 0,35 s.";
    if(c.tick<303) return "Suelta la flecha al recuperar la trayectoria.";
    return "El Filo con contravolante conserva las cuatro ruedas en el asfalto.";
}
inline void keys(spot::Art& g,double x,const DrivingKeys& k,spot::Color accent) {
    using namespace spot;
    for(int i=-1;i<=1;++i) {
        bool pressed=i==0?k.throttle:k.direction==i;
        double px=x+i*60,py=height+top-47;
        auto color=pressed?ink:white;
        g.rect(px-26,py-26,52,52,pressed?accent:ink.alpha(.8));
        g.save();
        g.offset(px,py);
        CGContextRotateCTM(g.ctx,i*1.570796327);
        g.line(0,14,0,-12,4,color);
        g.line(-11,-1,0,-12,4,color);
        g.line(11,-1,0,-12,4,color);
        g.restore();
    }
}
inline void captions(spot::Art& g,const Comparison& traces,Cursor c) {
    using namespace spot;
    constexpr Color slate{.043,.065,.092},quiet{.638,.703,.771},hot{1,.581,.266},cool{.204,.941,.84};
    constexpr double edge=top+height;
    g.rect(0,0,1920,top,slate);
    g.rect(0,edge,1920,1080-edge,slate);
    g.mark(41,34,36);
    g.type("Recuperar un derrape",spot::bold,105,70,49,white,0,-1.25);
    g.type("FILO V8   /   BAHÍA CLARA   /   LLUVIA   /   SIN AYUDAS",book,733,64,23,ice,0,1.1);
    g.type(c.still?"PAUSA   +0,60 s":c.slow?"CABINA   ×0,25":"EXTERIOR   ×1",spot::bold,1877,65,26,c.still?cool:white,1,.7);
    g.rect(958,top,4,height,slate);
    g.save();
    CGContextClipToRect(g.ctx,CGRectMake(0,top,1920,height));
    g.shade(0,top,0,top+154,ink.alpha(.82),ink.alpha(0));
    g.shade(0,edge,0,edge-157,ink.alpha(.84),ink.alpha(0));
    g.restore();
    auto sample=c.tick+before;
    for(int j=0;j<2;++j) {
        const auto& s=(j?traces.b:traces.a)[sample];
        int x=width*j;
        auto accent=j?cool:hot;
        g.bar(x+44,144,8,25,7,accent);
        g.type(j?"Contravolante breve":"Sin contravolante",spot::bold,x+77,171,36,white,0,-.68);
        keys(g,x+136,s.keys,accent);
        char num[40];
        std::snprintf(num,sizeof num,"%.0f",s.pose.kmh());
        g.type(num,numeric,x+803,edge-23,63,white,1);
        g.type("km/h",spot::bold,x+814,edge-25,29,white);
        int side=j?1704:216;
        g.type("DERIVA",spot::bold,side,edge+77,22,quiet,.5,3.5);
        int tenths=int(std::round(std::abs(s.drift())*10));
        std::snprintf(num,sizeof num,"%d,%d°",tenths/10,tenths%10);
        g.type(num,numeric,side+7,edge+194,115,accent,.5,-2);
        bool kerb=std::ranges::any_of(s.pose.wheels,[](const auto& w){return w.surface==Surface::kerb;});
        const char* surface=std::abs(s.offset)>Track::halfWidth+Track::kerbWidth?
            "ESCAPATORIA":kerb?"PIANO":"ASFALTO";
        g.type(surface,spot::bold,
               side,edge+247,24,white,.5,1.65);
    }
    // One physical sample per point, common axes and common time cursor.
    constexpr double left=476,right=1444,base=924;
    auto px=[](int i){return left+(right-left)*i/(before+after);};
    auto py=[](double value){return base-7.65*std::abs(value);};
    for(int i=0;i<=20;i+=10) {
        g.line(left,py(i),right,py(i),1.5,ice.alpha(.22));
        g.type(i==0?"0°":i==10?"10°":"20°",book,left-15,py(i)+6,19,quiet,1);
    }
    g.rect(px(before+wait),py(24),px(hold)-px(0),base-py(24),cool.alpha(.078));
    g.line(px(before),py(24),px(before),base+10,2,quiet);
    g.type("AL SOLTAR EL ACELERADOR",spot::bold,px(before)-11,745,17,ice,1,1.55);
    double mid=px(before+wait+hold/2);
    g.line(mid,752,mid,766,2,cool.alpha(.55));
    g.type("CONTRAVOLANTE",spot::bold,mid+22,745,17,cool,.5,1.4);
    if(c.still) {
        g.line(px(sample),py(17),px(sample),base,1.5,ice.alpha(.48));
        g.type("+0,60 s",book,px(sample)+6,958,20,ice,.5);
    }
    g.type("−1,5 s",book,left,958,20,quiet);
    g.type("0",book,px(before),958,20,quiet,.5);
    g.type("+1,5 s",book,right,958,20,quiet,1);
    for(int j=0;j<2;++j) {
        const auto& s=j?traces.b:traces.a;
        auto color=j?cool:hot;
        int last=0;
        for(int i=1;i<=sample;++i) {
            g.line(px(last),py(s[last].drift()),px(i),py(s[i].drift()),4.7,color);
            last=i;
        }
        g.circle(px(sample),py(s[sample].drift()),9,slate);
        g.circle(px(sample),py(s[sample].drift()),6.5,color);
    }
    g.rect(0,986,1920,94,ink);
    g.type(cue(c),book,960,1047,34,white,.5,-.35);
}

} // namespace autodromo::recovery
