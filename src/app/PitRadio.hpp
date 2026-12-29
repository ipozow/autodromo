#pragma once
#include "render/View.hpp"

namespace autodromo {
// Only the driver's current sensors, timing screen and the same 35 s
// forecast used on the pit board. This never reads the AI's intended line.
class PitRadio {
    std::uint32_t serial_{};
    struct State {
        RadioNote note{};
        float last{-1},sideSince{},nextInfo{},forecastAt{},gapSince{};
        unsigned side{},candidate{},lap{},turn{};
        double penalty{};
        bool local{},pit{},flat{},wear{},energy{},critical{},service{},reminded{};
    } s;
    static unsigned overlap(const Request& r,unsigned held) {
        V2 forward=direction(r.pose.heading);
        unsigned mask=0;
        for(unsigned i=0;i<rivals;++i) {
            auto& other=r.race.entries[i+1];
            if(!r.race.onTrack(i+1) || other.inPit || other.retired || other.crossing) continue;
            auto& car=r.race.opponents[i];
            if(std::abs(car.height-r.pose.height)>1.85f) continue;
            V2 delta=car.position-r.pose.position;
            float x=simd_dot(delta,rightOf(forward)),z=simd_dot(delta,forward);
            unsigned bit=x<0?1:2;
            float pad=held&bit?.43f:0;
            if(std::abs(x)<1.12f || std::abs(x)>4.5f+pad || z<-4.65f-pad || z>3.87f+pad) continue;
            mask|=bit;
        }
        return mask;
    }
    RadioNote say(Call call,float time) {
        if(!++serial_) ++serial_;
        s.note={call,serial_,0};
        s.nextInfo=time+s.note.duration()+.84f;
        return s.note;
    }
public:
    void reset() {s={};}
    RadioNote update(const Request& r,bool backstage=false) {
        const auto& race=r.race;
        const auto& pit=race.entries[0];
        const float t=r.time;
        if(t<s.last || (s.last>=0 && t-s.last>1)) reset();
        if(backstage || !r.teamRadio || r.paused || r.finished() || r.lesson.turn || r.tv.active ||
           r.photo.active || r.inspecting || r.garage || r.sheet || r.duel.delayed ||
           race.pending() || race.countdown() || race.qualifying() || r.pose.tumble.active) {
            s.note={};
            s.last=t;
            return {};
        }
        if(s.last>=0) s.note.age+=t-s.last;
        s.last=t;
        if(!race.active()) {
            auto& lap=r.trial;
            if(lap.phase==TrialPhase::timed && !lap.wrongWay && lap.brakeTurn && lap.brakeIn>=0 &&
               r.pose.speed>9.f && lap.mode!=GhostMode::hidden && r.pose.brake<.22f &&
               lap.brakeIn<=r.pose.speed*.42f && (s.turn!=lap.brakeTurn || s.lap!=lap.lap)) {
                s.turn=lap.brakeTurn;
                s.lap=lap.lap;
                return say(Call::brake,t);
            }
            return s.note;
        }
        if(pit.assisted()) {
            s.service=true;
            s.note={};
            s.side=s.candidate=0;
            s.pit=s.flat=s.wear=s.critical=s.energy=false;
            return {};
        }
        bool leaving=s.service;
        s.service=false;
        if(!s.lap) {
            s.lap=pit.lap;
            s.penalty=pit.penalty;
        }
        bool running=race.seconds>.55 && !race.wrongWay && r.pose.speed>4.f;
        unsigned side=running?overlap(r,s.side):0;
        if(side!=s.candidate) {s.candidate=side;s.sideSince=t;}
        // Quick entry. Hold an occupied side through a minor separation.
        // Never infer a clear lane from a rival being passed in the order.
        if(!running) {
            s.side=s.candidate=0;
            if(s.note.side() || s.note.call==Call::clear) s.note={};
        } else if(side!=s.side && t-s.sideSince>=(side&~s.side?.068f:.47f)) {
            s.side=side;
            s.reminded=false;
            s.gapSince=t;
            if(side) return say(side==3?Call::between:side==1?Call::left:Call::right,t);
            if(s.note.side()) return say(Call::clear,t);
        } else if(!side && s.note.call==Call::clear && !s.note.visible()) s.note={};
        if(side && s.note.call==Call::clear) s.note={};
        if(race.localYellow!=s.local) {
            s.local=race.localYellow;
            if(s.local) return say(Call::caution,t);
            if(!s.side && !race.yellow) return say(Call::green,t);
            if(s.note.call==Call::caution) s.note={};
        }
        if(leaving && !s.side) return say(Call::release,t);
        if(s.side && side==s.side && !s.reminded && t-s.gapSince>5 && t>s.nextInfo) {
            s.reminded=true;
            return say(side==3?Call::between:side==1?Call::left:Call::right,t);
        }
        if(s.note.call==Call::box && !pit.callPit) s.note={};
        if(!pit.callPit) s.pit=false;
        if(t<s.nextInfo || s.side || !running || race.seconds<3 || race.localYellow) return s.note;
        if(pit.penalty>s.penalty) {
            s.penalty=pit.penalty;
            return say(Call::penalty,t);
        }
        if(r.session.weekend.strategy && !r.duel.active) {
            if(!s.flat) for(unsigned i=0;i<4;++i) if(r.pose.damage.punctured(i)) {
                s.flat=true;
                return say(Call::flat,t);
            }
            if(!s.critical && race.range.critical()) {
                s.critical=true;
                return say(Call::save,t);
            }
            // Confirm a requested or automatic stop once after the first
            // half lap. Do not call a driver into the pits off the grid.
            if(pit.callPit && !s.pit && (pit.lap>1 || race.seconds>19)) {
                s.pit=true;
                return say(Call::box,t);
            }
            if(!s.energy && !pit.callPit && race.range.shortOfTarget()) {
                s.energy=true;
                return say(Call::energy,t);
            }
            if(!s.wear && !pit.callPit && r.pose.worstWear()>.75f) {
                s.wear=true;
                return say(Call::wear,t);
            }
        }
        if(s.lap!=pit.lap) {
            s.lap=pit.lap;
            if(pit.lap==race.laps) return say(Call::finalLap,t);
        }
        if(r.session.changing() && t>=s.forecastAt) {
            float now=r.climate().film;
            s.forecastAt=t+.75f;
            bool wet=now<.33f && race.expectedFilm>.55f;
            bool drying=now>.46f && race.expectedFilm<.23f;
            if(wet || drying) {
                s.forecastAt=t+38.f;
                return say(wet?Call::wet:Call::drying,t);
            }
        }
        return s.note;
    }
};
}
