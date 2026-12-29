#pragma once
#include "LapRun.hpp"
#include "SteeringInput.hpp"
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <cstdint>

namespace autodromo {
struct Snapshot {
    Pose pose;
    double elapsed{};
    double physicsMs{};
    unsigned steps{};
    std::uint64_t ticks{};
    double discarded{};
    TrialView trial{};
    TrailSnapshot trail;
    RaceView race{};
    bool retired{};
    RubberSnapshot rubber;
};

// The render thread receives immutable snapshots while the physics thread steps the field.
class Simulation {
public:
    Simulation(const Track& track,bool scripted,float startDistance,bool paused=false,
               bool timed=true,std::filesystem::path records={},
               unsigned lap=0,double at=0,bool follow=false,Car model=Car::bruma,DriverID driver=0,
               SessionConfig config={},std::shared_ptr<DrivingKeyboard> keyboard={},
               const SharedLap* opponent=nullptr);
    ~Simulation();
    Simulation(const Simulation&)=delete;
    Simulation& operator=(const Simulation&)=delete;
    void controls(Controls state,bool paused,bool reset=false,GhostMode mode=defaultGhost);
    void flushRecords();
    double tapeDuration();
    void jump(Playback&,bool next);
    bool broadcast(const Track& track,const Playback&,VideoFrame&);
    Snapshot read(bool completed=false,RivalTrails* traffic=nullptr);
    std::optional<DrillPlan> rehearse(bool completed,unsigned turn);
    std::optional<TurnReplay> review(bool completed,unsigned turn,double position,bool telemetry=false);
private:
    using Timer=std::chrono::steady_clock;
    void run();
    void retryAward(std::unique_lock<std::mutex>&);
    std::mutex mutex_;
    std::condition_variable cv_;
    LapRun session_;
    double leadIn_{};
    TrialView before_{},after_{};
    RaceView raceBefore_{},raceAfter_{};
    TrailSnapshot trail_;
    RivalTrails traffic_;
    RubberSnapshot rubber_;
    GhostMode mode_{defaultGhost};
    Controls controls_{};
    std::shared_ptr<DrivingKeyboard> keyboard_;
    bool clearSteering_{};
    Pose previous_,current_;
    bool scripted_, stop_{},paused_{},reset_{},stepping_{},retired_{},awardRequested_{};
    Timer::time_point boundary_;
    std::uint64_t ticks_{};
    double work_{},discarded_{};
    unsigned steps_{};
    std::thread worker_;
};
}
