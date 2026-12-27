#pragma once
#include "Garage.hpp"
#include "Input.hpp"
#include "Review.hpp"
#include "audio/Output.hpp"
#include "sim/Simulation.hpp"
#include "render/Renderer.hpp"

namespace autodromo {
class Drive {
public:
    Drive(MTL::Device* device,const Options& opts);
    std::weak_ptr<DrivingKeyboard> keyboard() const {return keyboard_;}
    void key(Key key,bool held,KeySource source=KeySource::standard);
    void button(Button button,bool down);
    void disconnect();
    const GarageView* garage() const {return garage_?&garage_->view():nullptr;}
    void type(std::string_view text) {if(garage_) garage_->text(text);}
    // Coordinates are fractions of the drawable; UIKit sends points and
    // AppKit uses a bottom-left origin. Only a single pointer owns a drag.
    void press(float x,float y);
    bool hover(float x,float y);
    void rotate(float fraction) {
        if(garage_) garage_->rotate(fraction);
        else if(options_.view.inspecting)
            options_.view.inspectionAngle=std::remainder(options_.view.inspectionAngle-tau*fraction,tau);
    }
    bool rotating() const {return rotating_;}
    void release() {rotating_=false;}
    Panel panel() const;
    const Request& view() const {return options_.view;}
    bool receiptPending() const noexcept {
        return options_.view.race.saving || (garage_ && garage_->receiptPending());
    }
    void suspend();
    void touchState(const phone::State& state) {
        auto& view=options_.view;
        view.touch=state;
        view.scale=phone::renderScale(state.quality,state.limited);
        view.bloom=!state.limited && state.quality>0;
        view.motion=!state.limited && state.quality>0;
    }
    void deactivate() {
        suspend();
        simulation_->flushRecords();
        audio_.stop();
        audioReady_=false;
        renderer_.drain();
    }
    void restoreAudio() {
        audioReady_=audio_.start();
        options_.view.audioUnavailable=!audioReady_;
    }
    bool frame(CA::MetalDrawable* drawable,Controls controller,double targetPresentation,double callbackTime,unsigned latency);
    bool paused() const { return options_.view.paused; }
    bool idle() const {
        if(garage_) return !garage_->moving();
        if(options_.view.inspecting) return !input_.pressed(Key::left) && !input_.pressed(Key::right);
        return paused() && !(review_.playing && (!review_.still ||
               input_.pressed(Key::left) || input_.pressed(Key::right)));
    }
    const Options* change() const { return change_?&options_:nullptr; }
    bool finish();
    const Sample& latest() const {return renderer_.metrics().latest;}
private:
    struct Presentation;
    Options options_;
    Track track_;
    Renderer renderer_;
    Output audio_;
    std::shared_ptr<DrivingKeyboard> keyboard_=std::make_shared<DrivingKeyboard>();
    std::unique_ptr<Simulation> simulation_;
    RivalTrails traffic_;
    std::unique_ptr<Garage> garage_;
    void openGarage(bool resume);
    void leaveGarage(Garage::Result result);
    GarageHit locate(float x,float y) const;
    void syncSession();
    void pauseInput();
    void resetClock();
    ReviewPanel review_;
    std::shared_ptr<Presentation> presented_;
    void activate(Key key);
    Input input_;
    bool reset_{},audioReady_{},change_{},rotating_{};
    unsigned frames_{};
    Clock::time_point last_{},showScaleUntil_{};
    float maxKmh_{};
};
}
