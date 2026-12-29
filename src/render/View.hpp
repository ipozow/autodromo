#pragma once
#include "Frame.h"
#include "Photography.hpp"
#include "TyreGround.hpp"
#include "iphone/Wheel.hpp"
#include "Metrics.hpp"
#include "sim/TimeTrial.hpp"
#include "sim/Race.hpp"
#include "sim/Radio.hpp"
#include "sim/Rubber.hpp"
#include "sim/Broadcast.hpp"
#include "world/Atmosphere.hpp"
#include <optional>

namespace autodromo {
inline constexpr float reviewLeft=321,reviewRight=257,reviewBottom=110;
inline float hudScale(unsigned w,unsigned h) {
    return std::max(.35f,std::min(w/1050.f,h/690.f));
}
enum class Camera { chase, cabin, quarter, nose, front, trackside };
struct GarageView;
struct MovieEdit;
struct DuelView {
    std::string rival,error,invitation;
    bool active{},joined{},leaving{},finished{},delayed{},forfeit{},opponentLeft{},hasReplay{},eligible{},friendly{};
    int outcome{},conduct{};
    unsigned rating{75},skill{1200},opponentSkill{};
    int change{};
    float ping{};
    bool dialog() const {return active && (leaving || finished || !error.empty());}
};
struct Request {
    const GarageView* garage{}; // borrowed for one synchronous draw only
    bool inspecting{};
    float inspectionAngle{},ceremony{};
    static constexpr float ceremonyLength=10.8f;
    bool podium() const {return ceremony>0;}
    bool onPodium() const {
        if(!race.complete() || duel.active || retired || race.participants<3 ||
           race.position<1 || race.position>3 || race.order[race.position-1]!=0) return false;
        unsigned mask=0;
        for(unsigned place=0;place<3;++place) {
            unsigned id=race.order[place];
            if(id>=fieldSize || (mask&(1u<<id)) || race.entries[id].retired) return false;
            mask|=1u<<id;
        }
        return true;
    }
    bool service() const {
        return !podium() && race.entries[0].inPit && !garage && !inspecting && !clip.turn && (!tv.active || !tv.subject);
    }
    phone::DrivingLayout mobileControls() const {
        bool paddles=!duel.active && !spec(car).electric() && session.setup.transmission!=Transmission::automatic;
        bool pit=!duel.active && (race.qualifying() ||
            (race.phase==RacePhase::racing && session.weekend.strategy));
        return {paddles,paddles && session.setup.transmission==Transmission::clutch,pit,service()};
    }
    bool showroom() const {return garage || inspecting || service() || podium();}
    Pose pose;
    Car car{Car::bruma};
    std::array<char,RecordBook::nameLimit*2+1> driver{};
    phone::State touch{};
    TrialView trial{};
    RadioNote radio{};
    bool teamRadio{true},showRadio{};
    Clip clip{};
    Broadcast tv{};
    const MovieEdit* edit{}; // synchronous control overlay, never encoded
    bool program{}; // broadcast graphics without replay controls
    Photo photo{};
    DrillView lesson{};
    TrailSnapshot trail;
    RubberSnapshot rubber;
    const RivalTrails* traffic{}; // borrowed until the synchronous draw encodes the contacts
    V3 observer{};
    unsigned selectedTurn{};
    Circuit selected{Circuit::panorama};
    Light selectedLight{Light::day};
    SessionConfig session{};
    RaceView race{};
    DuelView duel{};
    bool retired{}; // terminal damage outside a race
    bool finished() const {return retired || race.complete();}
    bool sheet{};
    GhostMode ghostMode{defaultGhost};
    Camera camera{Camera::chase};
    // Keep the selected cockpit for restart, but leave it for the whole
    // rollover. Mirrors, rain on glass and occluded audio follow the lens.
    Camera activeCamera() const {
        return pose.tumble.active && !showroom() && camera!=Camera::trackside?Camera::chase:camera;
    }
    unsigned width{},height{};
    float time{}, scale{1};
    double intervalMs{},physicsMs{},physicsThreadMs{},targetPresentation{},callbackTime{};
    unsigned steps{},latency{};
    std::optional<Cadence> displayed;
    bool hud{true}, details{}, paused{}, muted{}, useFX{true}, hints{true}, audioUnavailable{},motion{true},bloom{true},contacts{true};
    unsigned targetHz{60};
    bool adaptive{},preferMSL{},showScale{},fullGrid{};
    float weatherTime() const {return race.active() && session.changing()?race.weatherTime:time;}
    Climate climate() const {return garage?Climate{}:session.climate(weatherTime());}
    bool dayCycle() const {return !showroom() && (selectedLight==Light::cycle || session.changing());}
    bool performance{true},profileGPU{},autoReplay{true},padHints{},frustumOnly{};
};
inline V2 incidentSpray(const Request& view) {
    if(view.activeCamera()!=Camera::cabin || view.showroom() || view.climate().film==0 ||
       view.race.phase!=RacePhase::racing || view.race.pending()) return {};
    return view.race.spray.rate;
}
Request tvView(const Request& live,const VideoFrame& recording);
Request turnView(const Request& live,const TurnReplay& replay,const Track& track,Camera camera,bool still);
unsigned wheelWarning(const Pose& pose,int corner);
FrameData makeFrame(const Request& req,const Atmosphere& atmosphere,V3 probe,unsigned internalW,unsigned internalH,
                    const Track& track,int segment=-1);
// The nominal reflection resolution also fixes competitor mesh selection.
// Surface density in the mirrors is independent of the main 3D scale.
inline unsigned mirrorEighths(unsigned width,unsigned height) {
    return std::clamp(unsigned(std::lround(std::min(width/305.f,height/180.f))),4u,8u);
}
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
void paintCar(FrameData&,const Pose&,unsigned id,Livery paint={},bool showroom=false,unsigned sponsor=0);
void placeRival(FrameData& out,const FrameData& camera,const Pose&,unsigned id,Car car,WheelGround road={});
inline float rearOverlay(const Request& req) {
    const auto& t=req.trial;
    if(!req.hud || req.paused || req.tv.active || req.pose.tumble.active ||
       req.camera==Camera::cabin || req.camera==Camera::front) return 0;
    if(req.race.active()) {
        if(req.race.qualifying() || req.race.entries[0].inPit || req.race.seconds<1.15 || req.race.wrongWay || req.race.complete()) return 0;
        float closest=1000;
        V2 forward=direction(req.pose.heading);
        for(unsigned i=0;i<rivals;++i) {
            if(!req.race.onTrack(i+1)) continue;
            const auto& car=req.race.opponents[i];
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
