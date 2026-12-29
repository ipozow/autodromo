#pragma once
#include "Frame.h"
#include "sim/RacingLine.hpp"
#include "sim/Rehearsal.hpp"
#include "sim/Tire.hpp"
#include "sim/Vehicle.hpp"

namespace autodromo {
// A display-only profile. No control input or vehicle state flows out of
// this class. The renderer retains it across frames and rebuilds the speed
// envelope only when the car, surface or available force budget changes.
class Guidance {
public:
    explicit Guidance(const Track& track):track_(track),line_(track) {}
    // Local exercises display the actual reference drive, anchored
    // to road stations so braking stripes and the exit stay in place.
    static void teach(FrameData& f,const Track& track,float station,const DrillView& drill) {
        auto& path=*drill.path;
        const float spacing=track.length()/std::round(track.length()/4.8f);
        float first=(std::floor(station/spacing)-2.f)*spacing;
        auto skill=exercises[drill.exercise.round].skill;
        f.route={first,track.length(),spacing,station-first};
        f.exercise={path.brake-first,path.apex-first,path.exit-first,1.f+unsigned(skill)};
        for(unsigned i=0;i<GuideSamples;++i) f.guide[i]=path.at(first+i*spacing);
    }
    void sample(FrameData& f,float station,Car car,Weather weather,const Pose& p={},Setup setup={}) {
        f.exercise={};
        State state=condition(p,spec(car),setup,weather);
        if(state.power<=0 || p.damage.wrecked()) {
            f.route={};
            return;
        }
        if(healthy_.empty() || model_!=car || weather_!=weather || setup_!=setup) {
            model_=car;
            weather_=weather;
            setup_=setup;
            prepare(healthy_,{});
            degraded_.reserve(healthy_.size());
            condition_={};
        }
        bool limited=state!=State{};
        if(limited && condition_!=state) {
            prepare(degraded_,state);
            for(size_t i=0;i<healthy_.size();++i)
                degraded_[i].free=std::min(degraded_[i].free,healthy_[i].free);
            condition_=state;
        }
        const auto& pace=limited?degraded_:healthy_;
        float debris=0;
        for(const auto& wheel:p.wheels) debris=std::max(debris,wheel.pickup);
        const float spacing=track_.length()/std::round(track_.length()/4.8f);
        float first=(std::floor(station/spacing)-2.f)*spacing;
        f.route={first,track_.length(),spacing,station-first};
        for(unsigned i=0;i<GuideSamples;++i) {
            float s=first+i*spacing;
            float v=line_.at(pace,s).free;
            // Keep the reaction distance at least as long as before damage.
            // A slower car must not get a later warning at corner entry.
            float preview=limited?line_.at(healthy_,s).free:v;
            float limit=std::min(v,line_.at(pace,s+.31f*preview).free);
            // The worst tyre clears over a few metres on the racing line.
            // Do not recalibrate the pace of an entire lap for a dusty tread.
            if(debris>0) {
                float amount=remainingPickup(debris,weather,s-station);
                limit*=std::sqrt(pickupGrip(amount,weather));
            }
            // On a puncture the suggestion is a slow return, never a target
            // to keep racing on the damaged corner. No vehicle speed limiter.
            f.guide[i]={line_.at(s).offset,std::min(limit*3.6f,state.flat?60.f:396.f)};
        }
    }
private:
    const Track& track_;
    RacingLine line_;
    std::vector<RacingLine::Pace> healthy_,degraded_;
    Car model_{};
    Weather weather_{};
    Setup setup_{};
    struct State {
        RacingLine::Capacity capacity;
        float power{1},drag{};
        bool flat{};
        bool operator==(const State&) const = default;
    } condition_{};
    static State condition(const Pose& p,const Specification& spec,Setup setup,Weather weather) {
        const auto& d=p.damage;
        State state;
        float brakeLoss=0;
        // Reserve the weaker axle's capacity, allowing either tyre to carry
        // most of the load on the outside of the next corner. Anticipate
        // pressure loss rather than increasing the target during deflation.
        for(int axle:{0,2}) {
            float grip[2];
            for(int j:{0,1}) {
                int i=axle+j;
                const auto& w=p.wheels[i];
                bool flat=d.punctured(i);
                float initial=Tread::friction(setup.compound,wetness(weather),22);
                float current=Tread::friction(setup.compound,wetness(weather),w.tireC);
                grip[j]=d.tireGripFactor(i,flat?1.f:w.deflation)*WheelHeat::grip(w.tireC)*
                        TireLife::grip(w.wear,w.kPa)*(current/initial);
                state.flat|=flat;
                brakeLoss+=(i<2?.31f:.19f)*WheelHeat::fade(w.brakeC)*((setup.upgrades&brakeKit)?.48f:1.f);
            }
            float available=std::lerp(std::min(grip[0],grip[1]),std::max(grip[0],grip[1]),.30f);
            state.capacity.tire=std::min(state.capacity.tire,available);
        }
        // Round down to 1/64 of nominal capacity. A few degrees of cooling
        // need not recompute the braking curve at every frame boundary.
        auto floor64=[](float x){return std::floor(x*64.f)*(1.f/64.f);};
        state.capacity.tire=floor64(state.capacity.tire);
        state.capacity.brakes=floor64(1.f-brakeLoss);
        state.capacity.downforce=floor64(d.frontDownforceFactor()+d.rearDownforceFactor());
        float charge=spec.electric()?saturate(p.battery/Vehicle::lowCharge):1.f;
        state.power=floor64((1.f-d.drive)*charge);
        state.drag=std::ceil(d.extraDragArea()*64.f)*(1.f/64.f);
        return state;
    }
    void prepare(std::vector<RacingLine::Pace>& pace,State state) {
        state.capacity.tire*=setup_.grip()*Tread::friction(setup_.compound,wetness(weather_),22);
        state.capacity.downforce*=setup_.downforce();
        state.capacity.drag=setup_.drag();
        line_.plan(pace,model_,driverSkills[1],weather_,state.capacity);
        const auto& data=spec(model_);
        const auto road=track_.stations();
        auto path=line_.points();
        // A corner/braking envelope alone would advertise a theoretical
        // maximum even at corner exit. Limit positive work by rear grip,
        // shaft power, rolling loss, air resistance, elevation and gearing.
        float top=data.redline*tau*Vehicle::radius/(60.f*data.finalDrive*data.topGearRatio());
        for(size_t step=0;step<2*pace.size();++step) {
            auto i=step%pace.size(),next=(i+1)%pace.size();
            float v=pace[i].free;
            float traction=5.5f*data.grip*Vehicle::weatherGrip(weather_,Surface::asphalt,v)*state.capacity.tire;
            float power=data.peakKW()*875.f*state.power*setup_.torque()/(data.mass*std::max(5.f,v));
            float drag=.6125f*(data.dragArea*setup_.drag()+state.drag)*v*v/data.mass+.14f;
            float work=(std::min(traction,power)-drag)*path[i].distance-9.80665f*(road[next].height-road[i].height);
            float reachable=std::sqrt(std::max(25.f,v*v+2*work));
            pace[next].free=std::min({pace[next].free,reachable,top});
        }
    }
};
}
