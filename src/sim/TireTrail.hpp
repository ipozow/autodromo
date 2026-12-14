#pragma once
#include "Vehicle.hpp"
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
    static float signal(const Pose& p,const Wheel& w) {
        float speed=std::hypot(p.speed,p.lateral);
        float motion=saturate((speed-2.4f)/11.f);
        float load=saturate(w.load/3200);
        if(w.surface==Surface::gravel) return -motion*load;
        if(w.surface==Surface::grass) return -.33f*motion*load;
        if(w.surface==Surface::kerb) return 0;
        return motion*load*saturate((w.slip-.68f)/.29f);
    }
    bool active() const {return active_!=0;}
    void clear() {head_=size_=active_=0;}
    void push(const Pose& p,const Track& track,int hint) {
        auto& mark=marks_[head_];
        if(size_==frames) active_-=mark.active;
        bool any=false;
        for(int i=0;i<4;++i) {
            auto& point=mark.contact[i];
            point=V4{};
            float value=signal(p,p.wheels[i]);
            if(std::abs(value)<.018f) continue;
            auto d=Vehicle::wheelOffset(i);
            auto forward=direction(p.heading);
            auto xy=p.position+forward*d.y+rightOf(forward)*d.x;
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
                float seed=std::remainder(first.x*1.24f+first.z*.81f+j*.76f,3.87f);
                output[count++]={first,next,V4{(i-1+remainder_)/hz,seed,j<2?.203f:.249f,length*hz}};
            }
        }
        return count;
    }
private:
    struct Mark {std::array<V4,4> contact{};bool active{};};
    std::array<Mark,frames> marks_{};
    int head_{},size_{},active_{};
    float remainder_{};
};
using TrailSnapshot=std::optional<TireTrail>;
}
