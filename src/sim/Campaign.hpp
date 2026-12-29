#pragma once
#include "Sport.hpp"
#include "Coach.hpp"
#include "Paint.hpp"
#include "Track.hpp"
#include "Conditions.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <vector>
#include <cstdint>

namespace autodromo {
enum class EventKind : unsigned { free,school,regional,world,weekly,challenge,exercise };
struct Event {
    EventKind kind{};
    unsigned round{};
    bool operator==(const Event&) const = default;
    bool series() const {return kind==EventKind::regional || kind==EventKind::world;}
    bool againstClock() const {return kind==EventKind::school || kind==EventKind::weekly || kind==EventKind::challenge;}
    const char* title() const {
        switch(kind) {
            case EventKind::school:return "Escuela de conducción";
            case EventKind::exercise:return "Escuela de técnica";
            case EventKind::regional:return "Copa del Pacífico";
            case EventKind::world:return "Campeonato Internacional";
            case EventKind::weekly:return "Reto semanal";
            case EventKind::challenge:return "Contrarreloj de élite";
            default:return "Sesión libre";
        }
    }
};
enum class Medal { none,bronze,silver,gold };
inline constexpr const char* medalName(Medal m) {
    return m==Medal::gold?"Oro":m==Medal::silver?"Plata":m==Medal::bronze?"Bronce":"Sin marca";
}
struct Objective {
    Car car;
    Circuit circuit;
    Weather weather;
    double target,gold;
    unsigned bonus;
    const char* title;
    const char* tip;
    double silver() const {return .5*(target+gold);}
    // Judge the millisecond shown on both clocks. A 62.0004 and a
    // 62.0000 both display as 1:02.000.
    Medal grade(double seconds) const {
        if(!(seconds>0 && seconds<3600)) return Medal::none;
        double lap=std::round(seconds*1000.)/1000.;
        return lap<=gold?Medal::gold:lap<=silver()?Medal::silver:lap<=target?Medal::bronze:Medal::none;
    }
};
inline constexpr std::array lessons{
    Objective{Car::cala,Circuit::bahia,Weather::dry,100.,68.,700,"C   /   Trazada",
              "Sigue la línea. Abre la dirección antes de acelerar."},
    Objective{Car::bruma,Circuit::spa,Weather::dry,238.,200.,1100,"B   /   Frenada",
              "Frena en recta y suelta el pedal al entrar en curva."},
    Objective{Car::arco,Circuit::panorama,Weather::rain,238.,185.,1800,"A   /   Lluvia",
              "Evita los pianos mojados. Acelera de forma progresiva."}
};

enum class Technique { braking,apex,exit };
struct Exercise {
    Technique skill;
    unsigned turn;
    const char* corner;
    const char* hint;
    const char* title() const {
        return skill==Technique::braking?"Punto de frenada":skill==Technique::apex?"Trazada":"Velocidad de salida";
    }
    // Error in metres for braking / apex, percentage of speed lost
    // at the exit. Each task also has a time limit to rule out crawling.
    static constexpr std::array<double,3> timeFactor{1.35,1.18,1.07};
    constexpr auto bands() const {
        if(skill==Technique::braking) return std::array{14.,7.,3.};
        if(skill==Technique::apex) return std::array{2.5,1.3,.55};
        return std::array{20.,10.,3.};
    }
    double error(const Advice& a) const {
        const auto& t=a.reference;
        const auto& p=a.own;
        if(skill==Technique::braking) {
            if(p.brakeBefore<0 || t.brakeBefore<0) return 999.;
            return std::abs(p.brakeBefore-t.brakeBefore);
        }
        if(skill==Technique::apex) return std::abs(p.offset-t.offset);
        return 100.*std::max(0.f,t.exitKmh-p.exitKmh)/std::max(1.f,t.exitKmh);
    }
    Medal grade(const Advice& a) const {
        if(!a.compared || !(a.own.duration>0 && a.reference.duration>0)) return Medal::none;
        double miss=error(a);
        for(unsigned i=3;i;--i) {
            auto limit=a.reference.duration*timeFactor[i-1];
            if(miss<=bands()[i-1] && std::round(a.own.duration*1000)<=std::round(limit*1000))
                return Medal(i);
        }
        return Medal::none;
    }
};
inline constexpr std::array exercises{
    Exercise{Technique::braking,1,"El Faro","Frena al llegar a la marca y suelta el pedal al empezar a girar."},
    Exercise{Technique::apex,4,"La Horquilla","Entra por fuera. Busca el vértice izquierdo sin tocar la tierra."},
    Exercise{Technique::exit,8,"La Bahía","Abre la dirección para acelerar hacia la recta de meta."},
    Exercise{Technique::braking,1,"La Source","Frena con el auto recto. Reduce la presión al entrar en la horquilla."},
    Exercise{Technique::apex,3,"Raidillon","Mira hacia la cima y busca la referencia de la derecha."},
    Exercise{Technique::exit,19,"Bus Stop","Sacrifica la entrada para salir recto desde la última chicana."},
    Exercise{Technique::braking,1,"Hell Corner","El agua alarga la frenada. Busca la marca antes de girar."},
    Exercise{Technique::apex,9,"Sulman Park","Mantén un giro suave al pasar la cima sobre asfalto mojado."},
    Exercise{Technique::exit,18,"Forrest's Elbow","Dosifica el acelerador al salir hacia la recta de Conrod."}
};
static_assert(exercises.size()==3*lessons.size());
inline constexpr std::array challenges{
    Objective{Car::cala,Circuit::bahia,Weather::dry,62.,60.5,1050,"El límite del puerto","Conserva velocidad en La Horquilla."},
    Objective{Car::bruma,Circuit::panorama,Weather::dry,161.,158.,1600,"La montaña","Cruza la cima con el volante recto."},
    Objective{Car::filo,Circuit::spa,Weather::dry,167.,162.,2200,"Sector de las Ardenas","Prioriza la salida de La Source."},
    Objective{Car::arco,Circuit::spa,Weather::storm,212.,206.,2000,"Bajo la tormenta","Busca asfalto fuera de los charcos."}
};
// 1970-01-01 was Thursday. The rotation advances at 00:00 UTC on Monday.
inline unsigned competitionWeek(std::int64_t epoch) {
    return unsigned(std::max<std::int64_t>(0,epoch+3*86400)/(7*86400));
}
inline unsigned competitionWeek() {
    return competitionWeek(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
}
inline Objective objective(Event e) {
    if(e.kind==EventKind::weekly) {
        // A complete calendar covers every car, circuit and surface once.
        // Gold gives about 2% over the stock Sport demonstration with the
        // slowest of the eight assist combinations. Bronze leaves 12%.
        constexpr std::array<unsigned,36> times{
            187,59,171,161,71,206,164,64,244,195,67,217,
            199,66,188,174,77,225,180,70,214,165,54,183,
            212,72,207,189,64,189,149,57,231,180,61,199};
        unsigned round=e.round%times.size();
        auto car=Car(round%4);
        auto track=circuits[round%3];
        auto weather=Weather((round/4+round/12)%3);
        double gold=times[round];
        return {car,track,weather,std::ceil(gold*1.095),gold,1400,"Desafío de la semana","Una vuelta válida. Se renueva el lunes UTC."};
    }
    if(e.kind==EventKind::challenge) return challenges.at(e.round);
    return lessons.at(e.kind==EventKind::exercise?e.round/3:e.round);
}
struct Meeting {
    Circuit circuit;
    Weather weather;
    unsigned laps,skill;
    bool evolving;
};
inline constexpr std::array regionalCalendar{
    Meeting{Circuit::bahia,Weather::dry,1,0,false},
    Meeting{Circuit::bahia,Weather::rain,3,0,false},
    Meeting{Circuit::panorama,Weather::dry,3,1,false}
};
inline constexpr std::array worldCalendar{
    Meeting{Circuit::spa,Weather::dry,3,1,false},
    Meeting{Circuit::panorama,Weather::rain,3,2,true},
    Meeting{Circuit::spa,Weather::dry,5,2,true}
};
inline Meeting meeting(Event e) {
    return (e.kind==EventKind::regional?regionalCalendar:worldCalendar).at(e.round);
}
struct Sponsor {
    const char* team;
    const char* brand;
    const char* goal;
    unsigned level,place,bonus;
    bool clean;
};
inline constexpr std::array sponsors{
    Sponsor{"Independiente","Sin patrocinador","Contrato libre",0,6,0,false},
    Sponsor{"Bahía Racing","Surco","Terminar sin incidentes",1,6,250,true},
    Sponsor{"Altura Sport","Cumbre","Subir al podio",2,3,500,false},
    Sponsor{"Vector GP","Atria","Ganar sin incidentes",3,1,1100,true}
};
struct Equipment {
    bool owned{};
    unsigned upgrades{};
    Livery paint{};
    Setup setup{};
};
enum class Item : unsigned { car=0,power=powerKit,brakes=brakeKit,tires=tireKit };
inline constexpr std::array<unsigned,4> prices{0,1600,4700,3200};
inline constexpr unsigned price(Car car,Item item) {
    return item==Item::car?prices[unsigned(car)]:item==Item::power?650:item==Item::brakes?480:400;
}
inline constexpr std::array<unsigned,6> scoring{25,18,15,12,10,8};
struct Standings {
    using Field=std::array<unsigned,scoring.size()>;
    Field points{};
    unsigned rounds{},season{1};
    // Rows are meetings, columns are the persistent entrant IDs. A zero
    // means the race has not been held. Start order never affects ties.
    std::array<Field,3> places{};
    void post(const Field& scores) {
        if(rounds==places.size() || !std::is_permutation(scores.begin(),scores.end(),scoring.begin()))
            throw std::invalid_argument("Resultados de campeonato inválidos");
        for(unsigned i=0;i<points.size();++i) {
            auto rank=std::find(scoring.begin(),scoring.end(),scores[i]);
            places[rounds][i]=1+unsigned(rank-scoring.begin());
            points[i]+=scores[i];
        }
        ++rounds;
    }
    unsigned finishes(unsigned id,unsigned place) const {
        unsigned count=0;
        for(unsigned i=0;i<rounds;++i) count+=places[i][id]==place;
        return count;
    }
    bool ahead(unsigned a,unsigned b) const {
        if(points[a]!=points[b]) return points[a]>points[b];
        // Count back from wins to sixth places. If the scorecards
        // match, reward the better finish at the most recent meeting.
        for(unsigned p=1;p<=points.size();++p) {
            unsigned left=finishes(a,p),right=finishes(b,p);
            if(left!=right) return left>right;
        }
        for(unsigned i=rounds;i>0;--i)
            if(places[i-1][a]!=places[i-1][b]) return places[i-1][a]<places[i-1][b];
        return a<b;
    }
    Field order() const {
        Field ids{0,1,2,3,4,5};
        std::sort(ids.begin(),ids.end(),[&](unsigned a,unsigned b){return ahead(a,b);});
        return ids;
    }
    unsigned position() const {
        unsigned better=0;
        for(unsigned i=1;i<points.size();++i) better+=ahead(i,0);
        return better+1;
    }
};
struct Stable {
    unsigned license{},challenges{},team{},remaining{};
    unsigned week{};
    bool weeklyWon{};
    std::array<double,lessons.size()> certificates{};
    std::array<Medal,exercises.size()> training{};
    std::array<double,autodromo::challenges.size()> results{};
    double weeklyTime{};
    double best(Event event) const {
        if(event.kind==EventKind::school && event.round<certificates.size()) return certificates[event.round];
        if(event.kind==EventKind::challenge && event.round<results.size()) return results[event.round];
        return event.kind==EventKind::weekly && week==event.round?weeklyTime:0;
    }
    std::array<Equipment,4> fleet{};
    std::array<Standings,2> championships{};
    std::array<std::vector<Standings>,2> archive;
    const Standings& season(unsigned series,unsigned back) const {
        auto& earlier=archive.at(series);
        return back && back<=earlier.size()?earlier[earlier.size()-back]:championships.at(series);
    }
    Stable() {fleet[0].owned=true;}
    const Equipment& car(Car c) const {return fleet.at(unsigned(c));}
    const char* credential() const {
        constexpr const char* names[]{"Aspirante","Licencia C","Licencia B","Licencia A"};
        return names[std::min(license,3u)];
    }
    bool eligible(Event e,Car model) const {
        if(e.kind==EventKind::school) return e.round<lessons.size() && e.round<=license;
        if(e.kind==EventKind::challenge) return e.round<autodromo::challenges.size();
        if(e.kind==EventKind::weekly) return e.round==week;
        if(!e.series()) return true;
        unsigned id=e.kind==EventKind::world;
        if(e.round>=3 || e.round>championships[id].rounds || !car(model).owned) return false;
        return id?(license>=3 && (championships[0].rounds==3 || championships[0].season>1)):license>=1;
    }
};
}
