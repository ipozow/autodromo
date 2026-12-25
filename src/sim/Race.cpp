#include "Race.hpp"
#include "Tire.hpp"
#include <numeric>
#include <stdexcept>

namespace autodromo {
namespace {
constexpr std::array<unsigned,fieldSize> slots{3,0,1,2,4,5};
constexpr unsigned decisionStride=FixedClock::hz/30;
constexpr int trailStride=FixedClock::hz/TireTrail::hz;
static_assert(FixedClock::hz%TireTrail::hz==0 && FixedClock::hz%30==0);
float lookAhead(float u) {return std::min(3.42f+.765f*u,5.84f+.58f*u);}
}

Race::Race(const Track& t,Vehicle& player,SessionConfig rules):track_(t),rules_(rules),line_(t) {
    if(!rules.racing() || rules.level>=driverSkills.size() || (rules.laps!=1 && rules.laps!=3 && rules.laps!=5))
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
        if(limits_[unsigned(model)].empty()) limits_[unsigned(model)]=line_.speeds(model,driverSkills[rules_.level]);
        cars_[i]->reset(d,x);
        entries_[i].station=cars_[i]->contact().road.distance;
        entries_[i].progress=d;
        drivers_[i].offset=x;
    }
    for(unsigned i=1;i<fieldSize;++i) plan(i);
}

void Race::plan(unsigned id) {
    auto& d=drivers_[id];
    auto& self=*cars_[id];
    auto& here=self.contact();
    float s=here.road.distance,u=std::max(0.f,self.state().speed),x=here.offset;
    const auto& limits=limits_[unsigned(self.model())];
    auto limit=[&](float ahead) {return line_.at(limits,s+ahead);};
    float ahead=std::clamp(3.50f+u*.211f,3.5f,14.7f);
    auto v0=limit(0),v1=limit(ahead),v2=limit(.5f*ahead);
    float factor=std::lerp(1.f,entrants[id].pace,.83f);
    float speed=std::min({v0.free,v1.free,v2.free})*factor;
    float traffic=std::min({v0.traffic,v1.traffic,v2.traffic})*factor;
    float reach=lookAhead(u);
    auto target=track_.at(s+reach),following=track_.at(s+reach*2);
    float width=std::min({here.road.width,target.width,following.width});
    float room=std::min(3.78f,width-2.38f);
    bool start=ticks_<FixedClock::hz*2;
    bool finished=entries_[id].finish && ticks_*FixedClock::period>entries_[id].finish+2;
    float desired=start?startingGrid(track_.id()).offset(slots[id]):line_.at(s+reach).offset;
    if(finished) speed=std::min(speed,35.f);

    std::array<Rival,rivals> others;
    unsigned count=0;
    auto velocity=[](const Vehicle& v) {
        auto& p=v.state();
        auto axis=direction(p.heading);
        V2 travel=axis*p.speed+rightOf(axis)*p.lateral;
        auto tangent=v.contact().road.forward;
        return V2{simd_dot(travel,tangent),simd_dot(travel,rightOf(tangent))};
    };
    for(unsigned j=0;j<fieldSize;++j) {
        if(j==id) continue;
        auto& v=*cars_[j];
        float gap=std::remainder(v.contact().road.distance-s,track_.length());
        if(gap < -38 || gap>std::max(115.f,3*u)) continue;
        auto travel=velocity(v);
        // A driver already in the braking zone will be slower than a
        // follower on the straight, even when both follow the same pace.
        // Compare at the same station before committing to a different line.
        float local=limit(gap+ahead).free*factor;
        float closing=std::min(u,local+1.f)-travel.x;
        V2 axis=direction(v.state().heading);
        auto tangent=v.contact().road.forward;
        float widthAcross=Vehicle::halfWidth*std::abs(simd_dot(axis,tangent))+
                          Vehicle::halfLength*std::abs(simd_dot(axis,rightOf(tangent)));
        auto& rival=others[count++];
        rival={j,gap,v.contact().offset,travel.x,travel.y,closing,std::max(0.f,widthAcross-1.14f)};
        // An overlapping rival might stay near the centre instead of
        // sharing the road equally. Yield some of our normal kerb buffer
        // only while squeezed, leaving clearance to the road edge.
        if(!start && std::abs(gap)<5.8f && std::abs(x-rival.offset)>1.f) {
            float side=x>rival.offset?1.f:-1.f;
            float need=side*rival.offset+2.52f+rival.extraWidth;
            room=std::max(room,std::min(need,width-1.57f));
        }
    }
    auto motion=velocity(self);
    float turn=0;
    for(float delay:{.84f,1.52f,2.24f,3.f}) {
        float curve=line_.at(s+8+u*delay).bend;
        if(std::abs(curve)>std::abs(turn)) turn=curve;
        if(std::abs(turn)*square(u)>8) break;
    }
    float aggression=std::clamp(driverSkills[rules_.level].aggression+(entrants[id].pace-1.f)*2.f,0.f,1.f);
    Approach a{x,u,motion.y,desired,room,std::clamp(turn*square(u)/15.f,-1.f,1.f),aggression,
               std::max(std::abs(here.road.curvature),std::abs(target.curvature)),
               u<=v0.traffic*factor*1.025f+1.2f,start,finished};
    auto choice=d.tactics.decide(a,{others.data(),count});
    // Forecast where the current lateral velocity would take us while
    // changing line. Reduce demand before reaching a kerb at full load.
    float projected=x+.78f*motion.y;
    float risk=saturate((std::abs(projected)-width+2.00f)/1.36f)*saturate((u-12)/10);
    float deviation=std::abs(x-line_.at(s).offset);
    float pressure=saturate(std::max(std::abs(choice.offset-desired),deviation-.72f)/2.f);
    d.traffic=std::max({pressure,risk,d.traffic-.024f});
    if(projected*choice.offset>0) choice.offset-=std::copysign(.62f*risk,projected);
    float rate=std::lerp(6.2f,3.25f,d.traffic);
    if(u<12) rate=7.2f;
    if(u<6 && choice.action==Racecraft::Action::avoid) rate=22.f;
    float delta=choice.offset-d.offset;
    d.offset+=std::clamp(delta,-rate/30,rate/30);
    d.offset=std::clamp(d.offset,-room,room);
    speed=std::lerp(speed,std::min(speed,traffic),d.traffic);
    d.desiredSpeed=std::min(speed*(1-.073f*risk),choice.limit);
}

