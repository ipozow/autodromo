#pragma once
#include "Setup.hpp"
#include <cstdint>

namespace autodromo {
// More than one class can enter an open start. A class grid always
// selects cars by their installed power per tonne, including upgrades.
enum class Division : unsigned { touring,gt,pro };
constexpr unsigned powerIndex(Car car,Setup setup={}) {
    return unsigned(.5f+1000.f*spec(car).peakKW()*setup.torque()/spec(car).mass);
}
constexpr Division division(Car car,Setup setup={}) {
    auto index=powerIndex(car,setup);
    return index<180?Division::touring:index<295?Division::gt:Division::pro;
}
constexpr const char* divisionName(Division d) {
    return d==Division::touring?"Turismo":d==Division::gt?"Gran Turismo":"Prototipo";
}
constexpr Car classRival(Car player,unsigned id,Setup setup={}) {
    std::array<Car,cars.size()> eligible{};
    unsigned count=0;
    for(auto car:cars) if(division(car)==division(player,setup)) eligible[count++]=car;
    return count?eligible[id%count]:player;
}
enum class PitPlan : unsigned { balanced,early,late,call };
constexpr const char* pitTitle(PitPlan plan) {
    switch(plan) {
        case PitPlan::early:return "Temprana";
        case PitPlan::late:return "Tardía";
        case PitPlan::call:return "Manual";
        default:return "Equilibrada";
    }
}
struct Weekend {
    bool qualifying{},byClass{},stewards{},strategy{},changing{};
    PitPlan pit{};
    std::uint32_t seed{1735};
    Compound tires{Compound::automatic};
    constexpr bool operator==(const Weekend&) const = default;
    constexpr bool required(unsigned laps) const {return strategy && laps>1;}
};
struct Temperament {
    const char* title;
    float attack,precision,wetPace;
    PitPlan pit;
};
inline constexpr std::array pilotStyles{
    Temperament{"Piloto",0,1,0,PitPlan::balanced},
    Temperament{"Estratega",-.08f,.94f,.008f,PitPlan::late},
    Temperament{"Atacante",.18f,.74f,-.006f,PitPlan::early},
    Temperament{"Constante",-.16f,.97f,.003f,PitPlan::balanced},
    Temperament{"Velocista",.13f,.80f,-.008f,PitPlan::late},
    Temperament{"Especialista en lluvia",.04f,.86f,.018f,PitPlan::early}
};
constexpr unsigned plannedStop(PitPlan plan,unsigned laps) {
    if(laps<=1 || plan==PitPlan::call) return 0;
    if(plan==PitPlan::early) return 1;
    if(plan==PitPlan::late) return laps-1;
    return (laps+1)/2;
}
}
