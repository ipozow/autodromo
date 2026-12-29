#include "DuelSession.hpp"

namespace autodromo {
DuelSession::DuelSession(const Options& opt)
    :client_({opt.server,opt.records,opt.resources,{opt.driver,opt.view.car,opt.circuit,
              opt.session.weather,opt.session.aids},opt.driverName},opt.access) {}
void DuelSession::brake() {client_.send({.controls={0,1}});}
void DuelSession::frame(Request& req,const Track& track,RivalTrails& traffic,online::Command input) {
    auto net=client_.read();
    auto& hud=req.duel;
    auto& s=net.race;
    auto seat=net.seat;
    auto& mine=s.drivers[seat];
    auto& other=s.drivers[1-seat];
    hud.active=true;
    hud.rival=net.opponent;
    hud.invitation=net.invitation;
    hud.joined=net.joined;
    hud.rating=net.rating;
    hud.skill=net.skill;
    hud.opponentSkill=net.opponentSkill;
    hud.change=net.change;
    hud.eligible=net.eligible;
    hud.delayed=net.retrying || (!hud.rival.empty() && net.age>.35f);
    hud.error=net.error;
    hud.finished=s.complete;
    hud.ping=net.pingMs;
    hud.forfeit=mine.forfeit;
    hud.opponentLeft=other.forfeit;
    hud.conduct=mine.conduct;
    hud.outcome=s.winner<0?0:s.winner==int(seat)?1:-1;
    if(hud.finished || !hud.error.empty()) hud.leaving=false;
    if(hud.dialog() || mine.complete()) brake();
    else client_.send(input);

    auto& field=req.race;
    field={};
    bool live=net.joined && !hud.rival.empty();
    field.participants=live?2:1;
    field.phase=s.tick?RacePhase::racing:RacePhase::countdown;
    field.laps=1;
    field.seconds=s.tick?double(s.tick)/FixedClock::hz:-double(net.countdown);
    bool ahead=other.retired || (mine.finish && (!other.finish || mine.finish<=other.finish)) ||
               (!mine.retired && !other.finish && mine.metres>=other.metres);
    field.position=ahead?1:2;
    field.order[0]=!ahead;
    field.order[1]=ahead;
    req.steps=s.tick-lastTick_;
    req.time=float(std::max(0.,field.seconds));
    if(!net.joined) {
        // Populate the grid before the first round trip without starting
        // a second simulation or advancing a local lap clock.
        if(!req.pose.heading && !simd_length_squared(req.pose.position)) {
            Vehicle grid(track,req.car);
            grid.reset(-18.f,-2.34f);
            req.pose=grid.state();
        }
        return;
    }
    req.pose=mine.pose;
    field.opponents[0]=other.pose;
    constexpr unsigned stride=FixedClock::hz/TireTrail::hz;
    bool sample=lastTick_/stride!=s.tick/stride;
    for(unsigned i=0;i<field.participants;++i) {
        auto& d=i?other:mine;
        auto& e=field.entries[i];
        e.model=req.car;
        e.progress=d.metres;
        e.station=std::fmod(d.metres+track.length(),track.length());
        e.finish=d.finish;
        e.penalty=d.penalty;
        e.retired=d.retired;
        if(sample) {
            int hint=int(e.station/track.spacing());
            float film=wetness(req.session.weather);
            if(req.steps>=stride*5) {tires_[i].clear();marks_.interrupt(i);}
            tires_[i].push(d.pose,track,hint,film);
            marks_.trace(i,track,hint,d.pose,film,req.time);
        }
    }
    if(sample && live && req.session.weather!=Weather::dry)
        spray_.push(SprayMeter::measure(req.pose,req.car,std::span(tires_).subspan(1)));
    field.spray=spray_.sample(s.tick);
    req.trail=tires_[0].snapshot(0);
    req.rubber=marks_.snapshot();
    traffic[0]=tires_[1].snapshot(0);
    req.traffic=live?&traffic:nullptr;
    if(live && !hud.hasReplay) {
        tape_.duel(req.pose,field,tires_,s.tick,s.complete);
        hud.hasReplay=s.complete && tape_.duration()>=.08;
    }
    lastTick_=s.tick;
}
}
