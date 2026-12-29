#pragma once
#include "render/View.hpp"

namespace autodromo {
// The refresh rate is quantised to equal display intervals. At 100 Hz
// requesting precisely 60 can select a 50 Hz submultiple on macOS.
constexpr unsigned displayTarget(unsigned hz) {
    if(hz<60 || hz>480) return 60;
    return (hz+hz/60-1)/(hz/60);
}
// At 90+ Hz an additional presentation interval costs at most 11.12 ms
// and absorbs a short GPU spike without dropping a refresh. On standard
// screens retain the lower-latency setting unless actual frames fall behind.
constexpr unsigned defaultLatency(const Request& view) {
    return view.adaptive && view.targetHz>=90?2:1;
}
// At 60 Hz a six-car race needs about 4.7 ms in reserve for a delayed
// CPU wake or dispatch. Time trials keep the tighter low-latency setting.
// This is a presentation decision. The rendering budget stays at 16.67 ms.
inline bool protectGrid(const Request& view) {
    return view.adaptive && view.targetHz<90 && !view.touch.screen &&
           view.session.racing() && !view.duel.active;
}
// Start with low latency on standard screens. If actual presentations
// approach the deadline, give the GPU an extra interval. Keep that
// decision until the session or display changes to avoid oscillation.
class Pacing {
    unsigned width_{},height_{},rate_{},frames_{},preference_{1};
    float scale_{};
    bool preferMSL_{},adaptive_{};
    unsigned narrow_{},sampled_{};
    std::uint64_t last_{};
public:
    unsigned after(const Request& view,const Sample* finished=nullptr) {
        if(width_!=view.width || height_!=view.height || rate_!=view.targetHz ||
           (!view.adaptive && scale_!=view.scale) || adaptive_!=view.adaptive || preferMSL_!=view.preferMSL) {
            adaptive_=view.adaptive;
            narrow_=sampled_=0;
            last_=0;
            rate_=view.targetHz;
            preferMSL_=view.preferMSL;
            width_=view.width;
            height_=view.height;
            scale_=view.scale;
            frames_=0;
            preference_=1;
        }
        if(defaultLatency(view)==2) return 2;
        if(view.paused || !view.displayed || view.intervalMs>90) {
            frames_=narrow_=sampled_=0;
            return preference_;
        }
        if(preference_==2) return 2;
        // Real presented draws have an absolute target in the same
        // monotonic timebase as GPU end. Three narrow finishes in 24
        // submissions justify an extra display interval before a visible
        // stutter appears. Ignore stale results from resizing or pausing.
        if(view.adaptive && finished && finished->id>last_ && finished->timeline &&
           !finished->paused && finished->latency==1 && finished->targetTime>0 &&
           finished->gpuEnd>finished->callbackTime && finished->callbackTime>0 &&
           finished->outputWidth==width_ && finished->outputHeight==height_) {
            last_=finished->id;
            double margin=finished->targetTime-finished->gpuEnd;
            double reserve=protectGrid(view)?.28:.16;
            if(margin<reserve/std::max(60u,rate_) && ++narrow_>=3) {
                preference_=2;
                return 2;
            }
            if(++sampled_==24) sampled_=narrow_=0;
        }
        if(frames_<Cadence::window) ++frames_;
        const auto& m=*view.displayed;
        if(frames_==Cadence::window && m.n==Cadence::window && m.fps<view.targetHz*.958f) {
            auto late=std::count_if(m.intervals.begin(),m.intervals.end(),[&](float t){return t>1200.f/view.targetHz;});
            if(late>=12) preference_=2;
        }
        return preference_;
    }
};

// Use completed GPU work rather than callback spacing as the primary
// signal. Missed display deadlines matter only when the GPU is busy.
// A resize takes three frames to propagate through the ring. Ignore
// results at other extents and discard partial windows on pause.
class AdaptiveScale {
    static constexpr std::array steps{.5f,.58f,.67f,.75f,.82f,.9f,1.f};
    static constexpr unsigned batch=24;
    unsigned width_{},height_{},rate_{},index_{},count_{},slow_{},fast_{},missed_{},near_{};
    bool touch_{};
    std::uint64_t last_{};
    double sum_{},render_{};
    void clear() {sum_=render_=0; count_=slow_=missed_=near_=0;}
public:
    void update(Request& view,const Sample& s) {
        if(!view.adaptive || view.touch.limited) return;
        const bool phone=bool(view.touch.screen);
        const unsigned ceiling=phone?4:steps.size()-1;
        if(width_!=view.width || height_!=view.height || touch_!=phone || rate_!=view.targetHz) {
            rate_=view.targetHz;
            width_=view.width; height_=view.height;
            touch_=phone;
            index_=phone?2:ceiling;
            // Stay below a 5 MP internal target on first use. Work back
            // towards native if measured headroom allows it.
            while(index_ && double(width_)*height_*square(steps[index_])>5000000.) --index_;
            clear(); fast_=0;
        }
        view.scale=steps[index_];
        if(phone) {
            view.bloom=view.motion=index_>=2;
            view.contacts=index_>=3;
        }
        if(view.paused || s.paused || view.intervalMs>100) {clear();fast_=0;return;}
        if(!s.id || s.id<=last_ || !(s.gpuMs>0 && std::isfinite(s.gpuMs))) return;
        last_=s.id;
        if(s.outputWidth!=width_ || s.outputHeight!=height_ ||
           s.width!=std::lround(width_*view.scale) || s.height!=std::lround(height_*view.scale)) return;
        // At one interval of latency, the deadline covers submission
        // and dispatch too. Bound the contribution of a stalled host or
        // a drawable wait. At two intervals that work overlaps the GPU.
        double cost=s.gpuMs;
        // Keep reserving submission time in a race. A deeper display
        // queue is for transient stalls, never a larger rendering budget.
        const bool interactive=s.timeline && (protectGrid(view) ||
            (view.latency?view.latency:defaultLatency(view))==1);
        if(interactive) {
            cost+=std::clamp(s.queuedMs,0.,3.5);
            cost+=std::clamp(s.cpuMs+s.physicsMs-s.commitMs,0.,2.);
        }
        render_+=std::min(s.gpuMs,40.);
        sum_+=std::min(cost,40.);
        const double budget=60./std::max(60u,view.targetHz);
        slow_+=cost>15.6*budget;
        // A low average can hide a repeating group of long frames. At
        // one interval leave 3 ms for a late wake or queue excursion.
        // Never drop quality for a single outlier in an otherwise fast run.
        near_+=interactive && cost>13.62*budget;
        missed_+=view.displayed && view.displayed->lastMs>20*budget;
        if(++count_<batch) return;
        double average=sum_/count_,gpu=render_/count_;
        // A queue delay is not proportional to the number of pixels.
        // Require repeated GPU pressure or missed display intervals for
        // the last cuts. At 1080p the mirrors, geometry and shadows cost
        // almost as much at 50% scale as they do at 82%.
        bool race=protectGrid(view);
        bool canHelp=steps[index_]>.82f || gpu>(race?11.2:10.6)*budget || missed_>=2;
        bool peaks=interactive && (near_>=3 || slow_>=2) && average>9.82*budget &&
                   (canHelp || (!race && slow_>=2));
        bool pressure=slow_>=5 || average>(interactive?13.6:14.7)*budget ||
                      (missed_>=3 && average>12*budget);
        if(peaks || pressure) {
            if(index_) index_-=average>22*budget && index_>=2?2:1;
            fast_=0;
        } else if(index_<ceiling && s.thermal<(phone?1:2) && !missed_) {
            // A few dispatch spikes used to block every climb out of the
            // lowest scales. Probe one step after sustained spare time,
            // then remeasure. Keep the strict test above the 82% step.
            bool recover=race && steps[index_]<.82f && slow_<=2 &&
                         gpu<10.6*budget && average<12.2*budget;
            double estimate=average+gpu*(square(steps[index_+1]/steps[index_])-1.);
            bool clearRun=!near_ && slow_<=1 && estimate<(interactive?12.1:12.8)*budget;
            if(recover || clearRun) {
                if(++fast_>=6) {++index_;fast_=0;}
            } else fast_=0;
        } else fast_=0;
        clear();
        view.scale=steps[index_];
        if(phone) {
            view.bloom=view.motion=index_>=2;
            view.contacts=index_>=3;
        }
    }
};
}
