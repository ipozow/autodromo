#pragma once
#include "audio/Synth.hpp"
#include "render/View.hpp"
namespace autodromo {
inline Sound driveSound(const Pose& pose,bool cabin,bool silent,Car model=Car::bruma) {
    float speed=pose.groundSpeed();
    Sound sound{pose.rpm,pose.throttle,std::copysign(speed,pose.speed),pose.slip,silent?0.f:.57f,cabin?1.f:0.f,pose.torqueCut?0.f:1.f};
    sound.car=model;
    float motion=std::min(1.f,speed/31.f);
    for(int i=0;i<4;++i) {
        const auto& tire=pose.wheels[i];
        float load=2.f*motion*tire.load/spec(model).weight();
        float roughness=tire.surface==Surface::asphalt?.15f:
                       tire.surface==Surface::runoff?.27f:tire.surface==Surface::kerb?.81f:
                       tire.surface==Surface::grass?.61f:1.f;
        (i%2?sound.rollRight:sound.rollLeft)+=load*roughness;
        if(tire.surface==Surface::gravel) (i%2?sound.gravelRight:sound.gravelLeft)+=load;
    }
    sound.hitLeft=pose.impact*std::sqrt(.5f*(1.f-pose.impactPan));
    sound.hitRight=pose.impact*std::sqrt(.5f*(1.f+pose.impactPan));
    return sound;
}

inline Sound driveSound(const Request& view) {
    bool stopped=view.paused && (!view.clip.turn || view.clip.still);
    if(view.camera!=Camera::trackside) {
        bool cabin=view.camera==Camera::cabin;
        auto mix=driveSound(view.pose,cabin,stopped || view.muted,view.car);
        if(!view.race.active() || mix.gain<=0) return mix;
        mix.startCue=view.race.startSignal();
        auto velocity=[](const Pose& p) {
            V2 f=direction(p.heading);
            return xz(f*(p.speed*std::cos(p.roadPitch))+rightOf(f)*p.lateral,p.speed*std::sin(p.roadPitch));
        };
        auto listener=velocity(view.pose);
        auto right=xz(rightOf(direction(view.pose.heading)))*(view.camera==Camera::front?-1.f:1.f);
        static_assert(trafficVoices==rivals);
        for(unsigned i=0;i<rivals;++i) {
            auto& rival=view.race.opponents[i];
            V3 delta=xz(rival.position-view.pose.position,rival.height-view.pose.height);
            float distance=simd_length(delta);
            if(distance>=92 || distance<.1f) continue;
            auto toward=delta/distance;
            float pan=.86f*simd_dot(toward,right);
            float playback=(343.f+simd_dot(listener,toward))/(343.f+simd_dot(velocity(rival),toward));
            float hz=rival.rpm*spec(view.race.entries[i+1].model).cylinders/120.f*std::clamp(playback,.7f,1.5f);
            float level=(cabin?.22f:.56f)*saturate((92.f-distance)/32.f)*4.8f/std::hypot(distance,4.8f);
            float load=(.28f+.87f*rival.throttle)*(rival.torqueCut?.18f:1.f);
            mix.traffic[i]={hz,load,level*std::sqrt(1-pan),level*std::sqrt(1+pan)};
        }
        return mix;
    }
    // Only the recorded player produces sound. Keep the microphone fixed on
    // the track as the optical axis and zoom follow the two cars.
    const auto& heard=view.clip.sound;
    auto sound=driveSound(heard.emitted,false,stopped || view.muted || heard.seconds<0,view.car);
    sound.rate=heard.rate;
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
