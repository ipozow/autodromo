#pragma once
#include "Frame.h"
#include "TyreGround.hpp"
#include "iphone/Wheel.hpp"
#include "Metrics.hpp"
#include "sim/TimeTrial.hpp"
#include "sim/Race.hpp"
#include "world/Atmosphere.hpp"
#include <optional>

namespace autodromo {
inline constexpr float reviewLeft=321,reviewRight=257,reviewBottom=110;
inline float hudScale(unsigned w,unsigned h) {
    return std::max(.35f,std::min(w/1050.f,h/690.f));
}
enum class Camera { chase, cabin, quarter, nose, front, trackside };
struct GarageView;
struct Request {
    const GarageView* garage{}; // borrowed for one synchronous draw only
    bool inspecting{};
    float inspectionAngle{};
    bool showroom() const {return garage || inspecting;}
    Pose pose;
    Car car{Car::bruma};
    std::array<char,RecordBook::nameLimit*2+1> driver{};
    phone::State touch{};
    TrialView trial{};
    Clip clip{};
    TrailSnapshot trail;
    const RivalTrails* traffic{}; // borrowed until the synchronous draw encodes the contacts
    V3 observer{};
    unsigned selectedTurn{};
    Circuit selected{Circuit::panorama};
    Light selectedLight{Light::day};
    SessionConfig session{};
    RaceView race{};
    bool retired{}; // terminal damage outside a race
    bool finished() const {return retired || race.complete();}
    bool sheet{};
    GhostMode ghostMode{defaultGhost};
    Camera camera{Camera::chase};
    unsigned width{},height{};
    float time{}, scale{1};
    double intervalMs{},physicsMs{},targetPresentation{},callbackTime{};
    unsigned steps{},latency{};
    std::optional<Cadence> displayed;
    bool hud{true}, details{}, paused{}, muted{}, useFX{true}, hints{true}, audioUnavailable{},motion{true},bloom{true};
    bool preferMSL{},showScale{},fullGrid{};
    bool performance{true},profileGPU{},autoReplay{true},padHints{},frustumOnly{};
};
inline V2 incidentSpray(const Request& view) {
    if(view.camera!=Camera::cabin || view.showroom() || view.session.weather==Weather::dry ||
       view.race.phase!=RacePhase::racing || view.race.pending()) return {};
    return view.race.spray.rate;
}
Request turnView(const Request& live,const TurnReplay& replay,const Track& track,Camera camera,bool still);
unsigned wheelWarning(const Pose& pose,int corner);
FrameData makeFrame(const Request& req,const Atmosphere& atmosphere,V3 probe,unsigned internalW,unsigned internalH,
                    const Track& track,int segment=-1);
inline constexpr unsigned mirrorWidth=896,mirrorHeight=256,cornerWidth=512,cornerHeight=256;
inline constexpr unsigned doorWidth=416,doorHeight=160;
inline bool showCorner(const Request& req) {
    return req.autoReplay && req.hud && !req.paused && !req.details && req.camera!=Camera::front &&
           req.trial.inset.has_value() && !req.trial.wrongWay && req.trial.mode!=GhostMode::hidden;
}
Request cornerView(const Request& req,const Track& track);
FrameData mirrorFrame(const FrameData& main);
// Wing mirrors use different sightlines and origins. Skip the pass for a
// housing outside the cabin frustum, including at narrow aspect ratios.
std::optional<FrameData> doorMirror(const FrameData& main,bool left);
void placeRival(FrameData& out,const FrameData& camera,const Pose&,unsigned id,Car car,WheelGround road={});
inline float rearOverlay(const Request& req) {
    const auto& t=req.trial;
    if(!req.hud || req.paused ||
       req.camera==Camera::cabin || req.camera==Camera::front) return 0;
    if(req.race.active()) {
        if(req.race.seconds<1.15 || req.race.wrongWay || req.race.complete()) return 0;
        float closest=1000;
        V2 forward=direction(req.pose.heading);
        for(const auto& car:req.race.opponents) {
            V2 delta=req.pose.position-car.position;
            float back=simd_dot(delta,forward);
            if(back>2 && std::abs(simd_dot(delta,rightOf(forward)))<4+back*.83f)
                closest=std::min(closest,back);
        }
        return std::min(saturate((115-closest)*.05f),saturate((float(req.race.seconds)-1.15f)*4));
    }
    if(!t.hasGhost || t.wrongWay) return 0;
    float gap=t.distance-t.ghostDistance;
    return saturate((gap-3.f)*.27f)*saturate((210.f-gap)*.028f);
}
std::optional<GhostData> ghostFrame(const FrameData& main,const Pose& ghost,bool reviewing=false,WheelGround road={});
}
