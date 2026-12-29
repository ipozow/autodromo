#include "Drive.hpp"
#include <TargetConditionals.h>
#include <cstdio>

namespace autodromo {
void Drive::openEditor() {
#if !TARGET_OS_IPHONE
    const auto& v=options_.view;
    auto drivers=v.race.active() && !v.race.qualifying()?v.race.participants:1u;
    edit_.begin(playback_,drivers,!v.muted);
    photo_={};
    input_.clear();
    release();
    resetClock();
#endif
}
void Drive::editMovie(Key key) {
    bool back=key==Key::pause || key==Key::times || key==Key::replay || key==Key::lookBack;
    if(export_) {
        if(back) {
            edit_.result=MovieEdit::stopping;
            export_->cancel();
        }
        return;
    }
    if(edit_.preview()) {
        if(back || key==Key::handbrake || key==Key::confirm) edit_.take.still=true;
        return;
    }
    if(back) {
        edit_={};
        input_.clear();
        release();
        resetClock();
        return;
    }
    switch(key) {
        case Key::up:case Key::down:
            edit_.selected=(edit_.selected+(key==Key::up?MovieEdit::controls-1u:1u))%MovieEdit::controls;
            edit_.cue();
            break;
        case Key::left:case Key::right:
            edit_.change(key==Key::left?-1:1);
            break;
        case Key::camera:case Key::details:case Key::hud:case Key::mute:
            edit_.selected=key==Key::camera?MovieEdit::angle:key==Key::details?MovieEdit::rate:
                           key==Key::hud?MovieEdit::graphics:MovieEdit::sound;
            edit_.change(1);
            break;
        case Key::reset:openEditor();break;
        case Key::handbrake:
            edit_.take.cursor=edit_.in;
            edit_.take.still=false;
            release();
            resetClock();
            break;
        case Key::confirm:
#if !TARGET_OS_IPHONE
            input_.clear();
            release();
            edit_.progress=0;
            edit_.file.clear();
            edit_.result=MovieEdit::encoding;
            try {
                export_=ClipExport::start(options_,track_,edit_,[this](const Playback& play,VideoFrame& frame) {
                    return duel_?duel_->tape().read(track_,play,frame):simulation_->broadcast(track_,play,frame);
                });
            } catch(const std::exception& e) {
                edit_.result=MovieEdit::error;
                std::fprintf(stderr,"Video: %s\n",e.what());
            }
#endif
            break;
        default:break;
    }
}
void Drive::pressEditor(float x,float y) {
    if(edit_.preview()) return editMovie(Key::handbrake);
    const auto& v=options_.view;
    Timeline t(v.width,v.height);
    float px=x*t.w,py=y*t.h,dx=px-t.x;
    if(px>=t.w-t.x-154 && px<=t.w-t.x && py>=t.y && py<t.y+41)
        return editMovie(Key::pause);
    if(edit_.busy()) return;
    if(dx>=0 && dx<=t.width) {
        if(py>=t.first && py<t.info) {
            edit_.selected=unsigned((py-t.first)/t.row);
            edit_.cue();
            if(dx<36 || dx>=t.width-36) editMovie(dx<36?Key::left:Key::right);
            return;
        }
        if(py>=t.play && py<t.play+42) return editMovie(Key::handbrake);
        if(py>=t.save && py<t.save+45) return editMovie(Key::confirm);
    }
    if(px>=t.x-12 && px<=t.w-t.x+12 && std::abs(py-t.rail())<26) {
        double time=t.time(px,edit_.take.duration);
        edit_.selected=time<(edit_.in+edit_.out)*.5?MovieEdit::start:MovieEdit::end;
        edit_.mark(time);
        rotating_=true;
    }
}
}
