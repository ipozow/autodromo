#include "Race.hpp"
#include <numeric>
#include <stdexcept>

namespace autodromo {
namespace {
constexpr std::array<unsigned,fieldSize> slots{3,0,1,2,4,5};
constexpr unsigned decisionStride=FixedClock::hz/30;
constexpr int trailStride=FixedClock::hz/TireTrail::hz;
static_assert(FixedClock::hz%TireTrail::hz==0);
}

Race::Race(const Track& t,Vehicle& player,SessionConfig rules):track_(t),rules_(rules) {
    if(!rules.racing() || rules.level>2 || (rules.laps!=1 && rules.laps!=3 && rules.laps!=5))
        throw std::invalid_argument("Configuración de carrera no válida");
    crossings_.resize(1+size_t(t.length()*rules.laps/intervalSpacing));
    auto grid=startingGrid(t.id());
    bots_.reserve(rivals);
    cars_[0]=&player;
    // In a mixed race two cars of each model share the grid. The player
    // keeps a direct rival in the same car. There is no power correction.
    constexpr std::array<int,rivals> rotation{1,0,-1,1,-1};
    for(unsigned i=1;i<fieldSize;++i) {
        auto model=rules.mixed?cycleCar(player.model(),rotation[i-1]):player.model();
        cars_[i]=&bots_.emplace_back(t,model);
    }
    for(unsigned i=0;i<fieldSize;++i) {
        auto d=grid.station(slots[i]),x=grid.offset(slots[i]);
        auto model=cars_[i]->model();
        entries_[i].model=model;
        if(limits_[unsigned(model)].empty()) buildPace(model);
        cars_[i]->reset(d,x);
        entries_[i].station=cars_[i]->contact().road.distance;
        entries_[i].progress=d;
        drivers_[i].offset=x;
    }
    for(unsigned i=1;i<fieldSize;++i) plan(i);
}

void Race::buildPace(Car model) {
    // A backward braking envelope in squared speed. Run through the seam twice
    // so that the first bend can constrain the end of the previous lap.
    auto road=track_.stations();
    int count=int(road.size());
    auto& limits=limits_[unsigned(model)];
    limits.resize(count);
    auto& data=spec(model);
    float grip=std::sqrt(data.grip);
    for(int i=0;i<count;++i) {
        float k=std::abs(road[i].curvature);
        float crest=std::min(0.f,road[i].verticalCurve);
        limits[i]=std::min(square(track_.elevated()?76.f:50.f),
            6.75f*grip/std::max(.0001f,k-.75f*crest));
    }
    for(int i=count*2-1;i>=0;--i) {
        int at=i%count,next=(i+1)%count;
        float delta=11.6f*grip*track_.spacing()+19.6133f*(road[next].height-road[at].height);
        limits[at]=std::min(limits[at],limits[next]+delta);
    }
    for(auto& limit:limits) limit=std::sqrt(std::max(20.f,limit));
}

void Race::plan(unsigned id) {
    auto& d=drivers_[id];
    auto& self=*cars_[id];
    auto& here=self.contact();
    float s=here.road.distance,u=std::max(0.f,self.state().speed),x=here.offset;
    const auto& limits=limits_[unsigned(self.model())];
    auto limit=[&](float ahead) {
        return limits[unsigned(here.segment+int(ahead/track_.spacing()))%limits.size()];
    };
    float ahead=std::clamp(5.2f+u*.22f,7.f,17.f);
    float speed=std::min({limit(0),limit(ahead*.5f),limit(ahead)});
    float factor=std::array{.843f,.977f,1.075f}[rules_.level]*entrants[id].pace;
    speed*=factor;
    float reach=6.3f+u*.61f;
    auto target=track_.at(s+reach),following=track_.at(s+reach*2);
    const float width=std::min({here.road.width,target.width,following.width});
    const float room=std::min(ticks_<FixedClock::hz*2?3.45f:2.93f,width-1.84f);
    const float bend=std::max({std::abs(here.road.curvature),std::abs(target.curvature),std::abs(following.curvature)});
    float desired=.49f*std::tanh(68.f*(target.curvature-.62f*following.curvature))+
                  .34f*std::sin(.006f*s+float(id)*2.42f);
    if(ticks_<FixedClock::hz*2) desired=startingGrid(track_.id()).offset(slots[id]);
    d.maxThrottle=std::array{.73f,.94f,1.f}[rules_.level];
    if(entries_[id].finish) {
        // Finishers clear the line and continue on a cool-down lap.
        speed=std::min(speed,36.f);
        desired=1.5f;
    }
    struct Target {float gap{},x{},speed{},drift{};};
    std::array<Target,rivals> others{};
    unsigned count=0;
    for(unsigned j=0;j<fieldSize;++j) {
        if(j==id) continue;
        auto& vehicle=*cars_[j];
        float gap=std::remainder(vehicle.contact().road.distance-s,track_.length());
        if(gap < -24 || gap>112) continue;
        auto& p=vehicle.state();
        V2 velocity=direction(p.heading)*p.speed+rightOf(direction(p.heading))*p.lateral;
        auto tangent=vehicle.contact().road.forward;
        others[count++]={gap,vehicle.contact().offset,simd_dot(velocity,tangent),
                         simd_dot(velocity,rightOf(tangent))};
    }
    // Rank a small set of feasible lanes by progress, lateral travel and
    // predicted clearance. Keep a chosen passing side while alongside.
    float best=1e6f,choice=desired;
    for(float lane:{desired,-room,room,-.54f*room,.54f*room,0.f}) {
        float cost=.73f*std::abs(lane-desired)+.48f*std::abs(lane-x);
        if(d.commit && lane*d.side<.6f) cost+=7.5f;
        if(bend>.032f) cost+=.55f*std::abs(lane);
        for(unsigned j=0;j<count;++j) {
            auto t=others[j];
            float distance=std::abs(lane-t.x);
            float closure=u-t.speed;
            float approach=std::max(0.f,t.gap-std::clamp(closure*1.15f,-12.f,42.f));
            if(t.gap>=-5.f && distance<2.77f && (t.gap<10.f || closure>.15f || t.speed<3.f)) {
                cost+=(3.1f-distance)*std::max(0.f,1-approach/32.f)*9.f;
                if(std::abs(t.gap)<6.f) cost+=(3.1f-distance)*70;
            }
            if(t.gap>-7 && t.gap<5.1f && (x-t.x)*(lane-t.x)<0) cost+=100.f;
            if(t.gap<0 && t.gap>-.82f*std::max(-closure,0.f)-6.f && distance<2.6f)
                cost+=18.f;
        }
        if(cost<best) {choice=lane;best=cost;}
    }
    // On a short staggered grid the driver at the back only has
    // 6.5 m of free road to get around a stalled car. Aim beyond its
    // flank to allow for steering rate and the low-speed turning circle.
    // If already on a clear line, do not converge on the same opening.
    float obstacle=17;
    for(unsigned j=0;j<count;++j) {
        auto t=others[j];
        if(t.gap<=0 || t.gap>=obstacle || t.speed>=1.5f || u>=10 || std::abs(t.x-x)>2.64f) continue;
        float sign=std::abs(t.x)>1.f?(t.x>0?-1:1):(choice<t.x?-1:1);
        choice=std::clamp(t.x+sign*4.92f,-room,room);
        obstacle=t.gap;
    }
    // Hold our half of the road while door to door. A pure pursuit
    // target pulls both cars toward the apex in a decreasing-radius
    // corner. Reserve space for the other driver's actual lateral motion
    // and ease off to leave enough tyre grip for the change of line.
    float low=-room,high=room;
    for(unsigned j=0;j<count;++j) {
        auto t=others[j];
        if(u<6 || t.speed<5 || t.gap < -7.2f || t.gap>7.8f || std::abs(t.x-x)<.92f) continue;
        float predicted=t.x+std::clamp(t.drift*.55f,-1.22f,1.22f);
        if(t.x>x) high=std::min(high,std::max(-room,std::min(-1.34f,predicted-3.04f)));
        else low=std::max(low,std::min(room,std::max(1.34f,predicted+3.04f)));
        if(bend>.012f) speed=std::min(speed,limit(ahead)*factor*.936f);
    }
    choice=low<=high?std::clamp(choice,low,high):.5f*(low+high);
    if(d.commit) --d.commit;
    if(std::abs(choice)>room*.75f && (!d.commit || d.side*choice<0)) {
        d.side=choice>0?1:-1;
        d.commit=36;
    }
    float lateralStep=u<12.f?.24f:std::clamp(.105f-.0009f*u,.05f,.096f);
    d.offset+=std::clamp(choice-d.offset,-lateralStep,lateralStep);
    d.offset=std::clamp(d.offset,-room,room);
    for(unsigned j=0;j<count;++j) {
        auto t=others[j];
        if(t.gap<.01f) continue;
        float separation=std::abs(x-t.x);
        if(t.speed<1.5f && separation>2.15f && std::abs(choice-t.x)>2.75f) continue;
        if(separation>2.64f && std::abs(d.offset-t.x)>2.51f) continue;
        if(separation>2.34f && (d.offset-t.x)*(x-t.x)>0 && std::abs(choice-t.x)>2.68f) continue;
        // Leave enough braking distance to follow a slower car, including a
        // stopped car. As soon as the lane clears, the speed cap goes away.
        if(t.speed<1.5f && t.gap>5.15f && u<4 && std::abs(choice-t.x)>2.45f) {
            speed=std::min(speed,3.6f);
            continue;
        }
        float gap=std::max(0.f,t.gap-5.5f-.145f*u);
        float braking=std::sqrt(square(std::max(0.f,t.speed))+12.8f*gap);
        float followingSpeed=std::max(0.f,t.speed+.72f*(t.gap-6.1f-.17f*u));
        speed=std::min({speed,braking,followingSpeed});
        if(t.gap<5.7f && separation<2.16f) speed=std::min(speed,t.speed*.8f);
    }
    d.desiredSpeed=std::max(0.f,speed);
}

Controls Race::drive(unsigned id) {
    auto& v=*cars_[id];
    auto& d=drivers_[id];
    if(ticks_<int(entrants[id].reaction*FixedClock::hz)) return {.brake=1};
    auto& p=v.state();
    float u=std::max(0.f,p.speed);
    auto& road=v.contact().road;
    float lead=u<6.f?3.4f+u*1.16f:6.7f+u*.61f;
    auto goal=track_.at(road.distance+lead);
    V2 rel=goal.at(d.offset)-p.position;
    float k=2*simd_dot(rel,rightOf(direction(p.heading)))/std::max(1.f,simd_length_squared(rel));
    float yawError=k*u-p.yawRate;
    float steer=(std::atan((Vehicle::front+Vehicle::rear)*k)+.115f*yawError)/(.047f+.505f/(1+square(u/10.8f)));
    float error=d.desiredSpeed-u;
    return {std::min(d.maxThrottle,saturate(error*.62f)),saturate(-error*.36f),std::clamp(steer,-1.f,1.f)};
}

void Race::score(unsigned id) {
    auto& e=entries_[id];
    auto& d=drivers_[id];
    float length=track_.length(),before=e.progress;
    e.station=cars_[id]->contact().road.distance;
    if(e.finish>0) return;
    // Lift the projected station onto the closest lap, including travel in
    // reverse. A second crossing of a previously cleared gate earns nothing.
    float after=e.station+std::round((before-e.station)/length)*length;
    e.progress=after;
    d.reverseMetres=std::clamp(d.reverseMetres+(before-after),0.f,16.f);
    // One timing point every 10 m, on the unwrapped distance axis. Only
    // forward crossings can update a stamp. Timestamp the fraction of the
    // 240 Hz step that actually reached the marker.
    if(after>=0 && after>before) {
        size_t marker=size_t(after/intervalSpacing);
        float at=marker*intervalSpacing;
        if(at>before && marker<crossings_.size())
            crossings_[marker][id]=float((ticks_+(at-before)/double(after-before))*FixedClock::period);
    }
    float line=length*e.lap;
    if(before<line && after>=line) {
        double stamp=(ticks_+(line-before)/double(after-before))*FixedClock::period;
        e.last=stamp-d.lineTime;
        d.lineTime=stamp;
        if(!e.best || e.last<e.best) e.best=e.last;
        if(e.lap==rules_.laps) {e.finish=stamp;e.progress=line;}
        else ++e.lap;
    }
}

void Race::rejoin(unsigned id) {
    auto& e=entries_[id];
    if(ticks_<0 || e.finish) return;
    // Never teleport forwards or into the braking path of an approaching car.
    for(int shift=0;shift<=120;shift+=8) {
        float candidate=e.progress-shift;
        bool free=true;
        for(unsigned j=0;j<fieldSize;++j) {
            if(id==j) continue;
            float delta=std::remainder(cars_[j]->contact().road.distance-candidate,track_.length());
            if(delta<7 && delta>-7-std::max(0.f,cars_[j]->state().speed)*.86f) {free=false;break;}
        }
        if(!free) continue;
        cars_[id]->reset(candidate);
        e.station=cars_[id]->contact().road.distance;
        e.progress=candidate;
        drivers_[id].offset=0;
        drivers_[id].reverseMetres=0;
        drivers_[id].stuck=drivers_[id].commit=0;
        if(id) {trails_[id-1].clear();++recoveries_;plan(id);}
        return;
    }
}
void Race::recover() {rejoin(0);}

Controls Race::scriptedInput() {
    if(ticks_%decisionStride==0) plan(0);
    return drive(0);
}
void Race::step(Controls playerInput) {
    if(entries_[0].finish) return;
    if(ticks_<0) {++ticks_;return;}
    // All drivers decide using the same, previous physics state.
    for(unsigned i=1;i<fieldSize;++i) {
        if((ticks_+i)%decisionStride==0) plan(i);
        drivers_[i].input=drive(i);
    }
    cars_[0]->step(playerInput);
    for(unsigned i=1;i<fieldSize;++i) cars_[i]->step(drivers_[i].input);
    for(unsigned i=0;i<fieldSize;++i) for(unsigned j=i+1;j<fieldSize;++j) {
        if(cars_[i]->resolveContact(*cars_[j])) ++contacts_;
    }
    for(unsigned i=0;i<fieldSize;++i) score(i);
    for(unsigned i=1;i<fieldSize;++i) {
        auto& v=*cars_[i];
        auto& d=drivers_[i];
        if(v.state().speed<1.4f || simd_dot(direction(v.state().heading),v.contact().road.forward)<.05f) {
            if(++d.stuck>FixedClock::hz*5 && ticks_%decisionStride==0) rejoin(i);
        } else d.stuck=0;
    }
    ++ticks_;
    if(ticks_%trailStride==0) {
        for(unsigned i=0;i<rivals;++i) {
            auto& bot=bots_[i];
            trails_[i].push(bot.state(),track_,bot.contact().segment);
        }
    }
}

void Race::readTrails(RivalTrails& output) const {
    // Keep simulating contacts beyond the cutoff. A close pass can reveal
    // the previous two seconds of marks left just outside the camera.
    for(unsigned i=0;i<rivals;++i) {
        if(!trails_[i].active() ||
           simd_distance_squared(cars_[0]->state().position,bots_[i].state().position)>square(205.f)) output[i].reset();
        else output[i]=trails_[i].snapshot(float(std::max(0,ticks_)%trailStride)/trailStride);
    }
}

RaceView Race::read() const {
    RaceView r{};
    r.phase=entries_[0].finish?RacePhase::classified:ticks_<0?RacePhase::countdown:RacePhase::racing;
    r.seconds=entries_[0].finish?entries_[0].finish:ticks_*FixedClock::period;
    r.laps=rules_.laps;
    r.mixed=rules_.mixed;
    r.entries=entries_;
    r.wrongWay=drivers_[0].reverseMetres>12;
    const auto& player=r.entries[0];
    for(unsigned j=1;j<fieldSize;++j) {
        r.opponents[j-1]=cars_[j]->state();
        auto& entry=r.entries[j];
        auto gap=entry.progress-player.progress;
        entry.lapsApart=int(gap/track_.length());
        float shared=std::min(entry.progress,player.progress);
        if(shared<0 || entry.lapsApart || drivers_[j].reverseMetres>0 || drivers_[0].reverseMetres>0) continue;
        const auto& times=crossings_[size_t(shared/intervalSpacing)];
        // An overtake may have occurred between the timing line and this
        // frame. Fall back to distance until the order has been confirmed.
        float interval=times[j]-times[0];
        if(times[0] && times[j] && interval*gap<0) entry.interval=interval;
    }
    std::iota(r.order.begin(),r.order.end(),0u);
    std::sort(r.order.begin(),r.order.end(),[&](unsigned a,unsigned b) {
        const auto& left=entries_[a];
        const auto& right=entries_[b];
        if(bool(left.finish)!=bool(right.finish)) return bool(left.finish);
        if(left.finish && left.finish!=right.finish) return left.finish<right.finish;
        if(left.progress!=right.progress) return left.progress>right.progress;
        return slots[a]<slots[b];
    });
    r.position=unsigned(std::find(r.order.begin(),r.order.end(),0)-r.order.begin())+1;
    return r;
}
RaceView interpolateRace(const RaceView& prev,const RaceView& now,float f) {
    if(!now.active() || now.phase!=prev.phase || now.complete()) return now;
    auto result=now;
    result.seconds=std::lerp(prev.seconds,now.seconds,double(f));
    for(unsigned i=0;i<rivals;++i) {
        if(simd_distance_squared(prev.opponents[i].position,now.opponents[i].position)<1)
            result.opponents[i]=interpolate(prev.opponents[i],now.opponents[i],f);
    }
    return result;
}
}
