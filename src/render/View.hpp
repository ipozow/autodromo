#pragma once
#include "Frame.h"
#include "Metrics.hpp"
#include "sim/TimeTrial.hpp"
#include "world/Atmosphere.hpp"
#include <optional>

namespace autodromo {
inline constexpr float reviewLeft=321,reviewRight=257,reviewBottom=110;
inline float hudScale(unsigned w,unsigned h) {
    return std::max(.35f,std::min(w/1050.f,h/690.f));
}
enum class Camera { chase, cabin, quarter, nose, front, trackside };
struct Request {
    Pose pose;
    TrialView trial{};
    Clip clip{};
    TrailSnapshot trail;
    V3 observer{};
    unsigned selectedTurn{};
    Circuit selected{Circuit::panorama};
    Light selectedLight{Light::day};
    bool timed{true},sheet{};
    GhostMode ghostMode{GhostMode::previous};
    Camera camera{Camera::chase};
    unsigned width{},height{};
    float time{}, scale{1};
    double intervalMs{},physicsMs{},targetPresentation{},callbackTime{};
    unsigned steps{},latency{};
    std::optional<Cadence> displayed;
    bool hud{true}, details{}, paused{}, muted{}, useFX{true}, hints{true}, audioUnavailable{},motion{true},bloom{true};
    bool preferMSL{},showScale{};
    bool performance{true},profileGPU{},autoReplay{true},padHints{};
};
Request turnView(const Request& live,const TurnReplay& replay,const Track& track,Camera camera,bool still);
FrameData makeFrame(const Request& req,const Atmosphere& atmosphere,V3 probe,unsigned internalW,unsigned internalH,
                    const Track& track,int segment=-1);
inline constexpr unsigned mirrorWidth=896,mirrorHeight=256,cornerWidth=512,cornerHeight=256;
inline bool showCorner(const Request& req) {
    return req.autoReplay && req.hud && !req.paused && !req.details && req.camera!=Camera::front &&
           req.trial.inset.has_value() && !req.trial.wrongWay && req.trial.mode!=GhostMode::hidden;
}
Request cornerView(const Request& req,const Track& track);
FrameData mirrorFrame(const FrameData& main);
inline float rearOverlay(const Request& req) {
    const auto& t=req.trial;
    if(!req.hud || req.paused || !t.hasGhost || t.wrongWay ||
       req.camera==Camera::cabin || req.camera==Camera::front) return 0;
    float gap=t.distance-t.ghostDistance;
    return saturate((gap-3.f)*.27f)*saturate((210.f-gap)*.028f);
}
std::optional<GhostData> ghostFrame(const FrameData& main,const Pose& ghost,bool reviewing=false);
}
