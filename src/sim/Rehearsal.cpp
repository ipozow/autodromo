#include "Rehearsal.hpp"
#include "TrackLimits.hpp"
#include <stdexcept>

namespace autodromo {
namespace {
constexpr unsigned stride=FixedClock::hz/TireTrail::hz;
}
CornerPractice::CornerPractice(const Track& track,DrillPlan plan):track_(track),plan_(std::move(plan)) {
    if(!plan_.start || !plan_.turn || !(plan_.entry<plan_.apex && plan_.apex<plan_.exit) ||
       !(plan_.target.duration>0)) throw std::invalid_argument("Tramo sin referencia válida");
    retry();
}
void CornerPractice::retry() {
    auto previous=view_;
    view_={};
    view_.attempt=previous.attempt+1;
    view_.turn=plan_.turn;
    view_.source=plan_.source;
    view_.exercise=plan_.exercise;
    view_.path=plan_.path;
    view_.record=previous.record;
    view_.best=previous.best;
    view_.analysis.reference=plan_.target;
    view_.countdown=float(readyTicks)/FixedClock::hz;
    vehicle_.emplace(*plan_.start);
    trail_.clear();
    last_=furthest_=vehicle_->contact().road.distance;
    ticks_=bad_=pedal_=nextStation_=0;
    trace_={};
    trace_.start=plan_.entry;
    trace_.length=plan_.exit-plan_.entry;
    trace_.apex=plan_.apex;
    apex_=false;
    start_=0;
    sample();
}
TrailSnapshot CornerPractice::wake() const {
    return trail_.snapshot(float(ticks_%stride)/stride);
}
std::optional<DrillPlan::Key> CornerPractice::guide() const {
    if(view_.phase!=DrillPhase::turn || plan_.ghost.empty() || view_.seconds>=plan_.target.duration) return {};
    double frame=view_.seconds*DrillPlan::hz;
    unsigned i=unsigned(frame);
    if(i+1>=plan_.ghost.size()) return {};
    float t=float(frame-i);
    const auto& a=plan_.ghost[i];
    const auto& b=plan_.ghost[i+1];
    return DrillPlan::Key{interpolate(a.pose,b.pose,t),std::lerp(a.station,b.station,t)};
}
void CornerPractice::sample() {
    view_.metres=last_-plan_.entry;
    view_.toApex=plan_.apex-last_;
    view_.remaining=std::max(0.f,plan_.exit-last_);
    view_.brakeIn=plan_.target.brakeBefore>=0?view_.toApex-plan_.target.brakeBefore:-10000.f;
    view_.progress=saturate(view_.metres/(plan_.exit-plan_.entry));
    const auto& trace=plan_.trace;
    float step=view_.progress*float(trace.size()-1);
    unsigned i=std::min(unsigned(step),unsigned(trace.size()-2));
    const auto& a=trace[i];
    const auto& b=trace[i+1];
    view_.targetKmh=std::lerp(a.kmh,b.kmh,step-i);
    view_.targetOffset=std::lerp(a.offset,b.offset,step-i);
    view_.offset=vehicle_->contact().offset;
    if(view_.phase==DrillPhase::turn) view_.gap=view_.seconds-std::lerp(a.seconds,b.seconds,step-i);
}
void CornerPractice::step(Controls input) {
    if(view_.done()) return;
    if(view_.phase==DrillPhase::ready) {
        view_.countdown-=float(FixedClock::period);
        if(view_.countdown<.5f*FixedClock::period) {
            view_.countdown=0;
            view_.phase=DrillPhase::approach;
        }
        return;
    }
    auto& car=*vehicle_;
    car.step(input);
    ++ticks_;
    const auto& p=car.state();
    auto& sampleData=view_.analysis.own;
    if(ticks_%stride==0) trail_.push(p,track_,car.contact().segment,car.film());
    float d=car.contact().road.distance;
    // Continue through zero if an exit is on the timing beam.
    d+=std::round((last_-d)/track_.length())*track_.length();
    auto at=[&](float gate) {return saturate((gate-last_)/std::max(.000001f,d-last_));};
    auto passage=[&](float gate) {return (ticks_-1+double(at(gate)))*FixedClock::period;};
    if(beyondTrackLimits(track_,car.contact().road.distance,p)) ++bad_;
    else bad_=0;
    if(bad_>=FixedClock::hz/4) view_.phase=DrillPhase::limits;
    else if(p.damage.wrecked() || p.tumble.active || (p.strike.active() && p.strike.deltaV>3.f))
        view_.phase=DrillPhase::impact;
    else if(d<furthest_-12.f) view_.phase=DrillPhase::reverse;
    else if(ticks_>FixedClock::hz*90) view_.phase=DrillPhase::timeout;
    if(view_.done()) return;
    if(!apex_ && p.brake>=.15f) {
        if(!pedal_) mark_=d;
        if(++pedal_==11) sampleData.brakeBefore=std::max(0.f,plan_.apex-mark_);
    } else pedal_=0;
    if(view_.phase==DrillPhase::approach && d>=plan_.entry) {
        view_.phase=DrillPhase::turn;
        start_=passage(plan_.entry);
    }
    // Freeze the first forward crossing at each station. A small rollback
    // must not overwrite the recorded line. Sample only these 65 crossings
    // and publish one immutable snapshot when the attempt is complete.
    constexpr auto lastIndex=TurnTrace::count-1;
    static_assert((std::tuple_size_v<decltype(plan_.trace)>-1)%lastIndex==0);
    while(view_.phase==DrillPhase::turn && nextStation_<=lastIndex) {
        float gate=std::lerp(plan_.entry,plan_.exit,float(nextStation_)/lastIndex);
        if(d<gate) break;
        auto pose=car.sample(at(gate));
        auto road=track_.at(gate);
        auto& ref=plan_.trace[nextStation_*((plan_.trace.size()-1)/lastIndex)];
        trace_.lap[nextStation_]={pose.kmh(),pose.throttle,pose.brake,
                                  simd_dot(pose.position-road.point,rightOf(road.forward))};
        trace_.reference[nextStation_]={ref.kmh,ref.throttle,ref.brake,ref.offset};
        trace_.gap[nextStation_]=float(passage(gate)-start_)-ref.seconds;
        ++nextStation_;
    }
    if(!apex_ && d>=plan_.apex) {
        auto pose=car.sample(at(plan_.apex));
        auto road=track_.at(plan_.apex);
        sampleData.apexKmh=pose.kmh();
        sampleData.offset=simd_dot(pose.position-road.point,rightOf(road.forward));
        sampleData.toApex=passage(plan_.apex)-start_;
        apex_=true;
    }
    if(apex_ && sampleData.throttleAfter<0 && p.throttle>.52f && p.brake<.05f)
        sampleData.throttleAfter=std::max(0.f,d-plan_.apex);
    if(view_.phase==DrillPhase::turn) view_.seconds=elapsed()-start_;
    if(d>=plan_.exit) {
        sampleData.exitKmh=car.sample(at(plan_.exit)).kmh();
        view_.seconds=sampleData.duration=passage(plan_.exit)-start_;
        view_.analysis=Advice::compare(sampleData,plan_.target);
        view_.gap=view_.analysis.delta;
        trace_.apexGap=view_.analysis.entryDelta;
        trace_.gap.front()=0;
        trace_.gap.back()=float(view_.gap);
        trace_.apexKmh=sampleData.apexKmh;
        trace_.referenceApexKmh=plan_.target.apexKmh;
        view_.trace=std::make_shared<const TurnTrace>(trace_);
        if(view_.studying()) view_.medal=exercises[view_.exercise.round].grade(view_.analysis);
        if(!view_.best || view_.seconds<view_.best) view_.best=view_.seconds;
        view_.phase=DrillPhase::result;
    }
    last_=d;
    furthest_=std::max(furthest_,d);
    sample();
}
}
