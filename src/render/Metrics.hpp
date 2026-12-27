#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

namespace autodromo {
struct Pose;
using Clock=std::chrono::steady_clock;
inline double milliseconds(Clock::time_point from,Clock::time_point to=Clock::now()) {
    return std::chrono::duration<double,std::milli>(to-from).count();
}
struct Sample {
    std::uint64_t id{};
    double frameMs{}, cpuMs{}, physicsMs{}, gpuMs{-1}, footprintMiB{};
    unsigned width{},height{},outputWidth{},outputHeight{};
    unsigned draws{},triangles{},mainTriangles{},thermal{},visibleBatches{},stepCount{};
    unsigned worldDraws{},rearBatches{},insetBatches{},wireBatches{};
    bool metalFX{};
    double presentTime{-1},presentMs{-1};
    double targetTime{},slotWaitMs{},gpuMiB{};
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
    unsigned n{},cursor{};
    float fps{},p95{},p99{},lastMs{};
    void add(double ms);
};
struct Metrics {
    Cadence submitted;
    Sample latest;
    std::vector<Sample> log;
    std::size_t limit{};
    void record(std::size_t entries);
    void push(Sample sample);
    void writeCSV(const char* path) const;
    void summary(unsigned warmup) const;
};
const char* thermalName(unsigned state);
double memoryMiB();
}
