#pragma once
#include "TireTrail.hpp"
#include "RacingLine.hpp"
#include "Racecraft.hpp"
#include <cstdint>

namespace autodromo {
enum class Discipline : unsigned { timeTrial, race, practice };
struct SessionConfig {
    Discipline mode{Discipline::timeTrial};
    unsigned laps{3};
    unsigned level{1};
    bool mixed{};
    constexpr bool timed() const {return mode==Discipline::timeTrial;}
    constexpr bool racing() const {return mode==Discipline::race;}
    constexpr const char* title() const {return timed()?"Contrarreloj":racing()?"Carrera":"Práctica";}
    constexpr const char* difficulty() const {return level==0?"Inicial":level==1?"Sport":"Experto";}
    constexpr const char* lineup() const {return mixed?"Mixta":"Monomarca";}
    void cycle() {mode=Discipline((unsigned(mode)+1)%3);}
    void length(int direction=1) {laps=1+2*((laps/2+3+direction)%3);}
    void pace(int direction=1) {level=(level+3+direction)%3;}
    bool operator==(const SessionConfig&) const = default;
};

inline constexpr unsigned fieldSize=6, rivals=fieldSize-1;
struct DriverIdentity {
    const char* tag;
    const char* name;
    unsigned paint,number;
    float pace,reaction;
};
// Entry zero always belongs to the player. ID, starting order and paint
// never change when a pass changes the ranking.
inline constexpr std::array<DriverIdentity,fieldSize> entrants{{
    {"TÚ", "Tú",       0xffffff,  7,1.f,   0.f},
    {"VER","L. Vera",  0x069985, 18,.977f, .30f},
    {"SOL","A. Solís", 0xf48212, 46,1.004f,.25f},
    {"BRU","N. Bruno", 0xd8e4f3, 32,.955f, .44f},
    {"ORT","I. Ortiz", 0x6242cb, 95,1.025f,.19f},
    {"DÍZ","M. Díaz",  0xcc1853, 63,.992f, .34f}
}};
enum class RacePhase { none, countdown, racing, classified };
struct RaceEntry {
    float progress{},station{};
    double finish{},last{},best{};
    unsigned lap{1};
    // Signed seconds to the player at a common timing point. A zero
    // interval uses metres until the next point. Never project a time.
    float interval{};
    int lapsApart{};
    Car model{Car::bruma};
};
struct RaceView {
    RacePhase phase{};
    double seconds{}; // Negative before the start, measured from lights out.
    unsigned laps{},position{};
    bool wrongWay{},mixed{};
    std::array<unsigned,fieldSize> order{};
    std::array<RaceEntry,fieldSize> entries{};
    std::array<Pose,rivals> opponents{};
    bool active() const {return phase!=RacePhase::none;}
    bool complete() const {return phase==RacePhase::classified;}
    bool countdown() const {return phase==RacePhase::countdown;}
    unsigned startSignal() const {
        if(countdown()) return seconds < -2?1:seconds < -1?2:3;
        return phase==RacePhase::racing && seconds<.38?4:0;
    }
};
RaceView interpolateRace(const RaceView&,const RaceView&,float blend);

// Copied only for active trails. Keep the histories out of RaceView, which
// is interpolated every frame and also used by the timing and audio paths.
using RivalTrails=std::array<TrailSnapshot,rivals>;

class Race {
public:
    static constexpr int startTicks=FixedClock::hz*3;
    Race(const Track&,Vehicle& player,SessionConfig);
    Race(const Race&)=delete;
    Controls scriptedInput();
    void step(Controls playerInput);
    void recover();
    RaceView read() const;
    void readTrails(RivalTrails& output) const;
    unsigned contacts() const {return contacts_;}
    unsigned recoveries() const {return recoveries_;}
private:
    struct Driver {
        Controls input{};
        float offset{},desiredSpeed{},traffic{};
        Racecraft tactics;
        unsigned stuck{};
        double lineTime{};
        float reverseMetres{};
    };
    const Track& track_;
    SessionConfig rules_;
    std::vector<Vehicle> bots_;
    std::vector<TireTrail> trails_{rivals};
    RacingLine line_;
    std::array<std::vector<RacingLine::Pace>,cars.size()> limits_;
    static constexpr float intervalSpacing=10;
    std::vector<std::array<float,fieldSize>> crossings_;
    std::array<Vehicle*,fieldSize> cars_{};
    std::array<RaceEntry,fieldSize> entries_{};
    std::array<Driver,fieldSize> drivers_{};
    int ticks_{-startTicks};
    unsigned contacts_{},recoveries_{};
    void plan(unsigned id);
    Controls drive(unsigned id);
    void score(unsigned id);
    void rejoin(unsigned id);
};
}
