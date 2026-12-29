#include "Duel.hpp"
#include "sim/TrackLimits.hpp"
#include <stdexcept>

namespace autodromo::online {
Duel::Duel(const Track& road,Category card)
    :road_(road),cars_{Vehicle(road,card.car),Vehicle(road,card.car)} {
    if(road.id()!=card.circuit) throw std::invalid_argument("Circuito de duelo incorrecto");
    for(unsigned i=0;i<2;++i) {
        auto& v=cars_[i];
        v.setWeather(card.weather);
        v.setAids(card.aids());
        v.reset(-18.f,i?2.34f:-2.34f);
        state_.drivers[i].pose=v.state();
    }
}
void Duel::fault(unsigned id,unsigned seconds,int points) {
    auto& r=state_.drivers[id];
    r.penalty=std::min(3600.f,r.penalty+float(seconds));
    r.conduct=std::max(-90,r.conduct-points);
}
void Duel::score(unsigned id) {
    auto& r=state_.drivers[id];
    if(r.complete()) return;
    auto& d=driver_[id];
    auto& v=cars_[id];
    r.pose=v.state();
    auto& p=r.pose;
    float lap=road_.length(),s=v.contact().road.distance;
    float advance=std::remainder(s-r.metres,lap);
    if(std::abs(advance)>2 || p.damage.wrecked()) {
        r.retired=true;
        return;
    }
    if(beyondTrackLimits(road_,s,p)) {
        if(++d.outside==hz/4) fault(id,3,4);
        if(d.outside>hz/4 && d.outside%hz==0) fault(id,2,1);
    } else d.outside=0;
    d.backtracking=std::max(0.f,d.backtracking-advance);
    if(d.backtracking>15 && !d.missed) {
        fault(id,4,5);
        d.missed=true;
    }
    if(d.backtracking<=0) d.missed=false;
    if(d.backtracking>70) {withdraw(id);return;}
    float old=r.metres;
    r.metres=s+lap*std::round((old-s)/lap);
    if(r.metres>=100.f) distanceGate_|=1u<<id;
    if(old<lap && r.metres>=lap && advance>0) {
        float fraction=saturate((lap-old)/advance);
        r.finish=(state_.tick+fraction)/hz+r.penalty;
        if(!r.penalty) r.conduct+=4;
    }
}
void Duel::decide() {
    auto& a=state_.drivers[0];
    auto& b=state_.drivers[1];
    if(state_.tick>=hz*900 || (a.finish && float(state_.tick)/hz>a.finish+30) ||
       (b.finish && float(state_.tick)/hz>b.finish+30)) {
        for(unsigned i=0;i<2;++i) if(!state_.drivers[i].complete()) {
            state_.drivers[i].retired=true;
            fault(i,0,3);
        }
    }
    if(a.forfeit || b.forfeit) {
        state_.complete=true;
        state_.winner=a.forfeit==b.forfeit?-1:int(a.forfeit);
    } else if(a.complete() && b.complete()) {
        state_.complete=true;
        if(a.finish && b.finish) {
            if(std::abs(a.finish-b.finish)>.001f) state_.winner=int(b.finish<a.finish);
        } else if(a.finish || b.finish) state_.winner=int(b.finish>0);
    }
}
void Duel::withdraw(unsigned id) {
    if(id<2) disconnect(1u<<id);
}
void Duel::disconnect(unsigned mask) {
    if(!mask || mask>3 || state_.complete) return;
    // Adjudicate one timeout observation atomically. Two simultaneous
    // losses must never turn the second grid slot into a free win.
    for(unsigned i=0;i<2;++i) {
        auto& d=state_.drivers[i];
        if(!(mask&(1u<<i)) || d.complete()) continue;
        d.retired=d.forfeit=true;
        fault(i,0,10);
    }
    decide();
}
void Duel::step(const std::array<Command,2>& commands) {
    if(state_.complete) return;
    const bool pair=!state_.drivers[0].complete() && !state_.drivers[1].complete();
    for(unsigned id=0;id<2;++id) {
        auto& d=driver_[id];
        auto& v=cars_[id];
        const auto& input=commands[id];
        auto& entry=state_.drivers[id];
        if(entry.complete()) continue;
        auto& other=state_.drivers[1-id];
        if(input.recover && !d.resetHeld && state_.tick>d.lastReset+hz*3 &&
           (!pair || std::abs(std::remainder(entry.metres-other.metres,road_.length()))>15.f)) {
            v.recover(entry.metres);
            d.input.reset();
            d.lastReset=state_.tick;
            fault(id,5,2);
        }
        d.resetHeld=input.recover;
        auto bounded=[](float x,float min=0.f){return std::isfinite(x)?std::clamp(x,min,1.f):0.f;};
        Controls pedals{bounded(input.controls.throttle),bounded(input.controls.brake),
                        bounded(input.controls.steer,-1),input.controls.reverse,input.controls.handbrake};
        pedals.rack=input.controls.rack;
        auto keys=input.keys;
        keys.direction=std::clamp(keys.direction,-1,1);
        AeroWake wake{};
        if(pair) wake.include(entry.pose,other.pose);
        v.step(d.input.apply(pedals,keys,v.state()),wake);
    }
    if(pair && cars_[0].resolveContact(cars_[1])) {
        // Penalize the closing car only when relative placement and
        // closing speed establish a rear impact. Never punish incidental
        // door-to-door contact by assuming one driver was at fault.
        if(contacts_.begin(state_.tick)) {
            const auto& a=state_.drivers[0].pose;
            const auto& b=state_.drivers[1].pose;
            float ahead=simd_dot(b.position-a.position,direction(a.heading));
            float closing=a.speed-b.speed;
            if(simd_dot(direction(a.heading),direction(b.heading))>.82f &&
               std::abs(ahead)>2.3f && std::abs(closing)>3.6f && ahead*closing>0)
                fault(ahead>0?0:1,2,6);
        }
    }
    score(0);score(1);
    ++state_.tick;
    decide();
}
}
