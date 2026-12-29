#include "Race.hpp"
#include "TrackLimits.hpp"
#include "Tire.hpp"
#include <numeric>
#include <stdexcept>

namespace autodromo {
namespace {
constexpr unsigned decisionStride=FixedClock::hz/30;
constexpr int trailStride=FixedClock::hz/TireTrail::hz;
static_assert(FixedClock::hz%TireTrail::hz==0 && FixedClock::hz%30==0);
float lookAhead(float u) {return std::min(3.42f+.765f*u,5.84f+.58f*u);}
}

Race::Race(const Track& t,Vehicle& player,SessionConfig rules):track_(t),rules_(rules),waterLine_(t.length()),line_(t) {
    if(!rules.racing() || rules.level>=driverSkills.size() || (rules.laps!=1 && rules.laps!=3 && rules.laps!=5))
        throw std::invalid_argument("Configuración de carrera no válida");
    crossings_.resize(1+size_t(t.length()*rules.laps/intervalSpacing));
    auto grid=startingGrid(t.id());
    expectedFilm_=rules.climate(35).film;
    qualifying_=rules.weekend.qualifying;
    if(qualifying_) ticks_=0;
    bots_.reserve(rivals);
    cars_[0]=&player;
    // A mixed race includes every model and at least one direct rival
    // in the player's car. There is no power correction.
    constexpr std::array<int,rivals> rotation{1,0,-1,2,1};
    for(unsigned i=1;i<fieldSize;++i) {
        auto model=rules.weekend.byClass?classRival(player.model(),i,rules.setup):rules.mixed?cycleCar(player.model(),rotation[i-1]):player.model();
        cars_[i]=&bots_.emplace_back(t,model);
    }
    for(unsigned i=0;i<fieldSize;++i) {
        auto d=grid.station(slots_[i]),x=grid.offset(slots_[i]);
        auto model=cars_[i]->model();
        entries_[i].model=model;
        if(!i) player.setSetup(rules.setup);
        auto index=profileIndex(i);
        if(limits_[index].empty()) {
            const auto& setup=cars_[i]->setup();
            auto profile=[&](Weather w,DriverSkill skill) {
                std::vector<RacingLine::Pace> speeds;
                line_.plan(speeds,model,skill,w,
                           {setup.grip(),1,setup.downforce(),setup.drag()});
                return speeds;
            };
            auto skill=driverSkills[rules_.level];
            limits_[index]=profile(rules.changing()?Weather::dry:rules.weather,skill);
            if(rules.changing()) {
                rainLimits_[index]=profile(Weather::rain,skill);
                stormLimits_[index]=profile(Weather::storm,skill);
            }
            // A clear, dry flying lap can use a larger fraction of the
            // longitudinal and lateral budgets. The car, available grip,
            // controls and braking envelope solver remain identical.
            if(qualifying_ && rules.level==2 && rules.weather==Weather::dry) {
                skill.corner=.92f;
                skill.braking=1.f;
                qualifyingLimits_[index]=profile(Weather::dry,skill);
            }
        }
        cars_[i]->setWeather(rules.weather);
        bool wet=rules.weather!=Weather::dry;
        cars_[i]->setAids(i?DrivingAids{.traction=wet,.abs=wet}:rules.aids);
        position(i,qualifying_?-230.f:d,qualifying_?0.f:x);
    }
    for(unsigned i=1;i<fieldSize;++i) plan(i);
}

void Race::plan(unsigned id) {
    auto& d=drivers_[id];
    auto& self=*cars_[id];
    auto& here=self.contact();
    float s=here.road.distance,u=std::max(0.f,self.state().speed),x=here.offset;
    auto index=profileIndex(id);
    const float wet=self.film();
    auto limit=[&](float ahead) {
        if(qualifying_ && !wet && !qualifyingLimits_[index].empty())
            return line_.at(qualifyingLimits_[index],s+ahead);
        // Blend precomputed braking profiles across the wetness interval.
        // Keep identical dry/wet behaviour in a fixed-condition race.
        if(!rules_.changing() || !wet) return line_.at(limits_[index],s+ahead);
        constexpr float rain=wetness(Weather::rain);
        bool deep=wet>rain;
        auto a=line_.at(deep?rainLimits_[index]:limits_[index],s+ahead);
        auto b=line_.at(deep?stormLimits_[index]:rainLimits_[index],s+ahead);
        float t=deep?(wet-rain)/(1-rain):wet/rain;
        return RacingLine::Pace{std::lerp(a.free,b.free,t),std::lerp(a.traffic,b.traffic,t)};
    };
    float ahead=std::clamp(3.50f+u*.211f,3.5f,14.7f);
    auto v0=limit(0),v1=limit(ahead),v2=limit(.5f*ahead);
    // The same measured patch state that limits force also informs the
    // driver's target speed. Keep planning out of the 240 Hz contact loop.
    float patchCapacity=1.25f;
    const auto& setup=self.setup();
    for(auto& wheel:self.state().wheels) {
        float grip=Tread::friction(setup.compound,wet,wheel.tireC)*
                   TireLife::grip(wheel.wear,wheel.kPa)*WheelHeat::grip(wheel.tireC);
        patchCapacity=std::min(patchCapacity,grip);
    }
    d.grip=patchCapacity*setup.grip();
    float factor=std::lerp(1.f,entrants[id].pace,.83f)*std::sqrt(patchCapacity);
    float speed=std::min({v0.free,v1.free,v2.free})*factor;
    float traffic=std::min({v0.traffic,v1.traffic,v2.traffic})*factor;
    float reach=lookAhead(u);
    auto target=track_.at(s+reach),following=track_.at(s+reach*2);
    float width=std::min({here.road.width,target.width,following.width});
    float room=std::min(3.78f,width-2.38f);
    bool start=!qualifying_ && ticks_<FixedClock::hz*2;
    bool finished=entries_[id].crossing && ticks_*FixedClock::period>entries_[id].crossing+2;
    float desired=start?startingGrid(track_.id()).offset(slots_[id]):line_.at(s+reach).offset;
    if(finished) speed=std::min(speed,35.f);

    std::array<Rival,rivals> others;
    unsigned count=0;
    constexpr float lateralHorizon=.78f;
    float brakingLimit=100;
    bool reservePitLane=false;
    auto velocity=[](const Vehicle& v) {
        auto& p=v.state();
        auto axis=direction(p.heading);
        V2 travel=axis*p.speed+rightOf(axis)*p.lateral;
        auto tangent=v.contact().road.forward;
        return V2{simd_dot(travel,tangent),simd_dot(travel,rightOf(tangent))};
    };
    for(unsigned j=0;j<fieldSize;++j) {
        if(qualifying_ || j==id || entries_[j].inPit || (!j && entries_[0].crossing)) continue;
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
        // The pit lane forks away from the racing line. A pass on its
        // outer side would cross the entering driver's path. Make room
        // before the fork and queue cars going to the same boxes.
        if(entries_[j].assisted() && entries_[j].pitPhase<=PitPhase::lane &&
           gap>0 && gap<46 && s>track_.length()-215.f) {
            if(entries_[id].assisted()) {
                brakingLimit=std::min(brakingLimit,travel.x+std::max(-4.f,.76f*(gap-7.8f)));
            } else if(PitLane(track_).side*rival.offset<here.road.width+.16f) {
                reservePitLane=true;
                if(PitLane(track_).side*(x-rival.offset)>-2.86f && gap>4.6f)
                    brakingLimit=std::min(brakingLimit,travel.x+std::max(-3.f,.58f*(gap-8.f)));
            }
        }
        // In the wet, leave a response interval behind a braking car in
        // our lane. Close at most the spare distance over the next second.
        if(!start && wet>0 && gap>0 && gap<2*Vehicle::halfLength+.5f*u && v.state().brake>.1f &&
           travel.x>5 && travel.x<u && std::abs(x-rival.offset)<2*Vehicle::halfWidth+rival.extraWidth) {
            float available=gap-2*Vehicle::halfLength-.32f*wet*u;
            brakingLimit=std::min(brakingLimit,travel.x+std::max(0.f,available));
        }
        // An overlapping rival might stay near the centre instead of
        // sharing the road equally. Yield some of our normal kerb buffer
        // only while squeezed, leaving clearance to the road edge.
        if(!start && std::abs(gap)<5.8f && std::abs(x-rival.offset)>1.f) {
            float side=x>rival.offset?1.f:-1.f;
            float clearance=2.52f+rival.extraWidth;
            float need=side*rival.offset+clearance;
            // An inside car can still be drifting out under braking. Allow
            // the outside car to hold its line until that drift subsides.
            float hold=std::min(side*x,side*rival.predict(lateralHorizon)+clearance);
            room=std::max(room,std::min(std::max(need,hold),width-1.57f));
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
    if(rules_.weekend.stewards && id && !qualifying_) {
        aggression=saturate(aggression+pilotStyles[id].attack);
        personality(id,desired,speed,count?1.f:0.f);
    }
    if(nearYellow(id)) {
        aggression=0;
        speed=std::min(speed,21.f);
        // Stay behind cars obeying the local caution. A stationary car
        // and the actual incident must still be avoidable.
        for(unsigned j=0;j<count;++j) {
            auto& other=others[j];
            if(other.id!=culprit_ && other.gap>0 && other.speed>6)
                speed=std::min(speed,other.speed+std::max(-3.f,(other.gap-8.f)*.35f));
        }
    }
    Approach a{x,u,motion.y,desired,room,std::clamp(turn*square(u)/15.f,-1.f,1.f),aggression,
               std::max(std::abs(here.road.curvature),std::abs(target.curvature)),
               u<=v0.traffic*factor*1.025f+1.2f,start,finished,reservePitLane?PitLane(track_).side:0.f};
    auto choice=d.tactics.decide(a,{others.data(),count});
    // Forecast where the current lateral velocity would take us while
    // changing line. Reduce demand before reaching a kerb at full load.
    float projected=x+lateralHorizon*motion.y;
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
    d.desiredSpeed=std::min({speed*(1-.073f*risk),choice.limit,brakingLimit});
    if(entries_[id].pitPhase==PitPhase::approach) {
        float distance=std::max(0.f,track_.length()-s+PitLane::entry-6.f);
        float stop=std::sqrt(9.f*distance+square(PitLane::speed));
        d.desiredSpeed=std::min(d.desiredSpeed,stop);
        if(distance<64 && !count) d.offset=std::lerp(d.offset,PitLane(track_).side*room,.17f);
    }
}

Controls Race::drive(unsigned id) {
    auto& v=*cars_[id];
    auto& d=drivers_[id];
    auto& skill=driverSkills[rules_.level];
    float delay=entrants[id].reaction*skill.reaction;
    if(!qualifying_ && ticks_<int(delay*FixedClock::hz)) return {.brake=1};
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
    float aero=.6125f*car.downArea*square(u)/car.mass*v.setup().downforce();
    float normal=std::max(.65f*g,g+square(u)*std::min(.00035f,path.crest));
    float transfer=car.cg/base*std::clamp(g*p.longitudinalG+.6125f*car.dragArea*square(u)/car.mass,-3.75f,3.6f);
    float front=normal*frontShare+(.42f+v.setup().tune.aeroShift())*aero-transfer;
    float back=normal+aero-front;
    float grip=Vehicle::weatherGrip(v.film(),Surface::asphalt,u)*d.grip;
    float demand=(square(u)*curve+g*road.bank)/(.956f*car.grip*Track::grip(Surface::asphalt)*grip);
    float frontAngle=std::atanh(std::clamp(demand*frontShare/front,-.89f,.89f))/corneringStiffness(true,v.setup().compound);
    float rearAngle=std::atanh(std::clamp(demand*(1-frontShare)/back,-.86f,.86f))/corneringStiffness(false,v.setup().compound);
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
    if(v.film()>0) {
        // Use pedal feedback as a human driver would. Do not ask the tyres
        // for a full dry stop when they are already close to locking.
        float lock=std::max(-p.wheels[0].slipRatio,-p.wheels[1].slipRatio);
        brake*=std::clamp(1.03f*grip,.35f,1.f)*(1-.54f*saturate((lock-.105f)*8.f));
        float spin=std::min(p.wheels[2].slipRatio,p.wheels[3].slipRatio);
        throttle*=1-.68f*saturate((spin-.12f)*4.f);
    }
    return {throttle,brake,std::clamp(steer,-1.f,1.f)};
}

void Race::checkLimits(unsigned id,float advance,double fraction,bool final) {
    const auto& car=*cars_[id];
    auto& excursion=excursions_[id];
    const auto& p=car.state();
    const auto& road=car.contact().road;
    const double at=(ticks_+(fraction?fraction:1.))*FixedClock::period;
    if(beyondTrackLimits(track_,road.distance,p)) {
        // An inside arc is naturally shorter. Allow its whole legal width,
        // including the lateral reach of a wheel when the car is yawed.
        float yaw=std::abs(simd_dot(direction(p.heading),rightOf(road.forward)));
        float edge=road.width+Track::kerbWidth+tireOverlap+Vehicle::halfAxle+Vehicle::rear*yaw;
        float scale=std::max(0.f,1-edge*std::abs(road.curvature));
        const auto& a=car.previous();
        float distance=simd_length(xz(p.position-a.position,p.height-a.height));
        if(!excursion.lap) excursion.lap=entries_[id].lap;
        auto add=[&](double tick) {
            excursion.saved+=(advance*scale-distance)*float(tick);
            excursion.travel+=distance*float(tick);
            excursion.ticks+=tick;
        };
        if(!fraction) return add(1);
        // Split the physics tick at the timing gate. A continuous
        // excursion keeps its origin and assessment across lap boundaries.
        add(fraction);
        settleExcursion(id,at,final);
        if(!final) add(1.-fraction);
    } else if(excursion.lap) settleExcursion(id,at);
}

void Race::settleExcursion(unsigned id,double at,bool closing) {
    auto& excursion=excursions_[id];
    auto& entry=entries_[id];
    auto& laps=drivers_[id].laps;
    if(excursion.ticks>=FixedClock::hz/2 && excursion.saved>=.75f) {
        if(!excursion.tenths) {
            entry.lastCutAt=at;
            laps[excursion.lap-1].ineligible=true;
            ++entry.cuts;
            if(!id) {
                clean_=false;
                if(!cutAt_) cutAt_=at;
            }
        }
        // The geometric saving omits extra exit speed and the effect on
        // traffic. Apply a one-second minimum and round longer estimates
        // up to a tenth. Use a speed floor for slow recoveries.
        double speed=excursion.travel/(excursion.ticks*FixedClock::period);
        double saved=excursion.saved/std::max(4.,speed);
        unsigned tenths=unsigned(std::max(10.,std::ceil(10*saved)));
        if(tenths>excursion.tenths) {
            // Only the extra saving can increase an existing penalty.
            // Never charge a second minimum at the next gate or re-entry.
            unsigned extra=tenths-excursion.tenths;
            laps[excursion.lap-1].tenths+=extra;
            entry.penalty=(std::round(entry.penalty*10)+extra)/10;
            excursion.tenths=tenths;
        }
    }
    // A short tail after the line leaves the following lap eligible.
    // A second sustained gain on that lap cannot set its fastest time.
    if(excursion.tenths && excursion.ticks-excursion.ticksAtLine>=FixedClock::hz/2 &&
       excursion.saved-excursion.savedAtLine>=.75f) laps[entry.lap-1].ineligible=true;
    if(!closing) {
        excursion.ticksAtLine=excursion.ticks;
        excursion.savedAtLine=excursion.saved;
        return;
    }
    bool crossed=excursion.lap<entry.lap;
    excursion={};
    if(crossed) updateLaps(id);
}

void Race::updateLaps(unsigned id) {
    // A lap with a pending excursion cannot set a provisional best.
    // Rebuild from the fixed set of crossings once the excursion closes.
    auto& e=entries_[id];
    double previous=0;
    e.best=0;
    auto open=excursions_[id].lap;
    const auto& laps=drivers_[id].laps;
    for(unsigned i=0;i<rules_.laps && laps[i].crossing;++i) {
        const auto& lap=laps[i];
        e.last=lap.crossing-previous+lap.tenths/10.;
        previous=lap.crossing;
        if(lap.ineligible || (open && i+1>=open)) continue;
        if(!e.best || e.last<e.best) e.best=e.last;
    }
}

void Race::score(unsigned id) {
    auto& e=entries_[id];
    auto& d=drivers_[id];
    float length=track_.length(),before=e.progress;
    e.station=cars_[id]->contact().road.distance;
    if(e.finish>0 || e.retired) return;
    const auto& p=cars_[id]->state();
    if(p.stranded(e.model) && !p.damage.wrecked()) {
        // Allow momentum across the stripe and a full stop on the box
        // before declaring a retirement. Recovery cannot create energy.
        if(++d.strandedTicks>=2*FixedClock::hz) {
            e.depleted=e.retired=true;
            return;
        }
    } else d.strandedTicks=0;
    if(p.damage.wrecked()) {
        // Let the damaged car coast in view before the results freeze.
        if(id || ++wreckTicks_>=(cars_[id]->state().tumble.active?5:2)*FixedClock::hz) e.retired=true;
        return;
    }
    // Lift the projected station onto the closest lap, including travel in
    // reverse. A second crossing of a previously cleared gate earns nothing.
    const float projected=e.station+std::round((before-e.station)/length)*length;
    auto stamp=[&](float at){return (ticks_+(at-before)/double(projected-before))*FixedClock::period;};
    float after=projected;
    if(id && entries_[0].finish>0 && entries_[0].finish<=(ticks_+1)*FixedClock::period) {
        // Entry 0 is scored first. Freeze the field at its corrected time,
        // even when a rival would finish later in this same 240 Hz tick.
        // Keep the full displacement as the denominator for crossing times.
        double fraction=std::clamp(entries_[0].finish/FixedClock::period-ticks_,0.,1.);
        double progress=std::lerp(double(before),double(projected),fraction);
        after=float(progress);
        // Undo rounding only if this station really belongs to a later
        // instant. Reconstructing the tick fraction can round an exact
        // dead heat to just below the finish line.
        if(after!=before && stamp(after)>entries_[0].finish)
            after=std::nextafter(after,before);
        e.station=wrapped(after,length);
    }
    e.progress=after;
    d.reverseMetres=std::clamp(d.reverseMetres+(before-after),0.f,16.f);
    if(!id && clean_) {
        // The wrong-way warning also covers a spin. Only count powered,
        // controlled retreat for the bonus, including driving ahead into
        // oncoming traffic. Forward travel works the distance back down.
        const auto& road=cars_[0]->contact().road;
        float facing=simd_dot(direction(p.heading),road.forward);
        bool aligned=p.speed*facing< -3.f && std::abs(facing)>.84f;
        bool driving=p.speed*p.gear>0 && p.throttle>.15f && p.brake<.20f;
        bool stable=std::abs(p.yawRate)<.7f && std::abs(p.lateral)<.8f+.15f*std::abs(p.speed);
        if(!stable) controlledRetreat_=0;
        else if(after>=before || (aligned && driving))
            controlledRetreat_=std::max(0.f,controlledRetreat_+(before-after));
        if(controlledRetreat_>30) {
            wrongWayAt_=(ticks_+1)*FixedClock::period;
            clean_=false;
        }
    }
    // One timing point every 10 m, on the unwrapped distance axis. Only
    // forward crossings can update a stamp. Timestamp the fraction of the
    // 240 Hz step that actually reached the marker.
    if(after>=0 && after>before) {
        size_t marker=size_t(after/intervalSpacing);
        float at=marker*intervalSpacing;
        if(at>before && marker<crossings_.size())
            crossings_[marker][id]=float(stamp(at));
    }
    float line=length*e.lap;
    // Preserve an exact full tick when a gate is hit on the boundary.
    // Converting its timestamp back to ticks can round below half a second.
    double fraction=before<line && after>=line?(line-before)/double(projected-before):0;
    bool final=e.lap==rules_.laps;
    if(e.pitPhase<=PitPhase::approach && (fraction || after==projected))
        checkLimits(id,projected-before,fraction,final);
    if(fraction) {
        double crossing=stamp(line);
        if(final && rules_.weekend.required(rules_.laps) && !e.stops) {
            penalty(id,25.);
            e.missedStop=true;
        }
        d.laps[e.lap-1].crossing=crossing;
        updateLaps(id);
        if(final) {
            e.crossing=crossing;
            e.finish=crossing+e.penalty;
            e.progress=line;
        }
        else ++e.lap;
    }
}

void Race::rejoin(unsigned id,double at) {
    auto& e=entries_[id];
    if(ticks_<0 || e.finish || cars_[id]->state().damage.wrecked()) return;
    // Keep the longitudinal gap test independent of the return lane.
    constexpr float clearance=7.f,horizon=2.f;
    const float length=track_.length();
    for(int shift=0;shift<=120;shift+=8) {
        float candidate=e.progress-shift;
        bool free=true;
        float arrival=horizon,approach=0;
        for(unsigned j=0;j<fieldSize;++j) {
            if(id==j || (!j && entries_[0].crossing)) continue;
            float delta=std::remainder(cars_[j]->contact().road.distance-candidate,length);
            float speed=std::max(0.f,cars_[j]->state().speed);
            if(delta<clearance && delta>-clearance-speed*.86f) {free=false;break;}
            // Reserve an exit for a follower that could reach the gap
            // within two seconds and may need more room to stop.
            float gap=-delta-clearance;
            if(delta>=0 || gap>=arrival*speed) continue;
            float decel=9.80665f*Vehicle::weatherGrip(cars_[j]->film(),Surface::asphalt,speed);
            if(square(speed)>2*decel*gap) {
                arrival=gap/speed;
                approach=cars_[j]->contact().offset;
            }
        }
        if(!free) continue;
        float lane=0,station=candidate;
        if(arrival<horizon) {
            // Stay opposite the approaching car's likely path. Give its
            // line at the rejoin more weight than its current lane.
            float path=2*line_.at(candidate).offset+approach;
            float side=path<0?1.f:-1.f;
            auto road=track_.at(candidate);
            lane=side*std::min(4.5f,std::min(road.width,road.boundary(side))-1.57f);
            // Moving sideways on a smooth normal can project slightly
            // forward onto a timing segment. Use score's unwrapped distance
            // and back off a vertex if successive samples project onto it.
            float gain=0;
            for(float margin=.005f;margin<1.f;margin*=2) {
                auto point=track_.at(station);
                float projected=track_.project(point.at(lane)).road.distance;
                gain=projected+std::round((candidate-projected)/length)*length-candidate;
                if(gain<=0) break;
                station-=gain+margin;
            }
            if(gain>0) continue;
        }
        // A recovery can close a shortcut before normal re-entry. Count
        // any distance already returned by moving back into a safe gap.
        if(excursions_[id].ticks) {
            excursions_[id].saved-=float(shift);
            settleExcursion(id,at);
        }
        drivers_[id].laps[e.lap-1].ineligible=true;
        cars_[id]->recover(station,lane);
        if(!id) clean_=false;
        e.station=cars_[id]->contact().road.distance;
        e.progress=candidate;
        drivers_[id].offset=lane;
        drivers_[id].reverseMetres=0;
        drivers_[id].stuck=0;
        drivers_[id].traffic=0;
        drivers_[id].tactics={};
        if(id) {trails_[id-1].clear();++recoveries_;plan(id);}
        return;
    }
}
void Race::recover() {
    if(qualifying_) {entries_[0].invalidTime=drivers_[0].finishedRun=true;return;}
    if(!entries_[0].assisted()) rejoin(0,ticks_*FixedClock::period);
}

bool Race::complete() const {
    if(qualifying_) return false;
    if(entries_[0].retired) return true;
    if(!entries_[0].finish) return false;
    if(ticks_*FixedClock::period>=entries_[0].finish) return true;
    // With no open result, waiting out the clock cannot change the order.
    for(unsigned i=1;i<fieldSize;++i) if(!entries_[i].finish && !entries_[i].retired) return false;
    return true;
}

void Race::demonstrate(const Track& track,Car model,Weather weather,DrivingAids aids,
                       unsigned level,float start,unsigned maxTicks,
                       const std::function<bool(const Vehicle&)>& observe) {
    SessionConfig config;
    config.mode=Discipline::race;
    config.laps=1;
    config.weather=weather;
    config.aids=aids;
    config.level=level;
    config.weekend.qualifying=true;
    Vehicle car(track,model);
    Race instructor(track,car,config);
    instructor.position(0,start,0);
    // Qualifying excludes all traffic. Drive only the reference vehicle.
    for(unsigned i=0;observe(car) && i<maxTicks;++i) {
        car.step(instructor.scriptedInput());
        ++instructor.ticks_;
    }
}

Controls Race::scriptedInput() {
    if(entries_[0].crossing || entries_[0].assisted()) return {};
    if(ticks_%decisionStride==0) plan(0);
    return drive(0);
}
void Race::step(Controls playerInput) {
    if(complete()) return;
    // Run the solo qualifier under identical conditions even when the
    // player skips it and rival laps run at accelerated simulation speed.
    if(qualifying_) return qualify(playerInput);
    if(rules_.changing()) {
        float seconds=++weatherTick_*float(FixedClock::period);
        float film=rules_.climate(seconds).film;
        if(weatherTick_%decisionStride==0) expectedFilm_=rules_.climate(seconds+35).film;
        for(unsigned i=0;i<fieldSize;++i) {
            cars_[i]->setFilm(film);
            if(i) cars_[i]->setAids({.traction=film>.1f,.abs=film>.1f});
        }
    }
    if(ticks_<0) {++ticks_;lastPitButton_=playerInput.pit;return;}
    if(yellowTicks_) --yellowTicks_;
    if(rules_.weekend.strategy && playerInput.pit && !lastPitButton_ && !entries_[0].assisted()) {
        entries_[0].callPit=!entries_[0].callPit;
        entries_[0].stopLap=0;
    }
    lastPitButton_=playerInput.pit;
    if(rules_.weekend.strategy && playerInput.cycleTires && !lastTireButton_ &&
       !entries_[0].inPit && !entries_[0].crossing)
        entries_[0].choice=nextCompound(entries_[0].choice);
    lastTireButton_=playerInput.cycleTires;
    // Hold the player at the physical finish. Only the remaining drivers
    // can change the order during the classification interval.
    unsigned first=entries_[0].crossing?1:0;
    std::array<AeroWake,fieldSize> wakes{};
    if(rules_.weekend.strategy) for(unsigned i=first;i<fieldSize;++i) service(i);
    // All decisions refer to the same positions, before integrating any car.
    for(unsigned i=first;i<fieldSize;++i) {
        auto& d=drivers_[i];
        auto& e=entries_[i];
        if(e.inPit) continue;
        if(e.retired) {d.input={.brake=1};continue;}
        if(e.assisted()) d.input=pitInput(i);
        else if(!i) d.input=playerInput;
        else {
            if((ticks_+i)%decisionStride==0) plan(i);
            d.input=drive(i);
        }
    }
    for(unsigned i=first;i<fieldSize;++i) for(unsigned j=first;j<fieldSize;++j) {
        if(entries_[i].inPit || entries_[j].inPit) continue;
        if(i!=j) wakes[i].include(cars_[i]->state(),cars_[j]->state());
    }
    for(unsigned i=first;i<fieldSize;++i)
        if(!entries_[i].inPit) cars_[i]->step(drivers_[i].input,wakes[i],waterLine_?&waterLine_:nullptr);
    // Clearing one pair can push a car back into a previous neighbor.
    // Revisit only on contact ticks. Count each pair once per tick.
    std::array<unsigned,fieldSize> touched{};
    for(unsigned pass=0;pass<4;++pass) {
        bool overlap=false;
        for(unsigned i=first;i<fieldSize;++i) for(unsigned j=i+1;j<fieldSize;++j) {
            if(entries_[i].inPit || entries_[j].inPit) continue;
            const auto mode=(touched[i]&(1u<<j))?ContactPass::separate:ContactPass::impact;
            if(!cars_[i]->resolveContact(*cars_[j],mode)) continue;
            overlap=true;
            if(mode==ContactPass::separate) continue;
            touched[i]|=1u<<j;
            if(contactLog_[i][j].begin(unsigned(ticks_))) {
                ++contacts_;
                ++entries_[i].incidents;
                ++entries_[j].incidents;
            }
            if(i==0) clean_=false;
        }
        if(!overlap) break;
    }
    if(cars_[0]->state().impact>.15f) clean_=false;
    for(unsigned i=first;i<fieldSize;++i) {
        if(entries_[i].inPit) continue;
        if(rules_.weekend.stewards) steward(i);
        score(i);
    }
    for(unsigned i=1;i<fieldSize;++i) {
        auto& v=*cars_[i];
        auto& d=drivers_[i];
        if(entries_[i].assisted() || entries_[i].retired) continue;
        if(v.state().speed<1.4f || simd_dot(direction(v.state().heading),v.contact().road.forward)<.05f) {
            if(++d.stuck>FixedClock::hz*5 && ticks_%decisionStride==0) rejoin(i,(ticks_+1)*FixedClock::period);
        } else d.stuck=0;
    }
    ++ticks_;
    if(ticks_%trailStride==0) {
        if(cars_[0]->film()>0 || waterLine_) clearWater(first);
        for(unsigned i=0;i<rivals;++i) {
            auto& bot=bots_[i];
            trails_[i].push(bot.state(),track_,bot.contact().segment,bot.film());
        }
        if(!first && cars_[0]->film()>0)
            spray_.push(SprayMeter::measure(cars_[0]->state(),cars_[0]->model(),trails_));
    }
}

void Race::clearWater(unsigned first) {
    if(cars_[0]->film()<=0) {
        waterLine_.reset();
        wetTyres_={};
        return;
    }
    // Publish only after all six cars have used the same surface. The
    // contact signal is resampled by distance, even across timing zero.
    float rain=rules_.climate(weatherTick_*float(FixedClock::period)).rain;
    waterLine_.refill(rain,1.f/TireTrail::hz);
    for(unsigned i=first;i<fieldSize;++i) {
        const auto& car=*cars_[i];
        const auto& p=car.state();
        float speed=p.groundSpeed();
        if(entries_[i].assisted() || entries_[i].retired || p.tumble.active || speed<3.f) {
            wetTyres_[i]={};
            continue;
        }
        auto forward=direction(p.heading),right=rightOf(forward);
        for(unsigned side=0;side<2;++side) {
            auto& prev=wetTyres_[i][side];
            const auto& wheel=p.wheels[side+2];
            if(wheel.surface!=Surface::asphalt || wheel.load<350.f) {prev={};continue;}
            auto axle=Vehicle::wheelOffset(side+2);
            auto mark=track_.project(p.position+axle.y*forward+axle.x*right,car.contact().segment);
            float dose=.303f*saturate((speed-2.f)/23.f)*saturate(wheel.load/2300.f);
            WaterLine::Pass next{mark.road.distance,mark.offset,dose};
            waterLine_.sweep(prev,next);
            prev=next;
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
    r.waterLine=waterLine_;
    r.phase=complete()?RacePhase::classified:ticks_<0?RacePhase::countdown:RacePhase::racing;
    r.seconds=r.complete() && entries_[0].finish?entries_[0].finish:ticks_*FixedClock::period;
    if(qualifying_) {
        r.phase=RacePhase::qualifying;
        r.qualifyingDone=drivers_[0].finishedRun;
        r.formation=!drivers_[0].flyingStart;
        r.qualifyingRemaining=std::max(0.f,420.f-float(r.seconds));
        if(drivers_[0].flyingStart) r.seconds-=drivers_[0].flyingStart;
        if(entries_[0].qualifyingTime) r.seconds=entries_[0].qualifyingTime;
    }
    r.weatherTime=weatherTick_*float(FixedClock::period);
    r.yellow=yellowTicks_>0;
    r.incident=incident_;
    r.culprit=culprit_;
    r.localYellow=nearYellow(0);
    if(r.yellow) r.yellowMetres=std::remainder(incident_-entries_[0].station,track_.length());
    r.laps=rules_.laps;
    r.mixed=rules_.mixed || rules_.weekend.byClass;
    if(cars_[0]->film()>0 && ticks_>0) r.spray=spray_.sample(ticks_);
    r.clean=clean_;
    r.cutAt=cutAt_;
    r.wrongWayAt=wrongWayAt_;
    r.entries=entries_;
    r.wrongWay=drivers_[0].reverseMetres>12;
    const auto& player=r.entries[0];
    const unsigned goal=qualifying_?1:player.callPit?player.lap:player.stopLap?player.stopLap:rules_.laps;
    r.range=drivers_[0].stint.estimate(*cars_[0],player.progress,track_.length(),
                                        player.lap*track_.length(),goal*track_.length());
    r.expectedFilm=expectedFilm_;
    auto gapAtLine=[&](unsigned id,unsigned reference) {
        float first=r.entries[reference].progress,second=r.entries[id].progress;
        float shared=std::min(first,second);
        if(shared<0 || std::abs(first-second)>=track_.length() ||
           drivers_[id].reverseMetres>0 || drivers_[reference].reverseMetres>0) return 0.f;
        auto line=size_t(shared/intervalSpacing);
        if(line>=crossings_.size()) return 0.f;
        const auto& times=crossings_[line];
        // An overtake may have occurred between the timing line and this
        // frame. Fall back to distance until the order has been confirmed.
        float gap=times[id]-times[reference];
        return times[id] && times[reference] && gap*(first-second)>0?gap:0.f;
    };
    for(unsigned j=1;j<fieldSize;++j) {
        r.opponents[j-1]=cars_[j]->state();
        auto& entry=r.entries[j];
        entry.lapsApart=int((entry.progress-player.progress)/track_.length());
        if(!qualifying_) entry.interval=gapAtLine(j,0);
    }
    if(qualifying_) {
        r.order=qualifyingOrder();
        r.position=unsigned(std::find(r.order.begin(),r.order.end(),0)-r.order.begin())+1;
        return r;
    }
    std::iota(r.order.begin(),r.order.end(),0u);
    std::sort(r.order.begin(),r.order.end(),[&](unsigned a,unsigned b) {
        const auto& left=entries_[a];
        const auto& right=entries_[b];
        if(left.retired!=right.retired) return !left.retired;
        if(bool(left.finish)!=bool(right.finish)) return bool(left.finish);
        if(left.finish && left.finish!=right.finish) return left.finish<right.finish;
        if(left.progress!=right.progress) return left.progress>right.progress;
        return slots_[a]<slots_[b];
    });
    r.position=unsigned(std::find(r.order.begin(),r.order.end(),0)-r.order.begin())+1;
    const auto leader=r.order.front();
    for(unsigned j=1;j<fieldSize;++j) {
        auto id=r.order[j];
        auto& entry=r.entries[id];
        if(!entry.retired && !entry.finish) entry.leaderGap=leader?std::max(0.f,gapAtLine(id,leader)):entry.interval;
    }
    return r;
}
RaceView interpolateRace(const RaceView& prev,const RaceView& now,float f) {
    if(!now.active() || now.phase!=prev.phase || now.complete() || now.pending()!=prev.pending()) return now;
    auto result=now;
    result.seconds=std::lerp(prev.seconds,now.seconds,double(f));
    if(f<1) result.waterLine=prev.waterLine;
    result.spray=SpraySample::mix(prev.spray,now.spray,f);
    for(unsigned i=0;i<fieldSize;++i) if(prev.entries[i].inPit && now.entries[i].inPit)
        result.entries[i].serviceLeft=std::lerp(prev.entries[i].serviceLeft,now.entries[i].serviceLeft,double(f));
    if(result.cutAt && result.seconds<result.cutAt) {
        result.clean=prev.clean;
        result.cutAt=prev.cutAt;
    }
    if(result.wrongWayAt && result.seconds<result.wrongWayAt) {
        result.clean=prev.clean;
        result.wrongWayAt=prev.wrongWayAt;
    }
    for(unsigned i=0;i<fieldSize;++i) if(result.entries[i].lastCutAt>result.seconds) {
        result.entries[i].lastCutAt=prev.entries[i].lastCutAt;
        result.entries[i].penalty=prev.entries[i].penalty;
        result.entries[i].cuts=prev.entries[i].cuts;
    }
    for(unsigned i=0;i<rivals;++i) {
        if(simd_distance_squared(prev.opponents[i].position,now.opponents[i].position)<1)
            result.opponents[i]=interpolate(prev.opponents[i],now.opponents[i],f);
    }
    return result;
}
}
