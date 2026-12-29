#pragma once
#include "Protocol.hpp"

namespace autodromo::online {
// Remote ticks describe a 240 Hz simulation. HTTP replies arrive on a
// separate clock, typically 40 times per second. Keep one shared playback
// cursor for both cars, including their wheel phases and timing gates.
// The renderer can neither extrapolate through a collision nor change results.
class DuelTimeline {
    static constexpr double hz=FixedClock::hz;
    static constexpr unsigned capacity=24;
    std::array<Snapshot,capacity> ring_{};
    unsigned count_{},head_{};
    double origin_{},delay_{.032},cursor_{},lastRead_{},lastArrival_{};
    bool playing_{};
    const Snapshot& at(unsigned i) const {return ring_[(head_+i)%capacity];}
    static Competitor blend(const Competitor& a,const Competitor& b,float f,float duration) {
        if(f>=1) return b;
        // A recovery is discontinuous. Hold the previous pose until the
        // host's recovery tick instead of moving the car through a barrier.
        float limit=.6f+duration*std::max(a.pose.groundSpeed(),b.pose.groundSpeed());
        if(a.complete() || b.penalty>=a.penalty+5 || a.pose.tumble.active!=b.pose.tumble.active ||
           simd_distance(a.pose.position,b.pose.position)>limit) return a;
        Competitor result=a;
        auto& p=result.pose;
        p=interpolate(a.pose,b.pose,f);
        p.rpm=std::lerp(a.pose.rpm,b.pose.rpm,f);
        p.throttle=std::lerp(a.pose.throttle,b.pose.throttle,f);
        p.brake=std::lerp(a.pose.brake,b.pose.brake,f);
        result.metres=std::lerp(a.metres,b.metres,f);
        for(unsigned w=0;w<4;++w) {
            auto& first=a.pose.wheels[w];
            auto& last=b.pose.wheels[w];
            // At speed, one snapshot interval can span several revolutions.
            float travel=(first.speed+last.speed)*.5f*duration;
            p.wheels[w].angle=first.angle+f*(travel+angleDiff(last.angle-first.angle,travel));
        }
        return result;
    }
public:
    void push(const Snapshot& state,double now) {
        if(count_) {
            auto tick=at(count_-1).tick;
            if(state.tick<tick) return;
            if(state.tick==tick) {
                ring_[(head_+count_-1)%capacity]=state;
                return;
            }
            // Never blend across a lengthy outage. A fresh anchor also
            // handles late joins and resuming after the app was suspended.
            if(state.tick-tick>hz*.18 || now-lastArrival_>.30) {
                count_=0;
                playing_=false;
                delay_=.032;
            }
        }
        double observed=now-state.tick/hz;
        if(!count_ || !state.tick || !at(count_-1).tick) {
            origin_=observed;
        } else {
            double dt=(state.tick-at(count_-1).tick)/hz;
            // Estimate the earliest plausible packet arrival. A late packet
            // expands the buffer promptly. Reduce it only as jitter clears.
            origin_=std::min(observed,origin_+dt*.003);
            double coverage=dt+(observed-origin_)+.004;
            delay_=std::clamp(std::max(coverage,delay_-dt*.018),.029,.110);
        }
        lastArrival_=now;
        if(count_==capacity) {head_=(head_+1)%capacity;--count_;}
        ring_[(head_+count_++)%capacity]=state;
    }

    Snapshot read(double now) {
        if(!count_) return {};
        const auto& newest=at(count_-1);
        if(!newest.tick || newest.complete) return newest;
        double target=std::clamp((now-origin_-delay_)*hz,double(at(0).tick),double(newest.tick));
        double dt=std::max(0.,now-lastRead_)*hz;
        if(!playing_ || dt>hz*.18) {
            cursor_=target;
            playing_=cursor_>0;
        } else {
            // Catch up gently. A packet arriving between two reads must
            // never rewind the scene or introduce an abrupt speed change.
            double expected=cursor_+dt;
            cursor_=expected+std::clamp(.22*(target-expected),-dt*.09,dt*.09);
        }
        lastRead_=now;
        cursor_=std::clamp(cursor_,double(at(0).tick),double(newest.tick));
        while(count_>1 && at(1).tick<=cursor_) {
            head_=(head_+1)%capacity;
            --count_;
        }
        if(count_==1) return newest;
        const auto& a=at(0);
        const auto& b=at(1);
        unsigned ticks=b.tick-a.tick;
        float f=float((cursor_-a.tick)/ticks);
        Snapshot out=a;
        out.tick=unsigned(cursor_);
        for(unsigned i=0;i<2;++i) out.drivers[i]=blend(a.drivers[i],b.drivers[i],f,float(ticks/hz));
        return out;
    }
};
}
