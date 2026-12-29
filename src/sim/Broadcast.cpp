#include "Broadcast.hpp"

namespace autodromo {
namespace {
constexpr unsigned fps=TireTrail::hz;
float segmentLimit(float count) {return .65f+count*(114.f/fps);}
}
void RaceTape::record(const Vehicle& car,const TireTrail& trail,const Race* race,unsigned ticks) {
    auto& frame=recent_.emplace_back();
    frame.tick=ticks;
    frame.player=car.state();
    frame.marks[0]=trail.latest();
    if(race) {
        frame.field=race->read();
        if(!frame.field.qualifying()) for(unsigned i=1;i<fieldSize;++i)
            if(frame.field.onTrack(i)) frame.marks[i]=race->lastMark(i);
    }
    commit(race);
}
void RaceTape::duel(const Pose& player,const RaceView& field,const std::array<TireTrail,2>& tire,
                    unsigned tick,bool final) {
    if(field.participants!=2) return;
    if(!recent_.empty()) {
        auto& prev=recent_.back();
        if(tick<prev.tick || (tick/stride==prev.tick/stride && !final)) return;
        // A forfeit can be reported at the last received tick.
        if(tick==prev.tick) {prev.field=field;prev.player=player;return;}
    }
    auto& f=recent_.emplace_back();
    f.tick=tick;
    f.player=player;
    f.field=field;
    for(unsigned i=0;i<tire.size();++i) f.marks[i]=tire[i].latest();
    commit(true);
}
void RaceTape::commit(bool keepRace) {
    auto& frame=recent_.back();
    if(recent_.size()>1) {
        auto& prev=recent_[recent_.size()-2];
        index_.sample(frame.tick,prev.field,frame.field,prev.player,frame.player);
    }
    // Network clock ticks are irregular. Archive one actual sample per
    // 100 ms bin and never synthesize frames to cover a packet outage.
    constexpr unsigned bin=stride*downsample;
    while(frame.tick-recent_.front().tick>fine*stride) {
        auto& old=recent_.front();
        if(keepRace && (history_.empty() || old.tick/bin!=history_.back().tick/bin)) {
            history_.push_back(std::move(old));
            if(history_.size()>archive-fine/downsample) history_.pop_front();
        }
        recent_.pop_front();
        index_.trim(start());
    }
}
bool RaceTape::jump(Playback& replay,bool next) const {
    if(recent_.empty() || !replay.active) return false;
    auto cue=index_.jump(start(),replay.cursor,next);
    if(!cue) return false;
    replay.cursor=cue->start;
    replay.subject=cue->id;
    replay.still=false;
    return true;
}
RaceTape::Blend RaceTape::at(double seconds) const {
    auto& last=recent_.back();
    if(seconds>=duration()) return {last,last,0,1};
    double key=start()+std::max(0.,seconds)*FixedClock::hz;
    auto& part=key+1e-7<recent_.front().tick?history_:recent_;
    auto after=std::upper_bound(part.begin(),part.end(),key+1e-7,
        [](double tick,const Keyframe& frame){return tick<frame.tick;});
    const auto& a=*std::prev(after);
    const auto& b=after!=part.end()?*after:(&part==&history_?recent_.front():a);
    unsigned span=b.tick-a.tick;
    // Hold on outages instead of taking shortcuts across the scenery.
    if(!span || span>FixedClock::hz/5) return {a,a,0,1};
    return {a,b,saturate(float(key-a.tick)/span),float(span)/stride};
}
Pose RaceTape::Blend::sample(unsigned id) const {
    auto& p=a.subject(id);
    auto& q=b.subject(id);
    if(fraction==0 || simd_distance_squared(p.position,q.position)>square(segmentLimit(frames)) ||
       a.field.entries[id].inPit!=b.field.entries[id].inPit) return p;
    Pose result=interpolate(p,q,fraction);
    // At racing speed the wheels rotate more than half a turn between
    // archived poses. Unwrap against measured angular velocity.
    for(unsigned j=0;j<4;++j) {
        auto& left=p.wheels[j];
        auto& right=q.wheels[j];
        float predicted=.5f*(left.speed+right.speed)*float(frames)/hz;
        float delta=predicted+angleDiff(right.angle,left.angle+predicted);
        result.wheels[j].angle=left.angle+fraction*delta;
    }
    return result;
}
TireTrail::Mark RaceTape::Blend::mark(unsigned id) const {
    const auto& x=a.marks[id];
    const auto& y=b.marks[id];
    if(!fraction) return x;
    TireTrail::Mark m{};
    if(x.active && y.active) for(unsigned i=0;i<4;++i) {
        auto u=x.contact[i],v=y.contact[i];
        if(u.w*v.w<=0 || simd_distance_squared(xyz(u),xyz(v))>square(segmentLimit(frames))) continue;
        m.active=true;
        m.contact[i]=u+(v-u)*fraction;
    }
    return m;
}

bool RaceTape::read(const Track& track,const Playback& replay,VideoFrame& out) const {
    if(!replay.active || recent_.size()<2 || !std::isfinite(replay.cursor)) return false;
    auto& tv=out.camera;
    tv={};
    tv.active=true;
    tv.still=replay.still;
    tv.duration=duration();
    tv.cursor=std::clamp(replay.cursor,0.,tv.duration);
    tv.speed=replay.speed();
    auto frame=at(tv.cursor);
    out.time=float(tv.cursor+double(start())/FixedClock::hz);
    auto& race=out.field;
    race=interpolateRace(frame.a.field,frame.b.field,frame.fraction);
    if(!frame.fraction || frame.a.field.phase!=frame.b.field.phase) race=frame.a.field;
    out.player=frame.sample(0);
    if(race.active()) {
        race.weatherTime=std::lerp(frame.a.field.weatherTime,frame.b.field.weatherTime,frame.fraction);
        for(unsigned i=1;i<race.participants;++i) race.opponents[i-1]=frame.sample(i);
    }
    tv.subject=race.active() && replay.subject<fieldSize && race.onTrack(replay.subject)?replay.subject:0;
    for(unsigned i=0;i<race.participants;++i) if(race.order[i]==tv.subject) {tv.position=i+1;break;}
    const auto& p=tv.subject?race.opponents[tv.subject-1]:out.player;
    auto hit=track.project(p.position);
    auto here=hit.road;
    tv.station=here.distance;
    tv.incident=p.tumble.active || p.strike.active();
    tv.automatic=replay.lens==Lens::director;
    tv.lens=replay.lens;
    constexpr std::array cuts{Lens::rail,Lens::trackside,Lens::helicopter,Lens::reverse,Lens::boom,Lens::trackside};
    constexpr double interval=4.6;
    auto cut=unsigned(tv.cursor/interval);
    auto part=float(tv.cursor/interval-cut);
    for(auto& mark:index_.events())
        tv.pins[tv.pinCount++]={float(mark.time(start())/tv.duration),mark.type};
    auto event=index_.focus(start(),tv.cursor,tv.subject);
    double pivotTime=(cut+.54)*interval;
    if(event) {
        tv.moment=event->type;
        if(event->type==Moment::pass)
            tv.opponent=event->subject==tv.subject?event->other:event->subject;
    }
    if(tv.automatic) {
        tv.lens=cuts[cut%cuts.size()];
        if(event) {
            pivotTime=event->time(start());
            double rel=tv.cursor-pivotTime;
            part=saturate(float((rel+event->lead())/(2.1+event->lead())));
            cut=event->subject;
            switch(tv.moment) {
                case Moment::start:tv.lens=rel<.7?Lens::reverse:Lens::boom;break;
                case Moment::grid:case Moment::flag:tv.lens=Lens::helicopter;break;
                case Moment::pass:tv.lens=Lens::boom;break;
                case Moment::impact:case Moment::roll:
                    tv.lens=rel<.48?Lens::trackside:Lens::helicopter;
                    break;
                case Moment::release:tv.lens=Lens::rail;break;
                default:tv.lens=Lens::trackside;break;
            }
        }
    } else if(tv.lens!=Lens::trackside) {
        part=.5f-.5f*std::cos(pi*float(tv.cursor/interval));
        cut=0;
    }
    float side=cut%2?-1.f:1.f;
    V3 center=Trackside::source(p);
    if(p.tumble.active) center.y+=p.heave;
    V3 forward=xz(here.forward),right=xz(rightOf(here.forward));
    float speed=saturate(p.groundSpeed()/68.f);
    tv.aim=center+forward*.22f;
    switch(tv.lens) {
        case Lens::trackside: {
            // Anchor to one timing station per shot. On approach and after
            // the pass a modest dolly prevents the shot crossing a hillside.
            auto pivot=at(std::min(tv.duration,pivotTime)).sample(tv.subject);
            auto station=track.project(pivot.position).road;
            float edge=station.curvature>0?-1.f:1.f;
            float limit=std::clamp(.24f/std::max(.005f,std::abs(here.curvature)),14.f,56.f);
            float diff=std::remainder(station.distance-here.distance,track.length());
            station=track.at(here.distance+std::clamp(diff,-limit,limit));
            tv.eye=station.world(edge*std::min(10.f,station.boundary(edge)-.88f),3.08f+.48f*part);
            float d=simd_distance(tv.eye,tv.aim);
            tv.fov=std::clamp(2.f*std::atan((2.54f+.024f*d)/std::max(1.f,d))*180.f/pi,5.f,67.f);
            break;
        }
        case Lens::helicopter: {
            auto near=track.at(here.distance-16);
            tv.eye=near.world((cut%2?-1.f:1.f)*10.4f,19.f+4.f*std::sin(pi*part));
            tv.aim+=forward*4.9f;
            tv.fov=43.f;
            break;
        }
        case Lens::reverse:
            tv.eye=track.at(here.distance+9.f+3.f*speed).world(std::clamp(hit.offset,-2.f,2.f)+side*1.4f,1.17f+1.4f*part);
            tv.fov=22.5f;
            break;
        case Lens::boom:
            tv.eye=center-forward*(7.f+3.f*part)+right*(4.1f-8.2f*part)+V3{0,1.1f+4.2f*part,0};
            tv.fov=31.f;
            break;
        default: {
            float offset=(cut%2?-1.f:1.f)*3.85f;
            tv.eye=center-forward*(5.8f-1.84f*part)+right*offset+V3{0,.47f+.68f*part,0};
            tv.fov=29.f;
        }
    }
    if(tv.automatic && tv.opponent<fieldSize) {
        // Hold both cars in frame through a confirmed side-by-side pass.
        auto rival=Trackside::source(tv.opponent?race.opponents[tv.opponent-1]:out.player);
        float distance=simd_distance(center,rival);
        float mix=.45f*saturate((12.f-distance)/6.f);
        auto delta=(rival-center)*mix;
        tv.aim+=delta;
        tv.eye+=delta+V3{0,2.65f,0}-forward*.9f;
        tv.fov+=6.f+mix*std::min(16.f,2.6f*distance);
    }
    if(tv.lens!=Lens::helicopter) {
        auto atEye=track.project(tv.eye.xz,hit.segment);
        auto axis=xz(rightOf(atEye.road.forward));
        float limit=atEye.road.boundary(atEye.offset)-.73f;
        tv.eye-=axis*std::copysign(std::max(0.f,std::abs(atEye.offset)-limit),atEye.offset);
        tv.eye.y=std::max(tv.eye.y,atEye.height()+1.12f);
    }
    if(simd_distance_squared(tv.eye,center)<square(3.8f)) {
        tv.eye=center-forward*8.8f+V3{0,2.91f,0};
        tv.fov=37.f;
    }
    if(p.tumble.active) tv.fov=std::max(tv.fov,30.f);
    // Moving cranes and tracking shots can intersect the following car.
    // Use a continuous rise on approach, including on reverse playback.
    if(race.active() && !race.qualifying()) {
        for(unsigned i=0;i<fieldSize;++i) if(i!=tv.subject && race.onTrack(i) && !race.entries[i].inPit) {
            auto& other=i?race.opponents[i-1]:out.player;
            float radius=simd_distance(other.position,tv.eye.xz);
            if(radius>=5.6f) continue;
            float clearance=saturate((5.6f-radius)/3.f);
            float roof=other.height+other.heave+2.25f;
            tv.eye.y+=std::max(0.f,roof-tv.eye.y)*clearance*clearance*(3.f-2.f*clearance);
        }
    }
    V3 stereo=unit(simd_cross(tv.aim-tv.eye,V3{0,1,0}));
    out.source=Trackside{tv.eye,stereo}.listen(tv.cursor,1./hz,[&](double t){return at(t).sample(tv.subject);});
    if(out.source.seconds>=0) out.source.seconds+=double(start())/FixedClock::hz;
    // Rebuild airborne material only for the two seconds visible at this
    // cursor. The same timeline can be visited in either direction.
    double key=tv.cursor*hz;
    int whole=int(key);
    std::array<TireTrail,fieldSize> trails{};
    unsigned count=race.active() && !race.qualifying()?race.participants:1;
    for(int i=std::max(0,whole-TireTrail::frames+1);i<=whole;++i) {
        auto sample=at(double(i)/hz);
        for(unsigned id=0;id<count;++id) trails[id].restore(sample.mark(id));
    }
    float remainder=float(key-whole);
    out.tyre=trails[0].snapshot(remainder);
    for(unsigned i=0;i<rivals;++i) out.traffic[i]=trails[i+1].snapshot(remainder);
    return true;
}
}
