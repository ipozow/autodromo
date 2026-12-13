#pragma once
#include "render/View.hpp"
#include "render/ClockDisplay.hpp"

namespace autodromo {
// State owned by the display thread. There are no references into the live
// recorder. Playback advances a local cursor and never ticks the vehicle.
struct ReviewPanel {
    bool completed{},playing{},still{},initialized{},canSwitch{},details{};
    unsigned selected{},available{};
    int jump{};
    Camera camera{Camera::trackside};
    double position{},duration{};

    void sync(const TrialView& timing) {
        initialized=true;
        canSwitch=timing.last>0 || timing.completed;
        completed=timing.completed;
        available=timing.corner;
        if(!selected || selected>available) selected=available;
        // Resolve after the new lap and reference have reached the display
        // thread, even if both input events arrived in a single frame.
        if(jump) {
            TurnHighlights peaks(timing);
            if(auto turn=jump<0?peaks.gained.turn:peaks.lost.turn) {
                selected=turn;
                position=duration=0;
            }
            jump=0;
        }
        if(!selected) playing=false;
    }
    void switchLap() {
        if(!canSwitch || playing) return;
        completed=!completed;
        selected=available=0;
    }
    void move(int direction) {
        if(!available) return;
        selected=1+(int(selected)-1+direction+int(available))%int(available);
        position=duration=0;
    }
    void playOrPause() {
        if(!selected) return;
        if(playing) still=!still;
        else {playing=true; still=false; position=duration=0;}
    }
    void lens() {
        camera=Camera((unsigned(camera)+1)%6);
    }
    void advance(double seconds,float seek) {
        if(!playing || !duration) return;
        if(seek) still=true;
        double rate=seek?seek*2.6:(still?0:1);
        position=std::fmod(position+duration+std::clamp(seconds,0.,.1)*rate,duration);
    }
};
}
