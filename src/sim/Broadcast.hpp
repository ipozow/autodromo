#pragma once
#include "Highlights.hpp"
#include "Trackside.hpp"
#include <deque>

namespace autodromo {
enum class Lens : unsigned { director,trackside,boom,rail,helicopter,reverse };
struct Broadcast {
    bool active{},still{},automatic{};
    Lens lens{};
    unsigned subject{};
    float fov{},speed{1.f};
    V3 eye{},aim{};
    double cursor{},duration{};
    bool incident{};
    float station{};
    unsigned position{};
    Moment moment{};
    unsigned opponent{fieldSize};
    struct Pin {float fraction;Moment type;};
    std::array<Pin,Highlights::limit> pins{};
    unsigned pinCount{};
};
struct VideoFrame {
    Broadcast camera;
    Pose player;
    RaceView field;
    float time{};
    TrailSnapshot tyre;
    RivalTrails traffic;
    Trackside::Arrival source;
};
struct Playback {
    bool active{},still{},wasPaused{};
    double cursor{},duration{};
    unsigned subject{},rate{2};
    Lens lens{};
    static constexpr std::array<float,4> rates{.25f,.5f,1.f,2.f};
    float speed() const {return rates[rate];}
    void camera() {lens=Lens((unsigned(lens)+1)%6);}
    void advance(double dt,int scrub) {
        double step=std::clamp(dt,0.,.09)*(scrub?6.f*scrub:still?0.f:speed());
        cursor=std::clamp(cursor+step,0.,duration);
        if(cursor>=duration && !scrub) still=true;
    }
};
// Preserve the whole race (up to 30 minutes) with more temporal detail
// in the most recent 45 seconds. A non-race practice session only needs
// this rolling window. No images, ghost files or audio are held in RAM.
class RaceTape {
    struct Keyframe {
        Pose player;
        RaceView field;
        std::array<TireTrail::Mark,fieldSize> marks{};
        unsigned tick{};
        const Pose& subject(unsigned id) const {return id?field.opponents[id-1]:player;}
    };
    static constexpr unsigned hz=TireTrail::hz,downsample=4,fine=45*hz,archive=30*60*hz/downsample;
    static_assert(hz==40 && FixedClock::hz%hz==0);
    static constexpr unsigned stride=FixedClock::hz/hz;
    std::deque<Keyframe> recent_,history_;
    Highlights index_;
    struct Blend {
        const Keyframe& a;
        const Keyframe& b;
        float fraction{};
        float frames{};
        Pose sample(unsigned id) const;
        TireTrail::Mark mark(unsigned id) const;
    };
    unsigned start() const {return !history_.empty()?history_.front().tick:recent_.front().tick;}
    Blend at(double seconds) const;
    void commit(bool keepRace);
public:
    void record(const Vehicle& player,const TireTrail& trail,const Race* race,unsigned ticks);
    void duel(const Pose&,const RaceView&,const std::array<TireTrail,2>&,unsigned tick,bool final);
    double duration() const {return recent_.empty()?0.:double(recent_.back().tick-start())/FixedClock::hz;}
    bool jump(Playback&,bool next) const;
    bool read(const Track&,const Playback&,VideoFrame&) const;
};
}
