#include "Highlights.hpp"

namespace autodromo {
namespace {
constexpr unsigned hz=FixedClock::hz;
unsigned weight(const Highlight& a) {
    switch(a.type) {
        case Moment::start:return 12;
        case Moment::roll:return 11;
        case Moment::finish:return a.subject?7:12;
        case Moment::impact:return a.subject?6:10;
        case Moment::service:case Moment::release:return a.subject?2:7;
        case Moment::pass:return a.subject && a.other?3:8;
        case Moment::flag:return 5;
        case Moment::lap:return 4;
        default:return 1;
    }
}
}
void Highlights::add(Highlight item) {
    // Multiple reports from the same accident, or several cars changing
    // places together, should open a single shot with the best viewpoint.
    auto it=std::lower_bound(log_.begin(),log_.end(),item.tick,
                            [](const Highlight& a,unsigned tick){return a.tick<tick;});
    constexpr unsigned gap=hz*6/5;
    auto clash=[&](auto pos){
        return pos!=log_.end() && std::max(pos->tick,item.tick)-std::min(pos->tick,item.tick)<gap;
    };
    if(it!=log_.begin() && clash(std::prev(it))) --it;
    auto end=it;
    while(clash(end)) {
        if(weight(*end)>=weight(item)) return;
        ++end;
    }
    log_.insert(log_.erase(it,end),item);
    if(log_.size()>limit) log_.pop_front();
}

void Highlights::sample(unsigned tick,const RaceView& prev,const RaceView& next,const Pose& oldCar,const Pose& car) {
    if(prev.qualifying() && next.countdown()) add({tick,0,fieldSize,Moment::grid});
    if(prev.countdown() && next.phase==RacePhase::racing) add({tick,0,fieldSize,Moment::start});
    if(next.yellow && !prev.yellow && next.culprit<fieldSize)
        add({tick,next.culprit,fieldSize,Moment::flag});
    if(next.countdown()) return;
    auto pose=[&](unsigned i)->const Pose& {return i?next.opponents[i-1]:car;};
    const unsigned count=next.active() && !next.qualifying()?next.participants:1;
    bool winner=std::any_of(prev.entries.begin(),prev.entries.end(),[](auto& e){return e.crossing>0;});
    for(unsigned i=0;i<count;++i) {
        auto& a=prev.entries[i];
        auto& b=next.entries[i];
        auto& before=i?prev.opponents[i-1]:oldCar;
        auto& now=pose(i);
        if(!before.tumble.active && now.tumble.active) add({tick,i,fieldSize,Moment::roll});
        else if(now.strike.active() && now.strike.deltaV>=3 &&
                (!before.strike.active() || before.strike.age>now.strike.age+.3f))
            add({tick,i,fieldSize,Moment::impact});
        if(!a.crossing && b.crossing && (!i || !winner)) {
            add({tick,i,fieldSize,Moment::finish});
            winner=true;
        } else if(a.inPit!=b.inPit) add({tick,i,fieldSize,b.inPit?Moment::service:Moment::release});
        else if(!i && b.lap>a.lap) add({tick,i,fieldSize,Moment::lap});
        if(next.phase!=RacePhase::racing || next.seconds<.5) continue;
        for(unsigned j=i+1;j<count;++j) {
            auto& c=next.entries[j];
            auto& pair=pairs_[i][j];
            if(b.retired || c.retired || b.crossing || c.crossing || b.assisted() || c.assisted() ||
               b.progress<0 || c.progress<0 || b.progress==c.progress) {
                pair={};
                continue;
            }
            unsigned ahead=b.progress>c.progress?i:j;
            if(pair.leader!=ahead) {
                // Require a genuine side-by-side crossing and a stable order
                // on both sides. Recovery teleports and timing penalties are
                // not overtakes, nor are passes on cars in the pit lane.
                bool duel=pair.leader<fieldSize && tick-pair.since>=hz/2 &&
                    std::abs(b.progress-c.progress)<3 && simd_distance_squared(pose(i).position,pose(j).position)<81 &&
                    pose(i).groundSpeed()>5 && pose(j).groundSpeed()>5;
                pair={ahead,tick,duel?tick:0u};
            } else if(pair.crossed && tick-pair.crossed>=hz/2) {
                add({pair.crossed,ahead,ahead==i?j:i,Moment::pass});
                pair.crossed=0;
            }
        }
    }
}
std::optional<Highlights::Cue> Highlights::jump(unsigned first,double cursor,bool next) const {
    if(log_.empty()) return {};
    // The pre-roll of a later cue must never put the viewer before the
    // previous event. This also keeps consecutive presses monotonic.
    std::optional<Cue> firstCue,previous,last;
    for(auto& item:log_) {
        auto t=item.time(first);
        Cue cue{std::max(last?last->start:0.,t-item.lead()),item.subject};
        if(!firstCue) firstCue=cue;
        if(next && cue.start>cursor+.18) return cue;
        if(cue.start<cursor-.32) previous=cue;
        last=Cue{t+.05,item.subject};
    }
    if(next) return firstCue;
    if(previous) return previous;
    auto& end=log_.back();
    double after=log_.size()>1?log_[log_.size()-2].time(first)+.05:0.;
    return Cue{std::max(after,end.time(first)-end.lead()),end.subject};
}
const Highlight* Highlights::focus(unsigned first,double cursor,unsigned id) const {
    const Highlight* result=nullptr;
    double distance=4;
    for(auto& item:log_) {
        if(item.subject!=id && item.other!=id && item.type!=Moment::start && item.type!=Moment::grid) continue;
        double offset=cursor-item.time(first);
        if(offset>=-item.lead() && offset<=2.1 && std::abs(offset)<distance) {
            result=&item;
            distance=std::abs(offset);
        }
    }
    return result;
}
}
