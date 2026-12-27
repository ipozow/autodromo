#pragma once
#include "Drive.hpp"
#include "Gamepad.hpp"
#include <cstdio>

namespace autodromo {
// Optional, local integration test. Use a writable GameController snapshot,
// never a real user's controller, save directory or system event queue.
struct SessionCheck {
    unsigned step{},presses{},releases{};

    bool next(const Drive& drive,const Options& options,GCExtendedGamepad* pad) {
        if(presses!=step || releases!=step) return false;
        auto panel=drive.panel();
        const auto& v=drive.view();
        auto check=[&](bool ok) {
            if(!ok) throw std::runtime_error("Fallo de mando en la transición "+std::to_string(step));
        };
        check(pad && options.records.empty() && v.muted);
        auto action=[&](GCControllerButtonInput* key) {
            ++step;
            dispatch_async(dispatch_get_main_queue(),^{
                [key setValue:1.f];
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,24*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
                    [key setValue:0.f];
                });
            });
        };
        auto direction=[&](float x,float y) {
            ++step;
            // Capture the pad itself by value. A deferred block must not
            // reference the enclosing lambda's stack after next() returns.
            GCControllerDirectionPad* dpad=pad.dpad;
            dispatch_async(dispatch_get_main_queue(),^{
                [dpad setValueForXAxis:x yAxis:y];
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,24*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
                    [dpad setValueForXAxis:0 yAxis:0];
                });
            });
        };
        switch(step) {
            case 0:
                check(panel==Panel::driving && v.trial.hasGhost && v.trial.corner==14);
                direction(0,1);break;
            case 1: check(panel==Panel::replay && v.padHints);action(pad.buttonA);break;
            case 2: check(drive.idle());action(pad.buttonY);break;
            case 3: check(drive.idle() && v.ghostMode==GhostMode::previous);action(pad.buttonB);break;
            case 4: check(panel==Panel::times && v.selectedTurn==14);direction(0,1);break;
            case 5: check(v.selectedTurn==13);action(pad.buttonX);break;
            case 6: check(v.trial.completed && v.trial.lap==1);action(pad.buttonB);break;
            case 7: check(panel==Panel::pause);direction(1,0);break;
            case 8: check(v.selected==Circuit::bahia && v.session.timed());action(pad.leftShoulder);break;
            case 9: check(v.session.racing());action(pad.leftShoulder);break;
            case 10: check(v.session.mode==Discipline::practice && v.selectedLight==Light::day);action(pad.rightShoulder);break;
            case 11: check(v.selectedLight==Light::afternoon);action(pad.buttonA);break;
            case 12:
                check(panel==Panel::driving && options.circuit==Circuit::bahia &&
                      v.trial.phase==TrialPhase::practice && !options.session.timed() && options.light==Light::afternoon);
                action(pad.rightShoulder);break;
            case 13: check(v.camera==Camera::cabin);action(pad.buttonMenu);break;
            case 14: check(panel==Panel::pause);direction(-1,0);break;
            case 15: check(v.selected==Circuit::panorama);direction(0,-1);break;
            case 16:
                check(v.inspecting && v.session.mode==Discipline::practice && drive.idle());
                action(pad.buttonB);break;
            case 17:
                check(!v.inspecting && panel==Panel::pause && v.selected==Circuit::panorama);
                action(pad.leftShoulder);break;
            case 18: check(v.session.timed() && v.selectedLight==Light::afternoon);action(pad.rightShoulder);break;
            case 19: check(v.selectedLight==Light::sunset);action(pad.buttonA);break;
            case 20:
                check(panel==Panel::driving && options.circuit==Circuit::panorama && v.session.timed() &&
                      v.trial.phase==TrialPhase::approach && !v.trial.last && !v.trial.best);
                direction(1,0);break;
            case 21:
                check(!v.autoReplay && options.light==Light::sunset);
                std::puts("GameController | 21 actions, replay, inspection, pause, two circuits, three modes, three light settings | PASS");
                return true;
            default:check(false);
        }
        return false;
    }
};
}
