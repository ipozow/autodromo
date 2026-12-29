#pragma once
#include "TireTrail.hpp"
#include "Records.hpp"
#include "Rehearsal.hpp"
#include "Trackside.hpp"
#include <optional>

namespace autodromo {
struct SharedLap {
    static constexpr std::size_t limit=32u<<20;
    std::string name;
    std::vector<std::byte> file;
};
enum class TrialPhase : unsigned { practice, approach, timed, invalid };
enum class TrialInvalid : unsigned { none, recovery, limits, discontinuity, timeout, incomplete };
enum class RecordStatus : unsigned { memory, saving, saved, failed };
// Keep the numeric values used by earlier telemetry recordings.
enum class GhostMode : unsigned { previous, best, hidden };
inline constexpr GhostMode defaultGhost=GhostMode::best;
constexpr GhostMode nextGhost(GhostMode current) {
    if(current==GhostMode::best) return GhostMode::previous;
    return current==GhostMode::previous?GhostMode::hidden:GhostMode::best;
}
// Live, entry-aligned replay after a turn. "offset" is relative to each
// recording's first crossing of that corner's entry, not to the lap clock.
struct CornerInset {
    Pose car,ghost;
    double offset{},duration{};
};
struct TrialView {
    TrialPhase phase{TrialPhase::practice};
    GhostMode mode{defaultGhost};
    RecordStatus storage{RecordStatus::memory};
    unsigned lap{}, sector{}, corner{}; // lap and completed turn number start at 1, sector at 0
    float distance{}, toLine{};
    float brakeIn{-1}; // to a measured reference braking point for the upcoming turn
    unsigned brakeTurn{};
    bool instructor{};
    Advice debrief{};
    bool external() const {return instructor || rival[0];}
    const char* source(const char* fallback) const {return instructor?"GUÍA":rival[0]?"RIVAL":fallback;}
    double elapsed{}, last{}, best{}, reference{}, delta{};
    double cornerTime{}, cornerDelta{}, cornerAge{}, splitAge{};
    std::array<double,3> sectorTimes{}, referenceTimes{}, lastTimes{},bestTimes{};
    CornerTimes corners{},lastCorners{},bestCorners{};
    std::array<char,2*RecordBook::nameLimit+1> rival{};
    bool improved{}, wrongWay{}, hasGhost{},completed{};
    bool justFinished{}; // previous crossing completed a valid lap in this live session
    TrialInvalid invalid{}; // set only during the current invalid lap
    Pose ghost{};
    float ghostDistance{};
    std::optional<CornerInset> inset;
    Reward reward{};
    unsigned rewardLap{};
    std::optional<std::int64_t> reputationAfter;
};

struct Clip {
    Advice advice{};
    unsigned turn{};
    double position{},duration{},leadIn{},turnTime{},comparison{},delta{};
    float referenceKmh{};
    bool still{};
    Trackside::Arrival sound;
    std::optional<TurnTrace> trace;
};
struct TurnReplay {
    Clip clip;
    Pose car;
    TrialView timing;
    TrailSnapshot trail;
};

// All mutations take place on the physics thread. Renderers only receive a
// snapshot with the two interpolated poses and the corresponding timing data.
class TimeTrial {
public:
    explicit TimeTrial(const Track&,bool enabled=true,std::filesystem::path records={},
                       DriverID driver=0,Car model=Car::bruma,
                       Weather weather=Weather::dry,DrivingAids aids={},Event event={});
    static std::vector<std::byte> share(const Track&,RecordBook&,RecordKey);
    static std::vector<std::byte> verify(const Track&,RecordKey,std::span<const std::byte> inputs);
    static double inspect(std::span<const std::byte>,const Track&,RecordKey);
    bool challenge(const SharedLap&);
    static void importLegacy(const Track&,const std::filesystem::path&,RecordBook&);
    void flush();
    ~TimeTrial();
    TimeTrial(const TimeTrial&)=delete;
    TimeTrial& operator=(const TimeTrial&)=delete;
    void start(float distance);
    void start(const Vehicle& car,float grid);
    void recover(float distance);
    void advance(float distance,const Pose& before,const Pose& after);
    void advance(const Vehicle& car,Controls input={});
    std::optional<DrillPlan> rehearse(GhostMode mode,bool completed,unsigned turn) const;
    unsigned lap() const;
    TrialView read(GhostMode mode=defaultGhost,bool completed=false) const;
    // A read-only comparison with both recordings aligned at corner entry.
    std::optional<TurnReplay> review(GhostMode mode,bool completed,unsigned turn,double position,bool telemetry=false) const;
    static constexpr unsigned sampleRate=120, limitSeconds=20*60;
private:
    struct State;
    std::unique_ptr<State> state_;
};

TrialView blendTrial(const TrialView& a,const TrialView& b,float fraction);
}
