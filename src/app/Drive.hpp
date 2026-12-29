#pragma once
#include "Garage.hpp"
#include "ClipExport.hpp"
#include "Input.hpp"
#include "Pacing.hpp"
#include "PitRadio.hpp"
#include "Review.hpp"
#include "DuelSession.hpp"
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
        if(edit_.take.active) {
            if(!edit_.busy() && edit_.selected<=MovieEdit::end) {
                Timeline t(options_.view.width,options_.view.height);
                edit_.mark(edit_.take.cursor+fraction*t.w/t.span()*edit_.take.duration);
            }
        } else if(photo_.active) photo_.adjust(Photo::orbit,-fraction*225.f);
        else if(garage_) garage_->rotate(fraction);
        else if(options_.view.inspecting)
            options_.view.inspectionAngle=std::remainder(options_.view.inspectionAngle-tau*fraction,tau);
    }
    bool rotating() const {return rotating_;}
    void release() {rotating_=false;}
    Panel panel() const;
    bool steeringLive() const;
    bool broadcasting() const {return playback_.active;}
    const MovieEdit& editor() const {return edit_;}
    bool needsRefresh() const noexcept {return export_ || receiptPending();}
    const Photo& photo() const {return photo_;}
    void scrub(float fraction) {
        if(playback_.active && !photo_.active && !edit_.take.active) playback_.cursor=playback_.duration*saturate(fraction);
    }
    const Request& view() const {return options_.view;}
    bool receiptPending() const noexcept {
        return options_.view.race.saving || (garage_ && garage_->receiptPending());
    }
    void suspend();
    void touchState(const phone::State& state) {
        auto& view=options_.view;
        view.touch=state;
        bool dynamic=state.quality==3 && !state.limited;
        if(dynamic!=view.adaptive) scalePolicy_={};
        view.adaptive=dynamic;
        view.scale=phone::renderScale(state.quality,state.limited);
        view.bloom=!state.limited && state.quality>0;
        view.motion=!state.limited && state.quality>0;
        view.contacts=!state.limited && state.quality>=2;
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
    void setDisplayTarget(unsigned hz) {
        if(hz!=options_.view.targetHz) {
            options_.view.targetHz=hz;
            options_.view.displayed.reset();
            resetClock();
        }
    }
    bool idle() const {
        if(edit_.take.active) return edit_.busy() || (edit_.take.still &&
            (edit_.selected>MovieEdit::end || (!input_.pressed(Key::left) && !input_.pressed(Key::right))));
        if(photo_.active) return !photo_.busy() && !input_.pressed(Key::left) && !input_.pressed(Key::right);
        if(playback_.active) return playback_.still && !input_.pressed(Key::left) && !input_.pressed(Key::right);
        if(duel_) return options_.view.duel.finished;
        if(garage_) return !garage_->moving();
        if(options_.view.podium()) return false;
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
    PitRadio radio_;
    std::shared_ptr<DrivingKeyboard> keyboard_=std::make_shared<DrivingKeyboard>();
    std::unique_ptr<Simulation> simulation_;
    RivalTrails traffic_;
    std::unique_ptr<Garage> garage_;
    std::unique_ptr<DuelSession> duel_;
    void openGarage(bool resume);
    void leaveGarage(Garage::Result result);
    GarageHit locate(float x,float y) const;
    void syncSession();
    void pauseInput();
    void resetClock();
    ReviewPanel review_;
    std::unique_ptr<CornerPractice> rehearsal_;
    FixedClock drillClock_;
    SteeringInput drillSteering_;
    double baseTime_{};
    struct GradeBook {
        Medal best{};
        std::future<Medal> posting;
        unsigned attempt{};
        bool failed{};
    } grade_;
    void postGrade(DrillView& lesson);
    void collectGrade();
    void startExercise();
    void enterDrill();
    void leaveDrill();
    void driveDrill(Controls input);
    Playback playback_;
    VideoFrame video_;
    Photo photo_;
    void adjustPhoto(Key key);
    void pressPhoto(float x,float y);
    void savePhoto(Request&);
    bool coverage(Key);
    std::shared_ptr<Presentation> presented_;
    void activate(Key key);
    Input input_;
    AdaptiveScale scalePolicy_;
    bool cycleTires_{},reset_{},audioReady_{},change_{},rotating_{};
    unsigned frames_{};
    Clock::time_point last_{},showScaleUntil_{},showRadioUntil_{},tireHold_{};
    float maxKmh_{};
    void openEditor();
    void editMovie(Key);
    void pressEditor(float,float);
    MovieEdit edit_;
    std::unique_ptr<ClipExport> export_; // join before destroying the tape
};
}
