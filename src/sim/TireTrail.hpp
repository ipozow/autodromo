#pragma once
#include "Vehicle.hpp"
#include "RoadFilm.h"
#include <optional>
#include <span>

namespace autodromo {
// The same trail is used by live driving and a seek into a replay. No GPU
// history, random state, clock or frame-rate dependent emitters.
class TireTrail {
public:
    static constexpr int hz=40, frames=80, maxSegments=(frames-1)*4;
    struct Segment {
        V4 a,b;     // xyz at contact, w > 0 rubber, w < 0 loose material
        V4 stamp;   // age seconds, deterministic seed, wheel width, speed
    };
    static_assert(sizeof(Segment)==48);
    struct Mark {std::array<V4,4> contact{};bool active{};};
    Mark latest() const {return size_?marks_[(head_+frames-1)%frames]:Mark{};}
    void restore(const Mark& frame) {
        if(size_==frames) active_-=marks_[head_].active;
        marks_[head_]=frame;
        active_+=frame.active;
        size_=std::min(size_+1,frames);
        head_=(head_+1)%frames;
    }
    static float signal(const Pose& p,const Wheel& w) {
        float speed=p.groundSpeed();
        float motion=saturate((speed-2.4f)/11.f);
        float load=saturate(w.load/3200);
        if(w.surface==Surface::gravel) return -motion*load;
        if(w.surface==Surface::grass) return -.33f*motion*load;
        float rubber=w.surface==Surface::kerb?0.f:saturate((w.slip-.68f)/.29f);
        // Keep the existing skid ribbon when the tyre is sliding. A rolling
        // tyre releases a short, weaker plume on leaving the loose surface.
        return motion*load*(rubber>0?rubber:-.20f*w.pickup);
    }
    bool active() const {return active_!=0;}
    void clear() {head_=size_=active_=0;}
    void push(const Pose& p,const Track& track,int hint,Weather weather=Weather::dry) {
        push(p,track,hint,wetness(weather));
    }
    void push(const Pose& p,const Track& track,int hint,float film) {
        auto& mark=marks_[head_];
        if(size_==frames) active_-=mark.active;
        bool any=false;
        for(int i=0;i<4;++i) {
            auto& point=mark.contact[i];
            point=V4{};
            float value=signal(p,p.wheels[i]);
            if(film>0 && i>=2) {
                // A wet rear tyre continuously displaces water even when
                // rolling without slip. The plume uses the same world path
                // and per-wheel load as dust, never a screen-space anchor.
                float mist=film*saturate((p.groundSpeed()-4.f)/28.f)*saturate(p.wheels[i].load/2800.f);
                value=std::max(mist,std::abs(value));
            }
            if(std::abs(value)<.018f) continue;
            auto d=Vehicle::wheelOffset(i);
            auto forward=direction(p.heading);
            auto xy=p.position+forward*d.y+rightOf(forward)*d.x;
            if(film>0 && i>=2) {
                float cleared=p.wheels[i].swept;
                float water=ponding(xy,film)*roadFilm::standing(cleared);
                value=std::min(1.f,value*(.73f+.49f*water)*roadFilm::ejected(cleared));
            }
            auto hit=track.project(xy,hint);
            float height=hit.height()+Track::elevation(hit.offset,hit.road.width);
            point=vec4(xz(xy,height+.014f),value);
            any=true;
        }
        mark.active=any;
        active_+=any;
        size_=std::min(size_+1,frames);
        head_=(head_+1)%frames;
    }
    std::optional<TireTrail> snapshot(float fraction) const {
        if(!active_) return {};
        auto result=*this;
        result.remainder_=saturate(fraction);
        return result;
    }
    // Inspect recent wet rear contacts in place, without copying or
    // expanding the two-second ring into the GPU's segment format.
    void rearSpray(int intervals,auto&& visit) const {
        if(!active_) return;
        int count=std::min(intervals,size_-1);
        for(int i=0;i<count;++i) {
            auto& a=marks_[(head_+frames-2-i)%frames];
            auto& b=marks_[(head_+frames-1-i)%frames];
            if(!a.active || !b.active) continue;
            for(unsigned wheel:{2,3}) {
                auto start=a.contact[wheel],end=b.contact[wheel];
                if(start.w>0 && end.w>0)
                    visit(xyz(start),xyz(end),.5f*(start.w+end.w),(i+.5f)/hz);
            }
        }
    }
    // Deterministic phase of a 3.87 m pattern. A single-precision reciprocal
    // can cross a half-period near a long straight. Divide the two exact
    // float operands in double, round ties to even, then subtract once.
    static float phase(float metres) {
        constexpr float period=3.87f;
        if(std::abs(metres)>32768.f) return std::remainder(metres,period);
        float cycles=float(__builtin_roundeven(double(metres)/double(period)));
        float rest=std::fma(-cycles,period,metres);
        return rest==0?std::copysign(0.f,metres):rest;
    }
    unsigned encode(std::span<Segment> output) const {
        unsigned count=0;
        for(int i=size_-1;i>=1;--i) {
            const auto& a=marks_[(head_-i-1+frames)%frames];
            const auto& b=marks_[(head_-i+frames)%frames];
            if(!a.active || !b.active) continue;
            for(int j=0;j<4;++j) {
                auto first=a.contact[j],next=b.contact[j];
                if(first.w*next.w<=0) continue;
                float length=simd_distance(xyz(first),xyz(next));
                if(length<.008f || length>3.5f || count>=output.size()) continue;
                float seed=phase(first.x*1.24f+first.z*.81f+j*.76f);
                output[count++]={first,next,V4{(i-1+remainder_)/hz,seed,j<2?.203f:.249f,length*hz}};
            }
        }
        return count;
    }
private:
    std::array<Mark,frames> marks_{};
    int head_{},size_{},active_{};
    float remainder_{};
};
using TrailSnapshot=std::optional<TireTrail>;
}
