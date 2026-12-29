#pragma once
#include "Cars.hpp"
#include <cstdint>

namespace autodromo {
enum class Transmission : unsigned { automatic, sequential, clutch };
enum class Compound : unsigned { road,endurance,soft,rain,touring,automatic };
inline constexpr unsigned compoundCount=unsigned(Compound::automatic);
constexpr const char* compoundName(Compound set) {
    switch(set) {
        case Compound::endurance:return "Resistencia";
        case Compound::soft:return "Blando";
        case Compound::rain:return "Lluvia";
        case Compound::touring:return "Turismo";
        case Compound::automatic:return "Automático";
        default:return "Mixto";
    }
}
constexpr Compound nextCompound(Compound set,bool pit=true,int step=1) {
    // Storage numbers are stable. Keep rain next to the automatic pit call.
    constexpr std::array options{Compound::road,Compound::endurance,Compound::soft,
                                 Compound::touring,Compound::rain,Compound::automatic};
    static_assert(options.size()==compoundCount+1);
    int index=int(std::find(options.begin(),options.end(),set)-options.begin());
    int count=int(compoundCount)+int(pit);
    return options[(index+count+step)%count];
}
// Relative to the standard grooved road tire. Water film is the measured
// condition of the asphalt. A soft slick trades heat life and drainage for
// dry force, a rain tire overheats as the racing line dries out.
struct Tread {
    static float friction(Compound set,float film,float temperature) {
        float hot=std::clamp((temperature-90.f)/54.f,0.f,1.f);
        switch(set) {
            // Dry response calibrated against KIT asphalt A3. The wet
            // and longevity trade-offs are independent game assumptions.
            case Compound::touring:return .74f+.135f*film;
            case Compound::endurance:return 1.036f-.146f*film-.012f*hot;
            case Compound::soft:return 1.108f-.406f*film-.074f*hot;
            case Compound::rain:return .921f+.318f*film-.115f*hot*(1-film);
            default:return 1.f;
        }
    }
    static float wearRate(Compound set,float film) {
        switch(set) {
            case Compound::endurance:return .69f;
            case Compound::touring:return .52f;
            case Compound::soft:return 2.67f-.57f*film;
            case Compound::rain:return 3.75f-2.69f*film;
            default:return 1.f;
        }
    }
    static Compound recommend(float film,float forecast,float remainingMetres) {
        if(film>.44f || forecast>.54f) return Compound::rain;
        if(film>.16f || forecast>.24f) return Compound::road;
        return remainingMetres>10400.f?Compound::endurance:Compound::soft;
    }
};
enum Upgrade : unsigned { powerKit=1, brakeKit=2, tireKit=4 };

// Each zero detent reproduces the factory suspension and drivetrain.
// Work in increments from that baseline so changing chassis or installed
// parts doesn't carry over absolute rates from another car.
struct ChassisSettings {
    int bias{},rearPressure{},bump{},rebound{},bars{},coast{},aero{},gearing{};
    bool operator==(const ChassisSettings&) const = default;
    static constexpr auto controls() {
        return std::array{&ChassisSettings::bias,&ChassisSettings::rearPressure,
            &ChassisSettings::bump,&ChassisSettings::rebound,&ChassisSettings::bars,
            &ChassisSettings::coast,&ChassisSettings::aero,&ChassisSettings::gearing};
    }
    bool valid() const {
        for(auto member:controls()) if(this->*member<-4 || this->*member>4) return false;
        return true;
    }
    float brakeShare(bool front) const {
        float shift=.005f*bias;
        return front?.31f+shift:.19f-shift; // per wheel
    }
    float compression() const {return 1.f+.075f*bump;}
    float extension() const {return 1.f+.075f*rebound;}
    float antiRoll(bool front) const {return 1.f+(front?.09f:-.09f)*bars;}
    float aeroShift() const {return .01f*aero;}
    float finalDrive(const Specification& car) const {return car.finalDrive*(1.f+.02f*gearing);}
};

// Five detents, centre is the homologated setup. Pressures are cold
// gauge kPa. The garage and the simulation agree on units and limits.
struct Setup {
    Transmission transmission{};
    int springs{},differential{},wing{};
    unsigned pressure{205},fuel{48},upgrades{};
    Compound compound{};
    ChassisSettings tune{};
    bool operator==(const Setup&) const = default;
    bool valid() const {
        auto detent=[](int i){return i>=-2 && i<=2;};
        return transmission<=Transmission::clutch && detent(springs) && detent(differential)
            && detent(wing) && pressure>=165 && pressure<=245 && fuel>=1 && fuel<=48 && upgrades<=7
            && compound<Compound::automatic && tune.valid() && cold(2)>=165 && cold(2)<=245;
    }
    Setup stock() const {return {.transmission=transmission};}
    float springRate() const {return 1.f+.10f*springs;}
    float lockRate(float throttle=1) const {
        // Ramp onto the coast setting when the drive torque is lifted.
        float overrun=1.f-std::clamp(5.f*throttle,0.f,1.f);
        return (1.f+.36f*differential)*(1.f+overrun*.14f*tune.coast);
    }
    int cold(unsigned wheel) const {return int(pressure)+(wheel>=2?5*tune.rearPressure:0);}
    float downforce() const {return 1.f+.12f*wing;}
    float drag() const {return 1.f+.034f*wing;}
    constexpr float torque() const {return upgrades&powerKit?1.055f:1.f;}
    float grip() const {return upgrades&tireKit?1.036f:1.f;}
    const char* shiftLabel() const {
        return transmission==Transmission::automatic?"Automática":
               transmission==Transmission::sequential?"Secuencial":"Manual con embrague";
    }
};

// Racing exhaust and gear losses are reflected in wheel power. Fuel flow
// uses positive shaft work, a load-dependent efficiency and an idle floor.
// Constants tune fictional cars, not a manufacturer-specific ECU map.
inline double fuelRate(const Specification& engine,float shaftWatts,float throttle,float rpm) {
    if(engine.electric() || rpm<=0) return 0;
    const double idle=.31+.11*engine.cylinders;
    const double load=std::clamp(shaftWatts/(1000.*engine.peakKW()),0.,1.);
    const double efficiency=.20+.14*std::sqrt(load);
    const double pump=.00027*std::max(0.f,rpm-940.f)*throttle;
    return idle+pump+std::max(0.f,shaftWatts)*3600./(32.e6*efficiency);
}

struct TireLife {
    static constexpr float air=101.325f;
    static float pressure(float coldKpa,float carcassC,float deflation) {
        // Ideal gas in a nearly constant volume. A puncture vents to ambient.
        return std::max(0.f,(coldKpa+air)*(carcassC+273.15f)/295.15f-air)*(1-std::clamp(deflation,0.f,1.f));
    }
    static float grip(float wear,float kPa) {
        // Keep a broad optimum. An actual flat already has a force/radius
        // penalty in the damage solver, so pressure loss is bounded here.
        float excess=std::max({0.f,184.f-kPa,kPa-259.f});
        float loss=std::min(.13f,.000044f*excess*excess);
        float thin=std::clamp((wear-.22f)/.78f,0.f,1.f);
        return (1.f-loss)*(1.f-.26f*thin*thin);
    }
    static float abrasion(float slidingW,float rollingW,float treadC,float kPa,float wet) {
        // Wear per second from dissipated contact work. Water cools the
        // wear surface, underinflation concentrates heat on the shoulders.
        float hot=1+std::clamp((treadC-93.f)/60.f,0.f,2.f);
        float low=1+std::clamp((190.f-kPa)/90.f,0.f,1.f);
        return (slidingW+.12f*rollingW)*hot*low*(1-.32f*wet)/16500000.f;
    }
};
}
