#pragma once
#include "audio/Synth.hpp"
#include "render/View.hpp"
#include "sim/RoadFilm.h"
#include "sim/Tire.hpp"
namespace autodromo {
// Resolve patch velocity in wheel axes as in Vehicle::step. The same
// kinematics are available on a recorded lap.
inline V2 wheelTravel(const Pose& p,int i) {
    auto arm=Vehicle::wheelOffset(i);
    float u=p.speed-p.yawRate*arm.x,v=p.lateral+p.yawRate*arm.y;
    float c=std::cos(p.wheels[i].steer),s=std::sin(p.wheels[i].steer);
    return {c*u+s*v,c*v-s*u};
}

// Project one rotating brake into the listener's wheel arch. The measured
// torque already includes grip, fade, yaw correction and regenerative sharing.
inline float brakeSound(BrakeVoice& channel,const Pose& pose,Car model,int i,float travel) {
    const auto& tire=pose.wheels[i];
    auto brake=pose.brakes[i];
    if(!tire.speed || tire.load<=0) return 0;
    float radius=Vehicle::radius-Damage::flatRadiusLoss*tire.deflation;
    float force=brake.pad?brake.frictionNm()/radius:0.f;
    bool hot=tire.brakeC>WheelHeat::fadeStart && (brake.measured()?force>0:pose.brake>0);
    if(!pose.absActive && !hot) return force;
    float tread=tire.speed*radius;
    float normal=2.f*tire.load/spec(model).weight();
    if(pose.absActive) {
        float release;
        if(brake.measured()) {
            float drop=brake.reduction();
            release=saturate(1.3f*drop/(drop+.09f));
        } else {
            // Earlier recordings retain only the intervention flag for
            // the car. Estimate the side from tread and patch velocity.
            float lock=(travel-tread)*std::copysign(1.f,travel)/std::max(3.f,std::abs(travel));
            release=saturate((lock-.015f)/.06f);
        }
        channel.valve+=normal*saturate((std::abs(travel)-2.f)/6.f)*release*(.3f+.7f*pose.brake);
    }
    if(!hot) return force;
    float full=spec(model).weight()*spec(model).brakeForce;
    float pad=4.f*force/full;
    if(!brake.measured()) {
        pad=pose.brake;
        if(i>=2 && model==Car::arco && pose.powerKW<0) {
            float sum=pose.wheels[2].speed+pose.wheels[3].speed;
            float recovered=(.35f-pose.powerKW)*1000.f/.80f;
            pad=std::max(0.f,pad-recovered/(.19f*full*radius*std::max(sum,.1f)));
        }
        pad*=normal;
    }
    // Keep the angular velocity of the disc doing the most work on this side.
    auto work=pad*saturate(std::abs(tread)/27.f)*WheelHeat::fade(tire.brakeC)/WheelHeat::fade(1500.f);
    if(work>channel.rotor) {
        channel.rotor=work;
        channel.rotorHz=std::abs(tire.speed)/tau;
    }
    return force;
}

inline Sound driveSound(const Pose& pose,bool cabin,bool silent,Car model=Car::bruma,Weather weather=Weather::dry,float film=-1) {
    float speed=pose.groundSpeed();
    bool stopped=pose.damage.wrecked();
    Sound sound{stopped?0.f:pose.rpm,stopped?0.f:pose.throttle,std::copysign(speed,pose.speed),
                pose.slip,silent?0.f:.57f,cabin?1.f:0.f,pose.torqueCut || stopped?0.f:1.f};
    sound.car=model;
    sound.gear=pose.gear;
    float padForce=0;
    sound.wet=film<0?wetness(weather):film;
    sound.powerKW=stopped?0.f:pose.powerKW;
    sound.driveDamage=pose.damage.drive;
    sound.windPan=std::clamp(.023f*pose.lateral+.075f*pose.yawRate,-.36f,.36f);
    float motion=std::min(1.f,speed/31.f);
    const bool wetRoad=sound.wet>0 && motion>0 && std::isfinite(pose.heading) &&
                       std::abs(pose.position.x)<1.e6f && std::abs(pose.position.y)<1.e6f;
    V2 forward=wetRoad?direction(pose.heading):V2{};
    float slipLeft=0,slipRight=0,loose=0;
    for(int i=0;i<4;++i) {
        const auto& tire=pose.wheels[i];
        float load=2.f*motion*tire.load/spec(model).weight();
        float roughness=tire.surface==Surface::asphalt?.15f:
                       tire.surface==Surface::runoff?.27f:tire.surface==Surface::kerb?.81f:
                       tire.surface==Surface::grass?.61f:1.f;
        (i%2?sound.rollRight:sound.rollLeft)+=load*roughness;
        if(tire.surface==Surface::gravel) (i%2?sound.gravelRight:sound.gravelLeft)+=load;
        (i%2?slipRight:slipLeft)+=load*tire.slip;
        auto& channel=sound.tires[i%2];
        bool paved=tire.surface==Surface::kerb || tire.surface==Surface::asphalt || tire.surface==Surface::runoff;
        V2 travel=paved || pose.absActive?wheelTravel(pose,i):V2{};
        if(load>0) padForce+=brakeSound(channel.brakes,pose,model,i,travel.x);
        if(tire.surface==Surface::kerb) channel.kerb+=load;
        if(paved) {
            channel.spray+=load*sound.wet*roadFilm::ejected(tire.swept);
            // Loose grains leave a rotating, loaded tread on its return
            // to pavement. A locked wheel or a stopped car keeps them.
            if(tire.pickup>0 && load>0) {
                float rotation=std::min(1.f,std::abs(tire.speed)*Vehicle::radius/std::max(speed,.5f));
                channel.pickup+=load*rotation*tire.pickup;
            }
            float angle=std::atan2(std::abs(travel.y),std::max(2.4f,std::abs(travel.x)));
            // Reach full scrub at the front/rear slide thresholds in Tire.hpp.
            float x=saturate((angle-.04f)/(i<2?.065f:.058f));
            (i<2?channel.front:channel.rear)=load*x*(.5f+x*(2-1.5f*x));
            if(wetRoad && load>0) {
                auto arm=Vehicle::wheelOffset(i);
                auto patch=pose.position+arm.y*forward+arm.x*rightOf(forward);
                channel.film+=load*ponding(patch,sound.wet)*roadFilm::standing(tire.swept);
            }
        } else loose+=load*tire.slip;
        // Radius loss grows after the puncture. The stronger loaded contact
        // drives each side, including wheelspin and lock-up during a slide.
        float collapse=load*tire.deflation;
        if(collapse>channel.flat) {
            channel.flat=collapse;
            channel.wheelHz=std::abs(tire.speed)/tau;
        }
    }
    sound.brake=pose.brakes[0].measured()?saturate(padForce/(spec(model).weight()*spec(model).brakeForce)):pose.brake;
    // Gravel and grass produce scrub and debris with little rubber squeal.
    sound.slip*=1.f-.78f*loose/(.04f+slipLeft+slipRight);
    sound.slipPan=.72f*(slipRight-slipLeft)/(.04f+slipLeft+slipRight);
    float pan=std::clamp(pose.impactPan,-1.f,1.f);
    sound.hitLeft=pose.impact*std::sqrt(.5f*(1.f-pan));
    sound.hitRight=pose.impact*std::sqrt(.5f*(1.f+pan));
    if(pose.impact>.01f) {
        // A glancing brush can have substantial sliding speed but very
        // little normal impulse. Only fresh live impacts carry both vectors.
        const auto& hit=pose.strike;
        bool live=hit.active() && hit.age<.15f;
        sound.impulse=live?saturate((hit.deltaV-2.f)/17.f):0;
        sound.nose=live?simd_dot(hit.normal,direction(pose.heading)):
                   (pose.damage.front-pose.damage.rear)*(1-std::abs(pan));
        float along=live?simd_length(hit.carry):speed*std::abs(pan);
        sound.shear=saturate((along-1.f)/30.f)*(.3f+.7f*std::abs(pan));
    }
    return sound;
}

// A nearby rival is one spatial source. Favor the exposed brakes and let
// the body screen those on the far side. The wheel pulses share the car's
// distance, interaural delay and air filter on the audio thread.
inline BrakeVoice passingBrakes(const Pose& p,Car model,V3 toward,float distance,float rate) {
    BrakeVoice mix{};
    if(distance>=22 || !p.brakes[0].measured() || p.groundSpeed()<=0) return mix;
    std::array<BrakeVoice,2> sides{};
    for(int i=0;i<4;++i) {
        if(!p.brakes[i].release && !(p.brakes[i].pad && p.wheels[i].brakeC>WheelHeat::fadeStart)) continue;
        brakeSound(sides[i%2],p,model,i,p.absActive?wheelTravel(p,i).x:0.f);
    }
    float side=.38f*simd_dot(toward,xz(rightOf(direction(p.heading))));
    float near=saturate((22.f-distance)/14.f);
    for(unsigned i=0;i<2;++i) {
        float gain=near*(i?1-side:1+side);
        mix.valve+=.5f*gain*sides[i].valve;
        if(gain*sides[i].rotor>mix.rotor) {
            mix.rotor=gain*sides[i].rotor;
            mix.rotorHz=rate*sides[i].rotorHz;
        }
    }
    return mix;
}

// Project the moving source once per displayed frame. The audio thread
// receives scalar delays and gains and never touches track geometry.
inline void roadsideSound(Sound& mix,const Request& view,const Track& track) {
    const auto& p=view.pose;
    float station=view.race.active()?view.race.entries[0].station:view.trial.distance;
    if(!std::isfinite(station) || !std::isfinite(p.position.x) || !std::isfinite(p.position.y)) return;
    // Practice has no lap clock. Timed runs and races already carry a
    // projected station, including the entry-aligned corner review.
    auto road=!view.race.active() && view.trial.phase==TrialPhase::practice?
              track.project(p.position).road:track.at(station);
    float offset=simd_dot(p.position-road.point,rightOf(road.forward));
    float facing=simd_dot(direction(p.heading),road.forward)*(view.camera==Camera::front?-1.f:1.f);
    auto bounce=[&](float distance,float side,float strength) {
        distance=std::max(.65f,distance);
        // The listener is near the emitter. One first-order image path
        // travels twice the perpendicular distance to the reflector.
        float delay=2.f*distance*(Synth::sampleRate/Trackside::soundSpeed);
        float gain=strength*(mix.cabin?.63f:1.f)*saturate((29.f-distance)/5.f)*2.f/std::hypot(2.f,distance);
        float pan=.78f*facing*side;
        float cutoff=(2650.f+4200.f*strength)/(1.f+.073f*distance);
        return Reflection{delay,gain*std::sqrt(1-pan),gain*std::sqrt(1+pan),
                          1.f-std::exp(-tau*cutoff/Synth::sampleRate)};
    };
    float s=road.distance,nearLine=std::remainder(s,track.length());
    auto span=[](float d,float start,float end) {
        float x=saturate(.5f+std::min(d-start,end-d)/32.f);
        return x*x*(3-2*x);
    };
    // Barrier materials and garage faces follow Bathurst.cpp, Spa.cpp
    // and Scenery.cpp. Ease the finite ends of each run of panels.
    float left{},right{},front{},coverage{};
    if(track.mountain()) {
        left=.58f-.34f*span(s,476,1290);
        right=.58f-.34f*span(s,4220,5000);
        front=-25.5f;
        coverage=span(nearLine,-99,182);
    } else if(track.spa()) {
        left=.26f+.40f*span(nearLine,-264,160);
        right=left+.40f*span(s,355,781);
        float historic=span(s,407,714);
        front=historic>0?20.3f:24.2f;
        coverage=span(nearLine,-262,97)+historic;
    } else {
        left=right=.25f+.38f*(span(nearLine,-125,115)+span(s,640,740)+span(s,1040,1140));
        front=16.f;
        coverage=span(nearLine,-73.5f,73.5f);
    }
    mix.reflections[0]=bounce(road.leftWall+offset,-1,left);
    mix.reflections[1]=bounce(road.rightWall-offset,1,right);
    if(coverage>0) mix.reflections[2]=bounce(std::abs(front-offset),front<0?-1:1,.82f*coverage);
}

inline Sound driveSound(const Request& view,const Track* track=nullptr) {
    bool stopped=view.lesson.frozen() || view.race.pending() || (view.paused && (!view.clip.turn || view.clip.still));
    if(view.podium()) {
        Sound celebration;
        celebration.car=view.car;
        celebration.ignition=celebration.rpm=0;
        celebration.gain=view.muted?0:.68f;
        celebration.ceremony=view.ceremony;
        return celebration;
    }
    if(view.service()) {
        const auto& stop=view.race.entries[0];
        auto mix=driveSound(view.pose,false,stopped || view.muted,view.car,Weather::dry);
        mix.brakeTime=view.time;
        mix.serviceTime=float(stop.serviceTotal-stop.serviceLeft);
        mix.serviceDuration=float(stop.serviceTotal);
        mix.ignition=0;
        return mix;
    }
    if(view.camera!=Camera::trackside) {
        bool cabin=view.activeCamera()==Camera::cabin;
        auto mix=driveSound(view.pose,cabin,stopped || view.muted,view.car,view.session.weather,view.climate().film);
        mix.brakeTime=view.time;
        mix.reverseView=view.activeCamera()==Camera::front;
        // Preserve which light was on across a silent pause.
        mix.startCue=view.race.startSignal();
        if(mix.gain<=0 || view.showroom()) return mix;
        if(view.teamRadio && !view.tv.active && !view.clip.turn && !view.photo.active &&
           view.radio.call!=Call::none && view.radio.age<.20f) mix.radio=view.radio;
        if(track) roadsideSound(mix,view,*track);
        if(view.session.changing()) mix.precipitation=view.climate().rain;
        if(cabin && mix.wet>0) {
            if(view.climate().wipers()!=Weather::dry) mix.wiper=view.climate().phase(view.time);
            auto spray=incidentSpray(view);
            mix.windshield={spray.x,spray.y};
        }
        if(!view.race.active()) return mix;
        auto velocity=[](const Pose& p) {
            V2 f=direction(p.heading);
            return xz(f*(p.speed*std::cos(p.roadPitch))+rightOf(f)*p.lateral,p.speed*std::sin(p.roadPitch));
        };
        auto listener=velocity(view.pose);
        auto forward=xz(direction(view.pose.heading));
        auto right=xz(rightOf(direction(view.pose.heading)))*(view.camera==Camera::front?-1.f:1.f);
        static_assert(trafficVoices==rivals);
        for(unsigned i=0;i<rivals;++i) {
            if(!view.race.onTrack(i+1)) continue;
            auto& rival=view.race.opponents[i];
            auto& entry=view.race.entries[i+1];
            if(entry.retired || rival.damage.wrecked()) continue;
            auto& car=spec(entry.model);
            V3 delta=xz(rival.position-view.pose.position,rival.height-view.pose.height);
            float distance=simd_length(delta);
            if(distance>=92 || distance<.1f) continue;
            auto toward=delta/distance;
            float pan=.86f*simd_dot(toward,right);
            float playback=(Trackside::soundSpeed+simd_dot(listener,toward))/
                           (Trackside::soundSpeed+simd_dot(velocity(rival),toward));
            float hz=rival.rpm*(car.electric()?8:car.cylinders)/120.f*std::clamp(playback,.7f,1.5f);
            float level=(cabin?.22f:.56f)*saturate((92.f-distance)/32.f)*4.8f/std::hypot(distance,4.8f);
            float load=(.28f+.87f*rival.throttle)*(rival.torqueCut?.18f:1.f)*(1.f-.65f*rival.damage.drive);
            float regen=car.electric()?saturate(-rival.powerKW/car.regenKW):0.f;
            float road=saturate(rival.groundSpeed()/55.f)*(.06f+.12f*mix.wet)+.18f*rival.slip;
            float behind=saturate(-simd_dot(forward,toward));
            float cutoff=(cabin?5200.f:13500.f)*(1.f-.40f*behind)/(1.f+.038f*distance);
            float air=1-std::exp(-tau*cutoff/Synth::sampleRate);
            mix.traffic[i]={hz,load,level*std::sqrt(1-pan),level*std::sqrt(1+pan),
                            entry.model,air,23.f*pan,road,regen};
            mix.traffic[i].brakes=passingBrakes(rival,entry.model,toward,distance,std::clamp(playback,.7f,1.5f));
        }
        return mix;
    }
    // Monitor the subject through the trackside microphone during a replay.
    const auto& heard=view.clip.sound;
    auto model=view.tv.subject?view.race.entries[view.tv.subject].model:view.car;
    auto sound=driveSound(heard.emitted,false,stopped || view.muted || heard.seconds<0,model,view.session.weather,view.climate().film);
    if(view.session.changing()) sound.precipitation=view.climate().rain;
    sound.brakeTime=float(heard.seconds);
    sound.rate=heard.rate*(view.tv.active?view.tv.speed:1.f);
    sound.trackside=1;
    sound.left=std::sqrt(1-.81f*heard.pan);
    sound.right=std::sqrt(1+.81f*heard.pan);
    // Soft near field, approaching inverse distance beyond the track width.
    sound.gain*=12.f/std::hypot(12.f,heard.distance);
    float cutoff=16400.f/(1.f+.026f*heard.distance);
    sound.air=1.f-std::exp(-tau*cutoff/Synth::sampleRate);
    return sound;
}
}
