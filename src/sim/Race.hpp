#pragma once
#include "Spray.h"
#include "WaterLine.hpp"
#include "Sport.hpp"
#include "Stint.hpp"
#include "PitLane.hpp"
#include "Climate.hpp"
#include "RacingLine.hpp"
#include "Racecraft.hpp"
#include "Career.hpp"
#include <cstdint>
#include <optional>
#include <functional>

namespace autodromo {
enum class Discipline : unsigned { timeTrial, race, practice };
struct SessionConfig {
    Discipline mode{Discipline::timeTrial};
    unsigned laps{3};
    unsigned level{1};
    bool mixed{};
    Weather weather{Weather::dry};
    DrivingAids aids{};
    Setup setup{};
    Weekend weekend{};
    Event event{};
    Livery paint{};
    unsigned sponsor{}; // snapshot of the active team when leaving the garage
    constexpr bool timed() const {return mode==Discipline::timeTrial;}
    constexpr bool racing() const {return mode==Discipline::race;}
    constexpr bool changing() const {return !timed() && weekend.changing;}
    Climate climate(float seconds) const {return climateAt(weather,changing(),seconds);}
    constexpr const char* title() const {return timed()?"Contrarreloj":racing()?"Carrera":"Práctica";}
    constexpr const char* difficulty() const {return level==0?"Inicial":level==1?"Sport":"Experto";}
    constexpr const char* lineup() const {return weekend.byClass?"Por clase":mixed?"Mixta":"Monomarca";}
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
enum class RacePhase { none, countdown, racing, classified, qualifying };
struct RaceEntry {
    float progress{},station{};
    double finish{},last{},best{};
    unsigned lap{1};
    // Signed seconds to the player at a common timing point. A zero
    // interval uses metres until the next point. Never project a time.
    float interval{};
    int lapsApart{};
    // Broadcast always references the race leader, regardless of camera.
    float leaderGap{};
    Car model{Car::bruma};
    bool retired{},depleted{};
    // Crossing is physical time. Finish includes all assessed time.
    double crossing{},penalty{},lastCutAt{};
    unsigned cuts{};
    unsigned grid{},stops{},mistakes{},stopLap{},incidents{};
    double qualifyingTime{},serviceLeft{},serviceTotal{};
    std::array<double,2> qualifyingGates{}; // cumulative elapsed times from the flying start
    double atGate(unsigned gate) const {
        return invalidTime?0.:gate==3?qualifyingTime:gate && gate<=2?qualifyingGates[gate-1]:0.;
    }
    unsigned lastGate() const {return atGate(3)?3:atGate(2)?2:atGate(1)?1:0;}
    bool invalidTime{},callPit{},inPit{},missedStop{};
    double sportingPenalty{};
    PitPhase pitPhase{};
    Compound compound{},choice{Compound::automatic},fitting{};
    bool assisted() const {return pitPhase!=PitPhase::track;}
};
struct RaceView {
    RacePhase phase{};
    double seconds{}; // Negative before the start, measured from lights out.
    unsigned laps{},position{};
    bool wrongWay{},mixed{},clean{true};
    Reward reward{};
    SportingReceipt sport{};
    bool saving{},saveFailed{};
    double cutAt{}; // first verified shortcut in race seconds
    double wrongWayAt{}; // deliberate reverse travel that cost the clean bonus
    std::array<unsigned,fieldSize> order{};
    std::array<RaceEntry,fieldSize> entries{};
    std::array<Pose,rivals> opponents{};
    std::optional<std::int64_t> reputationAfter;
    SpraySample spray{};
    WaterLine waterLine;
    Range range;
    float expectedFilm{};
    bool yellow{},localYellow{},formation{},qualifyingDone{};
    float incident{},yellowMetres{},qualifyingRemaining{},weatherTime{};
    unsigned culprit{},participants{fieldSize};
    bool qualifying() const {return phase==RacePhase::qualifying;}
    struct Split {
        unsigned posted{},position{},leader{};
        double elapsed{},sector{},delta{};
        bool compared() const {return posted>1 && elapsed>0;}
    };
    Split qualifyingSplit(unsigned gate) const {
        Split s{};
        s.elapsed=entries[0].atGate(gate);
        if(s.elapsed>0) {
            s.position=1;
            s.sector=s.elapsed-entries[0].atGate(gate-1);
        }
        double rival{};
        for(unsigned i=0;i<participants;++i) {
            double t=entries[i].atGate(gate);
            if(!t) continue;
            ++s.posted;
            if(i && (!rival || t<rival)) {rival=t;s.leader=i;}
            if(s.elapsed>t) ++s.position;
        }
        if(s.compared()) s.delta=s.elapsed-rival;
        return s;
    }
    bool onTrack(unsigned id) const {return id<participants && (!id || !qualifying());}
    bool active() const {return phase!=RacePhase::none;}
    bool complete() const {return phase==RacePhase::classified;}
    bool countdown() const {return phase==RacePhase::countdown;}
    // Controls end at the flag. The player's corrected finish still
    // leaves real time for any remaining rival to change the result.
    bool pending() const {return phase==RacePhase::racing && entries[0].crossing>0;}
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
    // Drive a single stock car with the qualifying controller. The observer
    // receives the starting state and each 240 Hz sample, returning false
    // to end the demonstration. No timing, race awards or records here.
    static void demonstrate(const Track&,Car,Weather,DrivingAids,unsigned level,float start,
                            unsigned maxTicks,const std::function<bool(const Vehicle&)>&);
    Controls scriptedInput();
    void step(Controls playerInput);
    void recover();
    bool complete() const;
    bool qualifying() const {return qualifying_;}
    bool servicing() const {return entries_[0].inPit;}
    bool pending() const {return entries_[0].crossing>0 && !complete();}
    RaceView read() const;
    void readTrails(RivalTrails& output) const;
    TireTrail::Mark lastMark(unsigned id) const {return trails_.at(id-1).latest();}
    const Vehicle& participant(unsigned id) const {return *cars_.at(id);}
    unsigned contacts() const {return contacts_;}
    unsigned recoveries() const {return recoveries_;}
private:
    struct Lap {
        double crossing{};
        unsigned tenths{};
        bool ineligible{};
    };
    struct Driver {
        Controls input{};
        float offset{},desiredSpeed{},traffic{},grip{1};
        Racecraft tactics;
        Stint stint{};
        unsigned stuck{},pitTicks{},errorTicks{},nextCheck{},flagTicks{},strandedTicks{};
        unsigned randomState{};
        bool penalised{};
        float errorSide{},entryOffset{};
        unsigned box{PitLane::boxes},assistedTicks{};
        double flyingStart{};
        bool finishedRun{};
        float reverseMetres{};
        std::array<Lap,5> laps{};
    };
    const Track& track_;
    SessionConfig rules_;
    std::vector<Vehicle> bots_;
    std::vector<TireTrail> trails_{rivals};
    SprayMeter spray_;
    WaterLine waterLine_;
    std::array<std::array<WaterLine::Pass,2>,fieldSize> wetTyres_{};
    void clearWater(unsigned first);
    RacingLine line_;
    // At most one custom build shares the field with the stock models.
    unsigned profileIndex(unsigned id) const {
        if(!id && (rules_.setup.wing || rules_.setup.upgrades&tireKit)) return cars.size();
        return unsigned(cars_[id]->model());
    }
    std::array<std::vector<RacingLine::Pace>,cars.size()+1> limits_,rainLimits_,stormLimits_,qualifyingLimits_;
    unsigned weatherTick_{};
    float expectedFilm_{};
    bool lastTireButton_{};
    static constexpr float intervalSpacing=10;
    std::vector<std::array<float,fieldSize>> crossings_;
    std::array<Vehicle*,fieldSize> cars_{};
    std::array<RaceEntry,fieldSize> entries_{};
    std::array<Driver,fieldSize> drivers_{};
    int ticks_{-startTicks};
    unsigned contacts_{},recoveries_{};
    std::array<std::array<ContactSeries,fieldSize>,fieldSize> contactLog_{};
    unsigned wreckTicks_{};
    std::array<unsigned,fieldSize> slots_{3,0,1,2,4,5};
    bool qualifying_{},lastPitButton_{};
    unsigned gridDelay_{},yellowTicks_{},culprit_{};
    float incident_{};
    std::array<unsigned,fieldSize> qualifyingOrder() const;
    void position(unsigned id,float distance,float offset);
    void qualify(Controls);
    void grid();
    void steward(unsigned id);
    void service(unsigned id);
    Controls pitInput(unsigned id);
    bool nearYellow(unsigned id) const;
    void personality(unsigned id,float& desired,float& speed,float pressure);
    void penalty(unsigned id,double seconds);
    void alert(unsigned id);
    struct Excursion {
        double ticks{},ticksAtLine{};
        float saved{},travel{},savedAtLine{};
        unsigned lap{},tenths{}; // origin and time already assessed
    };
    std::array<Excursion,fieldSize> excursions_{};
    double cutAt_{};
    double wrongWayAt_{};
    float controlledRetreat_{};
    bool clean_{true};
    void plan(unsigned id);
    Controls drive(unsigned id);
    void score(unsigned id);
    void checkLimits(unsigned id,float advance,double fraction,bool final);
    void settleExcursion(unsigned id,double at,bool closing=true);
    void updateLaps(unsigned id);
    void rejoin(unsigned id,double at);
};
}
