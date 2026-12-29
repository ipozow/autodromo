#include "Racecraft.hpp"
#include "Vehicle.hpp"

namespace autodromo {
namespace {
int side(float x) {return x>0?1:-1;}

// Commit to the inside when there is room. A car already half way past
// cannot swap sides, even if a gap has just opened on the other side.
int passingSide(const Approach& a,const Rival& t,std::span<const Rival> field) {
    if(t.gap<7.9f && std::abs(t.offset-a.offset)>1.24f && t.speed>3.f)
        return side(a.offset-t.offset);
    auto score=[&](int s) {
        float near=t.predict(.48f);
        float space=a.room-s*near;
        if(space<2.58f+t.extraWidth) return -100.f;
        float aim=std::clamp(near+3.15f*s,-a.room,a.room);
        float value=.35f*std::min(5.f,space)-.63f*std::abs(aim-a.offset);
        value+=s*a.turn*(1.f+a.aggression);
        for(const auto& other:field) {
            if(other.id==t.id || other.gap < -9 || other.gap>t.gap+8) continue;
            float lateral=std::abs(aim-other.predict(.6f));
            if(lateral<2.7f) value-=(2.75f-lateral)*(other.gap<7?12.f:2.f);
        }
        return value;
    };
    return score(1)>score(-1)?1:-1;
}

// Project nearby motion into a lane corridor before choosing a speed.
// Cars alongside get space regardless of who holds the racing line.
float reserveSpace(const Approach& a,std::span<const Rival> field,float aim,
                   float horizon,float left,float right) {
    float speed=a.speed;
    float low=left,high=right;
    for(const auto& t:field) {
        float gap=t.gap+(t.speed-speed)*.62f;
        if(speed<5.f && std::abs(t.gap)>4.9f) continue;
        if(std::min(t.gap,gap)>7.15f || std::max(t.gap,gap)<-7.15f || std::abs(t.offset-a.offset)<1.f) continue;
        float near=t.predict(horizon);
        float room=2.96f+.27f*saturate((speed-15.f)/30.f)+t.extraWidth;
        // In a hairpin, heading separation is approximately curvature
        // times gap. Allow for the inside car's outer front corner.
        if(a.tight()) room+=std::min(.78f,Vehicle::halfLength*a.curvature*std::abs(t.gap));
        if(t.offset>a.offset) high=std::min(high,std::max(-a.room,std::min(-1.27f,near-room)));
        else low=std::max(low,std::min(a.room,std::max(1.27f,near+room)));
    }
    return low<=high?std::clamp(aim,low,high):std::clamp(.5f*(low+high),left,right);
}

float followingLimit(const Approach& a,std::span<const Rival> field,float aim,
                     float horizon,bool blockedEdge) {
    float speed=a.speed;
    float limit=100;
    for(const auto& t:field) {
        if(t.gap<=0) continue;
        // Two drivers already contesting a tight corner have priority.
        // Stay in touch while waiting for a two-car-width exit.
        if(!a.start && t.gap>4.9f && t.gap<15.f && speed<26.f && std::abs(a.turn)>.45f) {
            for(const auto& r:field) {
                if(r.id==t.id || r.gap<4.9f || std::abs(r.gap-t.gap)>6.6f ||
                   std::abs(r.offset-t.offset)<1.8f) continue;
                limit=std::min(limit,t.speed+1.3f*(t.gap-6.2f));
            }
        }
        float dx=a.offset-t.offset;
        float future=a.offset+std::clamp(a.drift*.49f,-1.55f,1.55f)-t.predict(.49f);
        float goal=aim-t.predict(horizon);
        if(t.speed>3.f && blockedEdge && t.gap<15.f && t.gap>4.8f) {
            if(std::abs(future)<2.92f || dx*goal<0)
                limit=std::min(limit,t.speed+.94f*(t.gap-7.2f));
        }
        // A car in a spin can sweep across our lane even when its
        // current velocity along the road looks safe.
        if(t.crosswise() && t.gap<36 && std::abs(future)<5.1f)
            limit=std::min(limit,t.speed+.58f*std::max(0.f,t.gap-12.f));
        if(!a.start && (a.tight() || a.room<2.45f) && t.gap>4.2f && t.gap<20 &&
           std::min(std::abs(goal),std::abs(future))<3.12f+t.extraWidth && t.speed>3.f)
            limit=std::min(limit,t.speed+1.13f*(t.gap-6.6f-.067f*speed));
        if(t.speed<1.6f && std::abs(dx)>2.14f+t.extraWidth && std::abs(goal)>2.68f && dx*goal>0) continue;
        if(speed<6.f && std::abs(dx)>3.58f && std::abs(goal)>1.18f && dx*goal>0) continue;
        if(std::abs(dx)>2.28f+t.extraWidth && dx*goal>0 && std::abs(goal)>2.48f+t.extraWidth &&
           dx*future>0 && (std::abs(future)>2.29f+t.extraWidth || std::abs(dx)>3.45f+t.extraWidth)) continue;
        if(t.speed<1.6f && speed<5.f && std::abs(aim-t.offset)>2.45f &&
           (t.gap>5.20f || (dx*future>0 && std::abs(dx)>1.58f && std::abs(future)>2.22f))) {
            limit=std::min(limit,3.6f);
            continue;
        }
        float gap=t.gap-5.38f-(.17f-.122f*a.aggression)*speed;
        float approach=std::sqrt(square(std::max(0.f,t.speed))+(18.f+4.2f*a.aggression)*std::max(0.f,gap));
        float follow=t.speed+1.37f*gap;
        limit=std::min({limit,approach,follow});
        if(t.gap<5.5f && std::abs(dx)<2.18f && std::abs(future)<2.28f) limit=std::min(limit,t.speed*.72f);
    }
    return std::max(0.f,limit);
}
}

Racecraft::Decision Racecraft::decide(const Approach& a,std::span<const Rival> field) {
    const Rival *lead=nullptr,*threat=nullptr,*target=nullptr,*obstacle=nullptr;
    float speed=a.speed,ideal=a.line;
    float horizon=.49f+.54f*saturate((speed-26.f)/29.f);
    float left=-a.room,right=a.room;
    float attack=6.4f+(.067f+.052f*a.aggression)*speed;
    for(const auto& t:field) {
        if(t.id==target_) target=&t;
        if((t.speed<1.6f || t.crosswise()) && t.gap> -5.f && t.gap<std::max(18.f,speed*2.80f)) {
            bool inPath=t.crosswise() || std::abs(a.offset-t.offset)<2.63f ||
                        (!a.start && std::abs(ideal-t.offset)<3.f);
            if(inPath && t.gap>0 && (!obstacle || t.gap<obstacle->gap)) obstacle=&t;
            // Reserve the blocked edge for every car in a passing group.
            // A driver in the second row must leave the first one an exit.
            if(!a.start && std::abs(t.offset)>1.65f) {
                if(t.offset<0) left=std::max(left,t.offset+3.05f);
                else right=std::min(right,t.offset-3.05f);
            }
        }
        float closing=speed-t.speed;
        float reach=attack+std::max(0.f,t.closing)*(1.14f+.57f*a.aggression);
        if(t.gap>.1f && t.gap<reach && (!lead || t.gap<lead->gap)) lead=&t;
        if(t.gap < -6.8f && t.gap> -attack-std::max(0.f,-closing)*1.04f &&
           closing<-.55f && (!threat || t.gap>threat->gap)) threat=&t;
    }
    if(cooldown_) --cooldown_;
    if(hold_) --hold_;
    bool defending=action_==Action::defend;
    if(!target || !hold_ || (action_==Action::avoid && target->speed>3.f && !target->crosswise()) ||
       target->gap < (defending?-30.f:-7.f) ||
       target->gap>attack+8+std::max(0.f,speed-target->speed)*1.8f) {
        if(defending) cooldown_=105;
        action_=Action::line;
        hold_=0;
    }
    // The countdown is followed by staggered launches. At low speed a
    // stopped car in our lane needs priority over a conventional pass.
    if(obstacle && (!a.start || speed>1.24f) && (action_!=Action::avoid || obstacle!=target)) {
        target=obstacle;
        target_=target->id;
        side_=passingSide(a,*target,field);
        action_=Action::avoid;
        hold_=90;
    } else if(action_==Action::line && a.canChangeLine && !a.start && !a.finished && speed>9) {
        if(lead && (lead->closing>.70f-.55f*a.aggression || lead->gap<6.1f+speed*.14f)) {
            target=lead;
            target_=target->id;
            side_=passingSide(a,*target,field);
            action_=Action::attack;
            hold_=60+unsigned(a.aggression*42);
        } else if(threat && !cooldown_ && a.aggression>.35f && std::abs(a.turn)>.45f &&
                  threat->gap < -8.f && std::abs(a.offset-threat->offset)<2.2f) {
            // One move on the approach, with a lockout through the corner.
            target_=threat->id;
            side_=side(a.turn);
            action_=Action::defend;
            hold_=45;
        }
    }

    float aim=ideal;
    if(action_==Action::attack || action_==Action::avoid) {
        float x=target->predict(horizon);
        float converging=saturate(side_*(target->drift-a.drift)*.28f);
        float space=action_==Action::avoid && speed<10?5.36f:3.12f+.62f*converging+target->extraWidth;
        aim=side_*std::max(side_*x+space,1.47f);
        if(side_*ideal>side_*aim) aim=ideal;
    } else if(action_==Action::defend) {
        aim=side_*std::max(1.16f,side_*ideal);
    }
    if(a.pitSide && action_!=Action::avoid)
        aim=a.pitSide*std::min(-2.2f,aim*a.pitSide);
    if(left>right) {left=-a.room;right=a.room;}
    aim=reserveSpace(a,field,aim,horizon,left,right);
    bool blockedEdge=left>-a.room || right<a.room;
    return {aim,followingLimit(a,field,aim,horizon,blockedEdge),action_};
}
}
