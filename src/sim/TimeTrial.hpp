#pragma once
#include "TireTrail.hpp"
#include "Records.hpp"
#include "Trackside.hpp"
#include <optional>

namespace autodromo {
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
    double elapsed{}, last{}, best{}, reference{}, delta{};
    double cornerTime{}, cornerDelta{}, cornerAge{}, splitAge{};
    std::array<double,3> sectorTimes{}, referenceTimes{}, lastTimes{},bestTimes{};
    CornerTimes corners{},lastCorners{},bestCorners{};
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

// Equal-distance samples, independent of each lap's passage time. Only filled
// when the driver asks for a telemetry plot during a replay.
struct TurnTrace {
    static constexpr unsigned count=65;
    struct Point {
        float kmh{}, throttle{}, brake{}, lateral{};
    };
    std::array<Point,count> lap{},reference{};
    // Local delta from the first passage of the entry, in seconds. The
    // endpoint uses the interpolated 240 Hz crossing rather than a 120 Hz key.
    std::array<float,count> gap{};
    double apexGap{};
    float apexKmh{},referenceApexKmh{};
    float start{},length{},apex{};
};
struct Clip {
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
                       Weather weather=Weather::dry,DrivingAids aids={});
    static void importLegacy(const Track&,const std::filesystem::path&,RecordBook&);
    void flush();
    ~TimeTrial();
    TimeTrial(const TimeTrial&)=delete;
    TimeTrial& operator=(const TimeTrial&)=delete;
    void start(float distance);
    void recover(float distance);
    void advance(float distance,const Pose& before,const Pose& after);
    void advance(const Vehicle& car) { advance(car.contact().road.distance,car.previous(),car.state()); }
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
