#include "Race.hpp"
#include "TrackLimits.hpp"
#include "Flags.h"
#include <numeric>

namespace autodromo {
namespace {
constexpr unsigned hz=FixedClock::hz;
constexpr unsigned stride=hz/30;
constexpr float pitDuration=12.f;
static_assert(pilotStyles.size()==fieldSize);
}

void Race::position(unsigned id,float distance,float offset) {
    auto& e=entries_[id];
    auto& d=drivers_[id];
    auto& car=*cars_[id];
    if(!qualifying_ && rules_.weekend.strategy)
        e.stopLap=plannedStop(id?pilotStyles[id].pit:rules_.weekend.pit,rules_.laps);
    // The team knows its own first stop and the same short forecast as
    // the driver. A qualifying set is discarded before the grid is formed.
    if(id && rules_.weekend.byClass && rules_.weekend.strategy && rules_.level==2) {
        auto set=car.setup();
        float wet=wetness(rules_.weather);
        unsigned laps=qualifying_?1:e.stopLap?e.stopLap:rules_.laps;
        set.compound=Tread::recommend(wet,qualifying_?wet:expectedFilm_,laps*track_.length());
        car.setSetup(set);
    }
    car.reset(distance,offset);
    d.stint.reset(car,distance);
    e.grid=slots_[id]+1;
    e.compound=car.setup().compound;
    e.choice=id?Compound::automatic:rules_.weekend.tires;
    e.fitting=e.compound;
    e.station=car.contact().road.distance;
    e.progress=distance;
    d.offset=offset;
    d.randomState=rules_.weekend.seed+7919*(id+1)+unsigned(track_.id())*131;
    d.nextCheck=hz*(12+id*4);
}

void Race::qualify(Controls input) {
    // Run each hot lap on an empty copy of the same course. Finish
    // remaining bot laps at accelerated simulation speed after the flag.
    if(input.pit && !lastPitButton_ && !drivers_[0].finishedRun) recover();
    lastPitButton_=input.pit;
    if(gridDelay_) {
        if(!--gridDelay_) grid();
        return;
    }
    unsigned count=drivers_[0].finishedRun?16:1;
    for(unsigned step=0;step<count;++step) {
        unsigned completed=0;
        for(unsigned id=0;id<fieldSize;++id) {
            auto& d=drivers_[id];
            auto& e=entries_[id];
            auto& v=*cars_[id];
            if(d.finishedRun) {++completed;continue;}
            if(id && (ticks_+id)%stride==0) plan(id);
            v.step(id?drive(id):input);
            float before=e.progress,length=track_.length();
            e.station=v.contact().road.distance;
            e.progress=e.station+std::round((before-e.station)/length)*length;
            auto stamp=[&](float s){return (ticks_+(s-before)/double(e.progress-before))*FixedClock::period;};
            if(!d.flyingStart && before<0 && e.progress>=0) d.flyingStart=stamp(0);
            if(d.flyingStart) {
                auto gates=track_.sectors();
                for(unsigned k=0;k<e.qualifyingGates.size();++k)
                    if(!e.qualifyingGates[k] && before<gates[k] && e.progress>=gates[k])
                        e.qualifyingGates[k]=stamp(gates[k])-d.flyingStart;
            }
            if(beyondTrackLimits(track_,e.station,v.state())) ++d.stuck;
            else d.stuck=0;
            e.invalidTime|=d.stuck>=hz/3 || v.state().strike.peakDeltaV>3;
            if(v.state().stranded(v.model())) ++d.strandedTicks;
            else d.strandedTicks=0;
            if(v.state().damage.wrecked() || d.strandedTicks>=2*hz || ticks_>=int(420*hz)) {
                e.invalidTime=d.finishedRun=true;
            } else if(d.flyingStart && before<length && e.progress>=length) {
                if(!e.invalidTime) e.qualifyingTime=stamp(length)-d.flyingStart;
                d.finishedRun=true;
            }
            completed+=d.finishedRun;
        }
        ++ticks_;
        if(completed==fieldSize) {gridDelay_=hz*2;break;}
    }
}

std::array<unsigned,fieldSize> Race::qualifyingOrder() const {
    std::array<unsigned,fieldSize> order{};
    std::iota(order.begin(),order.end(),0u);
    std::sort(order.begin(),order.end(),[&](unsigned a,unsigned b){
        // Rank valid runs at the furthest recorded loop. Never use
        // distance covered beyond the line to order a timed session.
        const auto& left=entries_[a];
        const auto& right=entries_[b];
        if(left.invalidTime!=right.invalidTime) return !left.invalidTime;
        auto gate=left.lastGate();
        if(gate!=right.lastGate()) return gate>right.lastGate();
        double x=left.atGate(gate),y=right.atGate(gate);
        if(x!=y) return x<y;
        if(!gate && !left.invalidTime && left.progress!=right.progress)
            return left.progress>right.progress;
        // Invalid attempts start behind all timed cars. Driver zero
        // cannot gain places by cancelling a run.
        return (a?a:fieldSize)<(b?b:fieldSize);
    });
    return order;
}
void Race::grid() {
    auto order=qualifyingOrder();
    ticks_=-startTicks;
    qualifying_=false;
    auto marks=startingGrid(track_.id());
    for(unsigned i=0;i<fieldSize;++i) {
        auto id=order[i];
        slots_[id]=i;
        drivers_[id]={};
        position(id,marks.station(i),marks.offset(i));
    }
    for(unsigned i=1;i<fieldSize;++i) plan(i);
}

void Race::personality(unsigned id,float& desired,float& speed,float pressure) {
    auto& d=drivers_[id];
    auto& e=entries_[id];
    const auto& style=pilotStyles[id];
    speed*=1+style.wetPace*cars_[id]->film();
    if(e.assisted() || e.retired || e.finish) return;
    auto next=[&]() {
        d.randomState=d.randomState*1664525u+1013904223u;
        return float(d.randomState>>8)*(1.f/16777216.f);
    };
    if(unsigned(std::max(0,ticks_))>=d.nextCheck) {
        d.nextCheck=ticks_+unsigned(hz*(15+17*next()));
        float chance=(1.f-style.precision)*(.6f+.7f*pressure+.6f*cars_[id]->film());
        // A small missed apex or a hesitant lift is always a control
        // error. Never change the tire model or give a car extra power.
        if(!yellowTicks_ && next()<chance && cars_[id]->state().speed>14.f) {
            d.errorTicks=unsigned(30.f*(.52f+.67f*next()));
            d.errorSide=next()<.5f?-.52f:.52f;
            ++e.mistakes;
        }
    }
    if(d.errorTicks) {
        --d.errorTicks;
        if(!pressure) desired+=d.errorSide;
        speed*=.88f;
    }
}

void Race::penalty(unsigned id,double seconds) {
    auto& e=entries_[id];
    if(e.crossing) return;
    e.penalty+=seconds;
    e.sportingPenalty+=seconds;
    drivers_[id].laps[e.lap-1].tenths+=unsigned(std::lround(seconds*10));
    if(!id) clean_=false;
}

void Race::alert(unsigned id) {
    // Do not move the active warning between two nearby cars at 240 Hz.
    // Re-arm only after the original obstruction has cleared.
    if(yellowTicks_ && id!=culprit_) return;
    if(!yellowTicks_) for(auto& driver:drivers_) {
        driver.flagTicks=0;
        driver.penalised=false;
    }
    culprit_=id;
    incident_=cars_[id]->contact().road.distance;
    yellowTicks_=6*hz;
}

bool Race::nearYellow(unsigned id) const {
    if(!yellowTicks_ || id==culprit_) return false;
    float ahead=std::remainder(incident_-entries_[id].station,track_.length());
    return cautionZone(ahead);
}

void Race::steward(unsigned id) {
    const auto& v=*cars_[id];
    const auto& p=v.state();
    auto& e=entries_[id];
    auto& d=drivers_[id];
    if(e.retired || e.crossing) return;
    auto& c=v.contact();
    bool stranded=ticks_>int(7*hz) && p.groundSpeed()<1.2f && std::abs(c.offset)<c.road.width-1;
    bool spin=p.groundSpeed()>5 && std::abs(simd_dot(direction(p.heading),c.road.forward))<.30f;
    if(p.impact>.52f || stranded || spin || p.tumble.active) alert(id);
    // 80 km/h local zone, with three seconds to slow for a sudden flag.
    if(!nearYellow(id)) {d.flagTicks=0;return;}
    if(p.kmh()<=83) d.flagTicks=0;
    else if(++d.flagTicks>=hz*3 && !d.penalised) {penalty(id,3.);d.penalised=true;}
}

void Race::service(unsigned id) {
    static_assert(PitLane::boxes==fieldSize);
    auto& e=entries_[id];
    auto& d=drivers_[id];
    auto& vehicle=*cars_[id];
    auto& p=vehicle.state();
    const auto& c=vehicle.contact();
    const float length=track_.length(),s=std::remainder(e.station,length);
    const PitLane lane(track_);
    auto handBack=[&] {
        e.pitPhase=PitPhase::track;
        e.inPit=e.callPit=false;
        d.box=PitLane::boxes;
        d.assistedTicks=0;
        d.tactics={};
        d.stuck=0;
        d.offset=c.offset;
        if(id) plan(id);
    };
    if(e.finish || e.retired || p.damage.wrecked()) {
        if(e.assisted()) handBack();
        return;
    }
    if(!e.inPit) {
        // Commit the choice at the stand. Automatic selection uses the
        // same surface film and short forecast as the player display.
        float remaining=length*(rules_.laps-e.lap);
        e.fitting=e.choice==Compound::automatic?Tread::recommend(vehicle.film(),expectedFilm_,remaining):e.choice;
    }
    if(e.inPit) {
        if(d.pitTicks) --d.pitTicks;
        e.serviceLeft=double(d.pitTicks)/hz;
        if(d.pitTicks) return;
        // Single-file boxes. The car in front must pull clear before
        // the next one is released. Cars on the racing line do not block.
        for(unsigned j=0;j<fieldSize;++j) if(id!=j && !entries_[j].finish) {
            auto& other=*cars_[j];
            float gap=std::remainder(other.contact().road.distance-e.station,length);
            if(std::abs(other.contact().offset-c.offset)>2.7f) continue;
            if(gap>0 && gap<8.2f) return;
            if(gap<=0 && gap>-5.5f-.5f*std::max(0.f,other.state().speed)) return;
        }
        if(!vehicle.service(e.fitting)) return;
        e.compound=vehicle.setup().compound;
        d.stint.reset(vehicle,e.progress);
        d.strandedTicks=0;
        ++e.stops;
        e.stopLap=0;
        e.inPit=e.callPit=false;
        e.pitPhase=PitPhase::exit;
        d.box=PitLane::boxes;
        d.assistedTicks=0;
        return;
    }
    if(e.assisted()) {
        // A spinning, damaged or blocked car must not lock the player
        // permanently into assistance. The normal recovery rules resume.
        if(++d.assistedTicks>45*hz || simd_dot(direction(p.heading),c.road.forward)<.45f) {
            handBack();
            return;
        }
        if(e.pitPhase==PitPhase::approach && s>=PitLane::entry) {
            if(excursions_[id].lap) settleExcursion(id,ticks_*FixedClock::period);
            d.entryOffset=c.offset;
            e.pitPhase=PitPhase::lane;
        }
        if(e.pitPhase==PitPhase::lane) {
            // Allocate the furthest open stall in arrival order. Assign
            // once so a moving queue never drags a stopped car forward.
            if(d.box==PitLane::boxes && s>=PitLane::entry+6) {
                unsigned free=0;
                for(unsigned j=0;j<fieldSize;++j) {
                    if(j==id || drivers_[j].box==PitLane::boxes) continue;
                    free=std::max(free,drivers_[j].box+1);
                }
                if(free<PitLane::boxes) d.box=free;
            }
            if(d.box<PitLane::boxes && s>=PitLane::box(d.box)-.82f && p.groundSpeed()<.01f &&
               std::abs(c.offset-lane.center(c.road))<1.26f) {
                float fill=spec(vehicle.model()).electric()?4.f*(1-p.battery):.12f*(48-p.fuelL);
                d.pitTicks=unsigned((pitDuration+fill)*hz);
                e.serviceTotal=e.serviceLeft=double(d.pitTicks)/hz;
                e.inPit=true;
                e.pitPhase=PitPhase::stopped;
                if(id) trails_[id-1].clear();
            }
        }
        if(e.pitPhase==PitPhase::exit && s>=PitLane::blend) e.pitPhase=PitPhase::merge;
        if(e.pitPhase==PitPhase::merge && s>=PitLane::release) handBack();
        return;
    }

    if(e.stopLap && e.lap>=e.stopLap) e.callPit=true;
    if(id && e.lap<rules_.laps && !e.callPit && (ticks_+id)%stride==0) {
        bool flat=p.damage.punctured(0) || p.damage.punctured(1) ||
                  p.damage.punctured(2) || p.damage.punctured(3);
        auto energy=d.stint.estimate(vehicle,e.progress,length,length*e.lap,length*(e.lap+1));
        bool worn=p.worstWear()>(e.stops?.87f:.64f);
        bool opportunity=!e.stops && yellowTicks_ && pilotStyles[id].pit!=PitPlan::late;
        // Reassess a second stop near the fork if slicks will still be
        // unsafe after service. Do not chase every short passing shower.
        bool downpour=e.compound==Compound::soft && vehicle.film()>.62f && expectedFilm_>.66f &&
                      e.lap*length-e.progress<850.f && length*(rules_.laps-e.lap)>3600.f;
        if(flat || worn || opportunity || energy.shortOfTarget() || downpour) e.callPit=true;
    }
    if(!e.callPit || e.progress<.5f*length || p.speed<.5f || s>PitLane::entry ||
       simd_dot(direction(p.heading),c.road.forward)<.86f) return;
    float distance=PitLane::entry-s;
    // The approach is longer at Spa. An impossibly late request carries
    // over to the next lap instead of snapping to a halt from top speed.
    if(distance>std::clamp((square(p.speed)-square(PitLane::speed))/9.f+24.f,68.f,410.f)
       || square(p.speed)>square(20.f)+(distance+12)*14.f) return;
    e.pitPhase=PitPhase::approach;
    d.offset=c.offset;
    d.tactics={};
    d.assistedTicks=0;
    plan(id);
}

Controls Race::pitInput(unsigned id) {
    auto& e=entries_[id];
    auto& d=drivers_[id];
    if(e.pitPhase==PitPhase::approach) {
        if(d.assistedTicks && (ticks_+id)%stride==0) plan(id);
        auto result=drive(id);
        result.pitAssist=true;
        return result;
    }
    auto& vehicle=*cars_[id];
    const auto& p=vehicle.state();
    const auto& c=vehicle.contact();
    const PitLane lane(track_);
    float s=std::remainder(e.station,track_.length());
    float speed=std::max(0.f,p.speed);
    float target=PitLane::speed;
    float clearance=1000;
    if(e.pitPhase==PitPhase::lane)
        clearance=(d.box<PitLane::boxes?PitLane::box(d.box):PitLane::limit)-s;
    bool yield=false;
    for(unsigned j=0;j<fieldSize;++j) {
        if(j==id || (!j && entries_[0].crossing)) continue;
        auto& other=*cars_[j];
        float gap=std::remainder(other.contact().road.distance-e.station,track_.length());
        float side=lane.side*other.contact().offset;
        if(gap>0 && gap<65 && (entries_[j].pitPhase>=PitPhase::approach ||
            std::abs(c.offset-other.contact().offset)<2.55f)) {
            float free=gap-6.56f;
            float v=std::max(0.f,other.state().speed);
            target=std::min(target,v+std::max(-5.f,free*.90f));
            if(v<.5f) clearance=std::min(clearance,free);
        }
        // Give cars approaching on this side priority over the merge.
        if(e.pitPhase==PitPhase::exit && !entries_[j].assisted() && side>1.5f && gap<8.f
           && gap> -8.f-2.65f*std::max(0.f,other.state().speed-speed)
           && other.state().speed>speed+1) yield=true;
    }
    if(yield) clearance=std::min(clearance,PitLane::blend-3.f-s);
    float lead=std::clamp(3.6f+.52f*speed,3.6f,13.f);
    Station ahead=track_.at(e.station+lead);
    float offset=lane.path(ahead,yield?std::min(s+lead,PitLane::blend):s+lead,d.entryOffset);
    V2 rel=ahead.at(offset)-p.position;
    float k=2*simd_dot(rel,rightOf(direction(p.heading)))/std::max(1.f,simd_length_squared(rel));
    float angle=std::atan((Vehicle::front+Vehicle::rear)*k)+.12f*(k*speed-p.yawRate);
    if(e.pitPhase==PitPhase::merge) target+=.12f*(s-PitLane::blend);
    target=std::min(target,std::sqrt(std::max(0.f,6.4f*clearance)));
    float error=target-speed;
    return {.throttle=std::min(.76f,saturate(error*.66f)),
            .brake=clearance<.28f?1.f:saturate(-error*.77f),
            .steer=std::clamp(angle/Vehicle::steeringLock(p,angle),-1.f,1.f),.pitAssist=true};
}
}
