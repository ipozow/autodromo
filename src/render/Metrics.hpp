#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>
#include <span>

namespace autodromo {
struct Pose;
using Clock=std::chrono::steady_clock;
inline double milliseconds(Clock::time_point from,Clock::time_point to=Clock::now()) {
    return std::chrono::duration<double,std::milli>(to-from).count();
}
double uptime();
struct FrameRelease {
    double scheduled{},woke{};
};
struct Sample {
    std::uint64_t id{};
    double frameMs{}, cpuMs{}, physicsMs{}, physicsThreadMs{}, gpuMs{-1}, footprintMiB{};
    unsigned width{},height{},outputWidth{},outputHeight{};
    unsigned draws{},triangles{},mainTriangles{},thermal{},visibleBatches{},stepCount{};
    unsigned worldDraws{},rearBatches{},insetBatches{},wireBatches{};
    bool metalFX{};
    double presentTime{-1},presentMs{-1};
    double targetTime{},slotWaitMs{},gpuMiB{};
    // Host submit -> GPU start -> GPU end -> completion handler -> waiter.
    // Exported only when draining after each frame, never as display FPS.
    double prepareMs{},recordMs{},commitMs{},threadMs{},queuedMs{},notifyMs{},resumeMs{};
    bool timeline{};
    double gpuEnd{};
    float simTime{},station{},offset{},kmh{},rpm{},steer{},throttle{},brake{},slip{};
    int gear{};
    unsigned camera{},msaa{};
    bool motion{},bloom{};
    bool paused{};
    float longG{},latG{},slipRearLeft{},slipRearRight{};
    double callbackTime{};
    std::array<float,4> wheelLoad{}, wheelTravel{};
    float heave{},pitch{},roll{};
    unsigned circuit{},phase{},lap{},sector{},corner{},ghostMode{};
    float length{},halfWidth{},roadHeight{},roadPitch{},roadRoll{},ghostStation{};
    double elapsed{},lastLap{},bestLap{},reference{},delta{},cornerTime{},cornerDelta{};
    std::array<double,3> sectors{};
    bool hasGhost{},ghostDraw{},ghostMirror{},wrongWay{};
    unsigned spectators{},crowdTriangles{};
    unsigned racePhase{},racePosition{},raceLaps{},difficulty{},rivalsMain{},rivalsRear{},rivalsShadow{},rivalTriangles{};
    unsigned car{},rivalsReflected{};
    unsigned weather{},aids{},interventions{};
    std::array<float,5> damage{};
    std::array<float,4> tireDamage{};
    float battery{},powerKW{},yawRate{},sideslip{},impact{};
    bool retired{};
    bool mixedGrid{},fullGrid{};
    unsigned reviewTurn{};
    bool sheet{},completed{},still{};
    double reviewTime{},reviewDelta{};
    unsigned insetTurn{},light{},latency{};
    double insetTime{};
    bool insetGhost{};
    std::uint64_t frequency{};
    std::array<double,9> stages{};
    std::array<float,4> tireC{},brakeC{},deflation{},pickup{};
    std::array<float,4> wear{},kPa{},friction{},swept{};
    float range{},energyPerLap{},goalMetres{},forecastFilm{};
    unsigned compound{},pitCompound{},incidents{};
    bool depleted{};
    float fuel{},flow{},clutch{},grime{},rain{},waterFilm{},cloudCover{};
    bool tumbling{},dynamic{},yellow{},localYellow{},pitRequest{},pitService{};
    unsigned grid{},stops{};
    double qualifying{},pitLeft{},sporting{};
    float peakDeltaV{};
    unsigned mirrorViews{};
    double raceCrossing{},penalty{};
    unsigned trackCuts{};
    bool classificationPending{};
    void setWheelState(const Pose&);
};
struct Cadence {
    static constexpr unsigned window=120;
    std::array<float,window> intervals{};
    static constexpr float budget=1000.f/60;
    unsigned n{},cursor{},overBudget{};
    float fps{},p95{},p99{},lastMs{},worstMs{};
    void add(double ms);
};
struct Metrics {
    Cadence submitted;
    Sample latest;
    std::vector<Sample> log;
    std::size_t limit{};
    void record(std::size_t entries);
    void push(Sample sample);
    void writeCSV(const char* path,std::span<const double> serial={},
                  std::span<const FrameRelease> paced={}) const;
    void summary(unsigned warmup) const;
};
const char* thermalName(unsigned state);
double memoryMiB();
}
