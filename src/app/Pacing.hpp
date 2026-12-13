#pragma once
#include "render/View.hpp"

namespace autodromo {
// Start with low latency. If actual presentations consistently miss the
// requested cadence, give the GPU an extra interval. Keep that decision
// until the render/display sizes change, to avoid hunting between settings.
class Pacing {
    unsigned width_{},height_{},frames_{},preference_{1};
    float scale_{};
    bool preferMSL_{};
public:
    unsigned after(const Request& view) {
        if(width_!=view.width || height_!=view.height || scale_!=view.scale || preferMSL_!=view.preferMSL) {
            preferMSL_=view.preferMSL;
            width_=view.width;
            height_=view.height;
            scale_=view.scale;
            frames_=0;
            preference_=1;
        }
        if(view.paused || !view.displayed || view.intervalMs>90) {
            frames_=0;
            return preference_;
        }
        if(preference_==2) return 2;
        if(frames_<Cadence::window) ++frames_;
        const auto& m=*view.displayed;
        if(frames_==Cadence::window && m.n==Cadence::window && m.fps<57.5f) {
            auto late=std::count_if(m.intervals.begin(),m.intervals.end(),[](float t){return t>20.f;});
            if(late>=12) preference_=2;
        }
        return preference_;
    }
};
}
