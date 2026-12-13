#pragma once
#include "audio/Synth.hpp"
#include "render/View.hpp"
namespace autodromo {
inline Sound driveSound(const Pose& pose,bool cabin,bool silent) {
    Sound sound{pose.rpm,pose.throttle,pose.speed,pose.slip,silent?0.f:.57f,cabin?1.f:0.f,pose.torqueCut?0.f:1.f};
    float motion=std::min(1.f,std::hypot(pose.speed,pose.lateral)/31.f);
    for(int i=0;i<4;++i) {
        const auto& tire=pose.wheels[i];
        float load=2.f*motion*tire.load/Vehicle::weight;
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
    if(view.camera!=Camera::trackside)
        return driveSound(view.pose,view.camera==Camera::cabin,stopped || view.muted);
    // Only the recorded player produces sound. Keep the microphone fixed on
    // the track as the optical axis and zoom follow the two cars.
    const auto& heard=view.clip.sound;
    auto sound=driveSound(heard.emitted,false,stopped || view.muted || heard.seconds<0);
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