Controls Race::drive(unsigned id) {
    auto& v=*cars_[id];
    auto& d=drivers_[id];
    auto& skill=driverSkills[rules_.level];
    float delay=entrants[id].reaction*skill.reaction;
    if(ticks_<int(delay*FixedClock::hz)) return {.brake=1};
    auto& p=v.state();
    float u=std::max(0.f,p.speed);
    auto& road=v.contact().road;
    float lead=lookAhead(u);
    auto goal=track_.at(road.distance+lead);
    V2 rel=goal.at(d.offset)-p.position;
    float fast=saturate((u-9.f)/10);
    const auto& car=spec(v.model());
    auto path=line_.at(road.distance+.20f*u);
    float curve=std::lerp(path.bend,road.curvature,d.traffic);
    constexpr float g=9.80665f,base=Vehicle::front+Vehicle::rear;
    constexpr float frontShare=Vehicle::rear/base;
    // Predict axle loads per unit mass, including pitch transfer and the
    // suspension's aero balance. Invert the rising branch of the tyre curve
    // to aim along the expected velocity rather than the bonnet axis.
    float aero=.6125f*car.downArea*square(u)/car.mass;
    float normal=std::max(.65f*g,g+square(u)*std::min(.00035f,path.crest));
    float transfer=car.cg/base*std::clamp(g*p.longitudinalG+.6125f*car.dragArea*square(u)/car.mass,-3.75f,3.6f);
    float front=normal*frontShare+.42f*aero-transfer;
    float back=normal+aero-front;
    float demand=(square(u)*curve+g*road.bank)/(.956f*car.grip*Track::grip(Surface::asphalt));
    float frontAngle=std::atanh(std::clamp(demand*frontShare/front,-.89f,.89f))/corneringStiffness(true);
    float rearAngle=std::atanh(std::clamp(demand*(1-frontShare)/back,-.86f,.86f))/corneringStiffness(false);
    float pathAngle=fast*(Vehicle::rear*curve-rearAngle);
    float k=2*simd_dot(rel,rightOf(direction(p.heading+pathAngle)))/std::max(1.f,simd_length_squared(rel));
    float yawError=k*u-p.yawRate;
    float angle=std::atan(base*k)+.114f*yawError+fast*(frontAngle-rearAngle);
    // Once the rear starts sliding, unwind the rack and release the pedals.
    float rear=std::atan2(p.lateral-Vehicle::rear*p.yawRate,std::max(6.f,u));
    float sliding=std::max(0.f,std::abs(rear)-.074f);
    angle+=fast*std::copysign(2.4f*sliding,rear);
    float steer=angle/Vehicle::steeringLock(p,angle);
    float error=d.desiredSpeed-u;
    float throttle=std::min(skill.throttle,saturate(error*.92f));
    float brake=saturate(-error*.5f);
    throttle*=1-fast*saturate((std::abs(rear)-.052f)*26.f);
    brake*=1-fast*saturate(sliding*23.f);
    return {throttle,brake,std::clamp(steer,-1.f,1.f)};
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
        drivers_[id].stuck=0;
        drivers_[id].traffic=0;
        drivers_[id].tactics={};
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
    std::array<AeroWake,fieldSize> wakes{};
    for(unsigned i=0;i<fieldSize;++i) for(unsigned j=0;j<fieldSize;++j) {
        if(i!=j) wakes[i].include(cars_[i]->state(),cars_[j]->state());
    }
    for(unsigned i=0;i<fieldSize;++i)
        cars_[i]->step(i?drivers_[i].input:playerInput,wakes[i]);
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
