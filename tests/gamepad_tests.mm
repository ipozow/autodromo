#import <Foundation/Foundation.h>
#include "Check.hpp"
#include "app/Gamepad.hpp"
#include <vector>

using namespace autodromo;
static void cycle() {
    NSRunLoop* loop=NSRunLoop.currentRunLoop;
    [loop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.012]];
}
static void independentRelease() {
    auto state=std::make_shared<DrivingKeyboard>();
    // A writable GameController button exercises the hardware callback
    // without posting any events to the user's keyboard or other apps.
    GCController* test=[GCController controllerWithExtendedGamepad];
    auto queue=dispatch_queue_create("Autodromo.test.keys",DISPATCH_QUEUE_SERIAL);
    test.handlerQueue=queue;
    auto* key=test.extendedGamepad.buttonX;
    releaseOnKeyUp(key,DriveKey::right,state);
    auto press=[&](float value) {
        [key setValue:value];
        dispatch_sync(queue,^{});
    };
    press(1);
    CHECK(!state->consume().keys.direction); // only AppKit can start a turn
    state->change(DriveKey::a,true);
    state->change(DriveKey::right,true);
    CHECK(state->consume().keys.direction==1);
    auto callback=key.pressedChangedHandler;
    CHECK(callback);
    callback(key,0,NO); // A late event from the previous press.
    CHECK(state->consume().keys.direction==1);
    press(0); // no AppKit keyUp, no main run loop
    CHECK(state->consume().keys.direction==-1);
    state->change(DriveKey::right,false);
    state->change(DriveKey::a,false);
    auto idle=state->consume();
    CHECK(!idle.keys.direction && !idle.tap);
    releaseOnKeyUp(key,DriveKey::right,{});
    CHECK(!key.pressedChangedHandler);
    std::weak_ptr<DrivingKeyboard> expired=state;
    state.reset();
    CHECK(expired.expired());
    callback(key,0,NO); // a queued callback may outlive its session
}
int main() {
    @autoreleasepool {
        independentRelease();
        GCController* device=[GCController controllerWithExtendedGamepad];
        GCExtendedGamepad* pad=device.extendedGamepad;
        CHECK(pad);
        struct Change {Button button;bool down;};
        std::vector<Change> events;
        auto* changes=&events;
        buttons(device,^(Button button,bool down){changes->push_back({button,down});});
        [pad.leftThumbstick setValueForXAxis:.05f yAxis:-1.f];
        [pad.leftTrigger setValue:.41f];
        [pad.rightTrigger setValue:.78f];
        cycle();
        auto controls=axes(pad);
        CHECK(controls.steer==0 && std::abs(controls.throttle-.78f)<.001f && std::abs(controls.brake-.41f)<.001f);
        [pad.leftThumbstick setValueForXAxis:-1.f yAxis:0.f];
        CHECK(std::abs(axes(pad).steer+1)<.001f && axes(nil).steer==0);
        GCControllerButtonInput* inputs[]{
            pad.buttonA,pad.buttonB,pad.buttonX,pad.buttonY,pad.buttonMenu,pad.leftShoulder,pad.rightShoulder,
            pad.dpad.up,pad.dpad.down,pad.dpad.left,pad.dpad.right
        };
        for(unsigned i=0;i<std::size(inputs);++i) {
            auto set=[&](float pressure) {
                if(i<unsigned(Button::up)) [inputs[i] setValue:pressure];
                else {
                    float x=i==unsigned(Button::left)?-pressure:i==unsigned(Button::right)?pressure:0.f;
                    float y=i==unsigned(Button::down)?-pressure:i==unsigned(Button::up)?pressure:0.f;
                    [pad.dpad setValueForXAxis:x yAxis:y];
                }
            };
            set(1.f);cycle();
            set(0.f);cycle();
            CHECK(events.size()==2*(i+1));
            CHECK(events[2*i].button==Button(i) && events[2*i].down);
            CHECK(events[2*i+1].button==Button(i) && !events[2*i+1].down);
        }
        buttons(device,nil);
        [pad.buttonA setValue:1.f];cycle();
        CHECK(events.size()==2*std::size(inputs));
        Input input;
        CHECK(input.change(Button::a,true,Panel::pause)==Key::confirm);
        CHECK(input.change(Button::a,true,Panel::driving)==Key::count && !input.pressed(Key::handbrake));
        input.change(Button::a,false,Panel::driving);
        CHECK(input.change(Button::a,true,Panel::driving)==Key::handbrake);
        input.change(Key::handbrake,true);
        input.clearPad();
        CHECK(input.pressed(Key::handbrake));
        input.clear();
        CHECK(!input.pressed(Key::handbrake));
        CHECK(binding(Button::right,Panel::times)==Key::right);
        CHECK(binding(Button::left,Panel::times)==Key::left && binding(Button::left,Panel::replay)==Key::left);
        CHECK(binding(Button::x,Panel::times)==Key::track && binding(Button::x,Panel::replay)==Key::details);
        CHECK(binding(Button::up,Panel::driving)==Key::replay && binding(Button::up,Panel::replay)==Key::up);
    }
}
