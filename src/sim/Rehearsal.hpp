#pragma once
#include "Campaign.hpp"
#include "TireTrail.hpp"
#include <memory>
#include <optional>
#include <vector>

namespace autodromo {
// Only a full integrator snapshot of the current driver or a local
// exercise instructor can seed a run. External ghosts provide no state.
enum class Tutor { local,previous,record,instructor,rival };
struct ExercisePath {
    float first{},brake{},apex{},exit{};
    std::array<V2,161> samples{};
    V2 at(float station) const {
        float i=saturate((station-first)/(exit-first))*float(samples.size()-1);
        auto k=std::min(unsigned(i),unsigned(samples.size())-2);
        return samples[k]+(samples[k+1]-samples[k])*(i-k);
    }
};
struct DrillPlan {
    std::shared_ptr<const Vehicle> start;
    unsigned turn{};
    Tutor source{};
    float entry{},apex{},exit{};
    TurnSample target{};
    struct Point {float seconds{},kmh{},offset{},throttle{},brake{};};
    std::array<Point,129> trace{}; // equal spacing, includes entry and exit
    struct Key {Pose pose; float station;};
    static constexpr unsigned hz=30;
    std::vector<Key> ghost;
    Event exercise{};
    std::shared_ptr<const ExercisePath> path;
};
enum class DrillPhase { ready,approach,turn,result,limits,reverse,timeout,impact };
struct DrillView {
    unsigned turn{},attempt{};
    DrillPhase phase{};
    Tutor source{};
    float countdown{},metres{},brakeIn{},toApex{},remaining{},progress{};
    float targetKmh{},targetOffset{},offset{};
    double seconds{},gap{},best{};
    Advice analysis;
    std::shared_ptr<const TurnTrace> trace;
    Event exercise{};
    std::shared_ptr<const ExercisePath> path;
    Medal medal{},record{};
    bool saving{},failed{};
    bool studying() const {return exercise.kind==EventKind::exercise && exercise.round<exercises.size();}
    bool done() const {return phase>=DrillPhase::result;}
    bool frozen() const {return turn && (phase==DrillPhase::ready || done());}
    const char* reference() const {
        switch(source) {
            case Tutor::rival:return "RIVAL";
            case Tutor::instructor:return "GUÍA";
            case Tutor::record:return "RÉCORD";
            case Tutor::previous:return "ANTERIOR";
            default:return "TU PASO";
        }
    }
};
class CornerPractice {
public:
    static constexpr unsigned readyTicks=FixedClock::hz*2;
    CornerPractice(const Track& track,DrillPlan plan);
    void retry();
    void step(Controls input);
    const Vehicle& car() const {return *vehicle_;}
    const DrillView& view() const {return view_;}
    double elapsed() const {return ticks_*FixedClock::period;}
    TrailSnapshot wake() const;
    std::optional<DrillPlan::Key> guide() const;
private:
    const Track& track_;
    DrillPlan plan_;
    std::optional<Vehicle> vehicle_;
    TireTrail trail_;
    DrillView view_{};
    TurnTrace trace_{};
    unsigned ticks_{},bad_{},pedal_{},nextStation_{};
    float last_{},furthest_{},mark_{};
    double start_{};
    bool apex_{};
    void sample();
};
}
