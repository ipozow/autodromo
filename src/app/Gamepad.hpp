#pragma once
#import <GameController/GameController.h>
#include "Input.hpp"
#include "sim/Vehicle.hpp"

namespace autodromo {
// Continuous inputs are sampled at the display cadence. Digital actions use
// press transitions so the paused display link never needs a polling timer.
inline Controls axes(GCExtendedGamepad* pad) {
    if(!pad) return {};
    float x=pad.leftThumbstick.xAxis.value;
    float turn=std::copysign(std::max(0.f,(std::abs(x)-.09f)/.91f),x);
    return {pad.rightTrigger.value,pad.leftTrigger.value,turn};
}

using ButtonHandler=void (^)(Button,bool);
inline void buttons(GCController* controller,ButtonHandler handler) {
    GCExtendedGamepad* pad=controller.extendedGamepad;
    if(!pad) return;
    if(handler) controller.handlerQueue=dispatch_get_main_queue();
    GCControllerButtonInput* inputs[]{
        pad.buttonA,pad.buttonB,pad.buttonX,pad.buttonY,pad.buttonMenu,
        pad.leftShoulder,pad.rightShoulder,pad.dpad.up,pad.dpad.down,pad.dpad.left,pad.dpad.right
    };
    static_assert(std::size(inputs)==unsigned(Button::count));
    for(unsigned i=0;i<std::size(inputs);++i) {
        if(!handler) inputs[i].pressedChangedHandler=nil;
        else inputs[i].pressedChangedHandler=^(GCControllerButtonInput*,float,BOOL down) {
            handler(Button(i),down);
        };
    }
}
}
