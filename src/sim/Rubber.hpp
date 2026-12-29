#pragma once
#include "TireTrail.hpp"
#include <memory>
#include <vector>

namespace autodromo {
// Lasting rubber and short-lived spray are different signals. A wheel
// displacing standing water must not paint a black line around a lap.
// Group nearby strokes so a lap of deposits can be culled in metres.
struct RubberMap {
    using Strip=TireTrail::Segment;
    static constexpr unsigned blockSize=96,capacity=256,visible=4096;
    struct Block {
        V2 origin{};
        unsigned count{};
        std::array<Strip,blockSize> line;
    };
    std::vector<std::shared_ptr<const Block>> blocks;
    unsigned encode(std::span<Strip> out,V2 eye,float seconds) const {
        unsigned n=0;
        for(auto it=blocks.rbegin();it!=blocks.rend();++it) {
            const auto& b=**it;
            if(simd_distance_squared(b.origin,eye)>square(235.f)) continue;
            for(unsigned j=b.count;j>0;--j) {
                if(n>=out.size()) return n;
                auto strip=b.line[j-1];
                float age=seconds-strip.stamp.x;
                if(age<1.12f || simd_distance_squared(strip.a.xz,eye)>square(180.f)) continue;
                // The original wake draws the fresh skid until two seconds.
                strip.stamp.x=saturate((age-1.12f)*1.22f);
                out[n++]=strip;
            }
        }
        return n;
    }
};
using RubberSnapshot=std::shared_ptr<const RubberMap>;
class RubberHistory {
    using Block=RubberMap::Block;
    struct Stroke {
        std::array<V4,4> last{};
        std::shared_ptr<Block> active;
    };
    std::array<Stroke,6> strokes_{};
    std::vector<std::shared_ptr<const Block>> sealed_;
    RubberSnapshot published_;
    bool dirty_{};
    void add(Stroke& s,RubberMap::Strip segment) {
        auto& b=s.active;
        if(b && (b->count==RubberMap::blockSize || simd_distance_squared(b->origin,segment.a.xz)>square(55.f))) {
            if(sealed_.size()==RubberMap::capacity) sealed_.erase(sealed_.begin());
            sealed_.push_back(std::move(b));
        }
        if(!b) {
            b=std::make_shared<Block>();
            b->origin=segment.a.xz;
        } else if(b.use_count()>1) {
            // The renderer may still be reading this one partially filled
            // block. Sealed blocks are always immutable.
            b=std::make_shared<Block>(*b);
        }
        b->line[b->count++]=segment;
        dirty_=true;
    }
public:
    void interrupt(unsigned id) {strokes_.at(id).last={};}
    void trace(unsigned id,const Track& track,int hint,const Pose& p,float film,float time) {
        auto& s=strokes_.at(id);
        if(film>.68f || p.tumble.active || p.groundSpeed()<2.5f) return interrupt(id);
        V2 axis=direction(p.heading);
        for(unsigned i=0;i<4;++i) {
            const auto& w=p.wheels[i];
            V4 a=s.last[i];
            s.last[i]={};
            if(w.load<230.f || (w.surface!=Surface::asphalt && w.surface!=Surface::runoff)) continue;
            float rubber=TireTrail::signal(p,w)*(1.f-1.38f*film);
            if(rubber<.045f) continue;
            auto arm=Vehicle::wheelOffset(i);
            V2 xy=p.position+axis*arm.y+rightOf(axis)*arm.x;
            auto c=track.project(xy,hint);
            float height=c.height()+Track::elevation(c.offset,c.road.width);
            V4 b=vec4(xz(xy,height+.012f),rubber);
            s.last[i]=b;
            if(a.w<=0) continue;
            float distance=simd_distance(xyz(a),xyz(b));
            if(distance<.018f || distance>3.5f) continue;
            float seed=TireTrail::phase(a.x*1.24f+a.z*.81f+i*.76f);
            add(s,{a,b,{time,seed,i<2?.203f:.249f,distance*TireTrail::hz}});
        }
    }
    RubberSnapshot snapshot() {
        if(dirty_) {
            auto data=std::make_shared<RubberMap>();
            data->blocks.reserve(sealed_.size()+strokes_.size());
            data->blocks.assign(sealed_.begin(),sealed_.end());
            for(const auto& s:strokes_) if(s.active) data->blocks.push_back(s.active);
            published_=std::move(data);
            dirty_=false;
        }
        return published_;
    }
};
}
