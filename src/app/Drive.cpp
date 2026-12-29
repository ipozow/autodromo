#include "Drive.hpp"
#include "render/DrillLayout.hpp"
#include "DriveSound.hpp"
#include "render/Device.hpp"
#include "render/PhotoLayout.hpp"
#include <cstdio>
#include <TargetConditionals.h>

namespace autodromo {
struct Drive::Presentation {
    std::mutex mutex;
    std::vector<double> seconds;
    Cadence cadence;
    double last{};
    explicit Presentation(unsigned count) : seconds(count,-1) {}
    void display(unsigned index,double stamp) {
        std::lock_guard lock(mutex);
        if(index<seconds.size()) seconds[index]=stamp;
        if(stamp<=last || !std::isfinite(stamp)) return;
        if(last>0) cadence.add((stamp-last)*1000);
        last=stamp;
    }
};
Drive::Drive(MTL::Device* device,const Options& opts)
  :options_(opts),track_(opts.circuit,opts.resources),
   renderer_(device,track_,opts.resources,opts.offscreen?1:opts.frames+opts.warmup,opts.samples,opts.light),
   // The opening garage reads lap times. Defer loading the recording
   // until Start in case another session improves the record.
   simulation_(std::make_unique<Simulation>(track_,opts.scripted,opts.startDistance,true,
                                             opts.session.timed() && !opts.startInGarage,opts.records,
                                             opts.lap,opts.leadSeconds,opts.follow,opts.view.car,opts.driver,opts.session,keyboard_,opts.opponent.get())) {
    syncSession();
    if(opts.startInGarage) openGarage(false);
    presented_=std::make_shared<Presentation>(opts.frames+opts.warmup);
    if(!opts.offscreen && !opts.noPresent) {
        audioReady_=audio_.start();
        if(!audioReady_) options_.view.audioUnavailable=true;
    }
}
void Drive::syncSession() {
    auto& opts=options_;
    std::snprintf(opts.view.driver.data(),opts.view.driver.size(),"%s",opts.driverName.c_str());
    options_.view.selected=opts.circuit;
    options_.view.session=opts.session;
    options_.view.selectedLight=opts.light;
    options_.view.ghostMode=opts.ghost;
    if(!opts.startInGarage && !change_ && opts.session.event.kind==EventKind::exercise && !rehearsal_)
        startExercise();
    if(opts.duel && !duel_ && !opts.startInGarage && !change_) {
        opts.view.duel.active=true;
        opts.view.duel.friendly=opts.access.friendly();
        opts.view.paused=false;
        keyboard_->clear();
        duel_=std::make_unique<DuelSession>(opts);
    }
}
void Drive::resetClock() {
    last_={};
    std::lock_guard lock(presented_->mutex);
    presented_->cadence={};
    presented_->last=0;
}
void Drive::pauseInput() {
    tireHold_={};
    cycleTires_=false;
    input_.clear();
    simulation_->controls({},true,false,options_.ghost);
}
void Drive::openGarage(bool resume) {
    if(!options_.profiles || change_ || garage_) return;
    auto& view=options_.view;
    if(duel_) {
        duel_.reset();
        options_.duel=false;
        options_.access={};
        view.duel={};
        view.race={};
        view.traffic=nullptr;
        view.rubber={};
        view.trail={};
        traffic_={};
        resume=false;
    }
    pauseInput();
    reset_=false;
    review_={};
    view.paused=true;
    view.sheet=false;
    view.inspecting=false;
    view.ceremony=0;
    simulation_->flushRecords();
    if(audioReady_) audio_.publish({.gain=0});
    Options pending=options_;
    pending.circuit=view.selected;
    pending.light=view.selectedLight;
    pending.session=view.session;
    garage_=std::make_unique<Garage>(pending,track_,resume);
}
void Drive::leaveGarage(Garage::Result result) {
    if(result==Garage::Result::stay) return;
    auto& view=options_.view;
    view.teamRadio=garage_->view().teamRadio;
    if(result==Garage::Result::drive) {
        const auto& picked=garage_->view();
        // Keep the Metal residency set on a change of car or driver. Only
        // a different circuit or sun requires a new scene and light probe.
        change_=picked.driver.circuit!=options_.circuit || picked.light!=options_.light;
        // Open the selected trial once at Start, before the worker drives.
        // Resume keeps the current run and its reference intact.
        bool reset=!options_.startInGarage || picked.session.timed() || picked.driver.id!=options_.driver ||
                    picked.driver.car!=view.car || picked.session!=options_.session;
        if(!options_.startInGarage) options_.startDistance=-43;
        garage_->apply(options_);
        radio_.reset();
        if(!change_ && reset) {
            simulation_.reset();
            simulation_=std::make_unique<Simulation>(track_,false,options_.startDistance,true,options_.session.timed(),
                options_.records,0,0,false,view.car,options_.driver,options_.session,keyboard_,options_.opponent.get());
        }
        view.trial={};
        view.race={};
        view.retired=false;
        view.pose={};
        view.trail={};
        view.traffic=nullptr;
        view.time=0;
    } else options_.driverName=garage_->view().driver.name;
    syncSession();
    release();
    garage_.reset();
    input_.clear();
    view.paused=false;
    resetClock();
}
GarageHit Drive::locate(float x,float y) const {
    const auto& view=options_.view;
    if(!garage_ || !view.width || !view.height) return {};
    GarageLayout layout(garage_->view(),view.width,view.height,view.touch.screen);
    return layout.at(x*view.width,y*view.height);
}
bool Drive::hover(float x,float y) {
    return garage_ && garage_->hover(locate(x,y));
}
void Drive::press(float x,float y) {
    if(change_) return;
    if(garage_) {
        auto hit=locate(x,y);
        rotating_=hit.action==GarageAction::orbit;
        if(!rotating_ && hit.action!=GarageAction::none) leaveGarage(garage_->choose(hit));
        return;
    }
    const auto& v=options_.view;
    if(v.podium()) {activate(Key::confirm);return;}
    if(rehearsal_ && v.lesson.done() && !v.touch.screen) {
        float scale=hudScale(v.width,v.height);
        DrillLayout report(v.width/scale,v.height/scale,v.lesson);
        auto action=report.hit(x*v.width/scale,y*v.height/scale);
        if(action!=DrillLayout::none) activate(action==DrillLayout::retry?Key::reset:Key::times);
        return;
    }
    if(duel_ && !playback_.active) {
        if(v.duel.dialog()) {
            float scale=hudScale(v.width,v.height);
            float dx=(x-.5f)*v.width/scale,dy=(y-.5f)*v.height/scale;
            if(std::abs(dx)<261 && dy>50 && dy<108)
                activate(dx<0 && v.duel.leaving?Key::pause:
                         dx<0 && v.duel.hasReplay?Key::replay:Key::confirm);
        }
        return;
    }
    if(playback_.active) {
        if(edit_.take.active) return pressEditor(x,y);
        if(photo_.active) return pressPhoto(x,y);
        PhotoLayout layout(v.width,v.height);
        float scale=layout.scale;
        if(!v.touch.screen && v.hud && layout.button(x*layout.w,y*layout.h)) return activate(Key::inspect);
        if(!v.touch.screen && v.hud && Timeline(v.width,v.height).button(x*layout.w,y*layout.h))
            return activate(Key::lookBack);
        if(y*v.height>v.height-86*scale && v.width>64*scale) {
            playback_.cursor=playback_.duration*saturate((x*v.width-32*scale)/(v.width-64*scale));
        } else activate(Key::handbrake);
        return;
    }
    if(v.race.pending()) {
        ResultsLayout layout(v.width,v.height,v.touch.screen);
        auto button=layout.home;
        button.w=layout.retry.x+layout.retry.w-button.x;
        if(v.paused && button.contains(x*v.width/layout.scale,y*v.height/layout.scale)) activate(Key::pause);
        return;
    }
    if(v.inspecting) {
        InspectionLayout layout(v.width,v.height);
        float px=x*v.width/layout.scale,py=y*v.height/layout.scale;
        rotating_=layout.orbit.contains(px,py);
        if(layout.back.contains(px,py)) activate(Key::inspect);
        return;
    }
    if(v.finished()) {
        ResultsLayout layout(v.width,v.height,v.touch.screen);
        float px=x*v.width/layout.scale,py=y*v.height/layout.scale;
        if(v.onPodium() && layout.podium.contains(px,py)) activate(Key::camera);
        if(layout.retry.contains(px,py)) activate(Key::confirm);
        if(layout.home.contains(px,py)) activate(Key::garage);
        if(layout.inspect.contains(px,py))
            activate(v.touch.screen || py-layout.inspect.y>layout.inspect.h*.5f?Key::replay:Key::inspect);
        return;
    }
    if(v.sheet && !review_.playing && !v.touch.screen) {
        float scale=hudScale(v.width,v.height);
        float dx=(x-.5f)*v.width/scale+458,dy=(y-.5f)*v.height/scale+295;
        if(dx>=335 && dx<894 && dy>=103 && dy<103+v.trial.corner*18)
            review_.selected=1+unsigned((dy-103)/18);
        if(dx>=355 && dx<=566 && dy>=13 && dy<=48) activate(Key::confirm);
        else if(dy>=547 && dy<590 && dx>=28 && dx<151) activate(Key::pause);
        else if(dy>=547 && dy<590 && dx>=612 && dx<760) activate(Key::handbrake);
        else if(dy>=547 && dy<590 && dx>=796 && dx<894) activate(Key::times);
        return;
    }
    if(!v.paused || v.sheet || !options_.profiles || v.touch.screen) return;
    auto scale=hudScale(v.width,v.height);
    float px=(x-.5f)*v.width/scale+362,py=(y-.5f)*v.height/scale+212;
    if(py>365 && py<424 && px>=512) openGarage(true);
    else if(py>365 && py<424 && px<218) activate(Key::pause);
    else if(py>365 && py<424) activate(v.trial.phase==TrialPhase::practice?Key::replay:Key::times);
    else if(px>26 && px<358 && py>301 && py<345) activate(Key::confirm);
    else if(px>26 && px<358 && py>112 && py<190) activate(Key::track);
    else if(px>26 && px<358 && py>194 && py<218) activate(Key::mode);
    else if(px>26 && px<358 && py>=218 && py<244) activate(Key::ghost);
    else if(px>26 && px<358 && py>=244 && py<270) activate(Key::light);
    else if(px>26 && px<358 && py>=270 && py<293 && v.session.racing()) activate(Key::inset);
    else if(px>=410 && px<=697 && py>=316 && py<=354) activate(Key::inspect);
}
void Drive::suspend() {
    if(rehearsal_) leaveDrill();
    if(options_.frames || options_.sessionSmoke) return;
    pauseInput();
    if(edit_.take.active) {
        edit_.take.still=true;
        playback_.wasPaused=true;
        release();
        audio_.publish({.gain=0});
        resetClock();
        return;
    }
    if(duel_) {
        duel_->brake();
        audio_.publish({.gain=0});
        resetClock();
        return;
    }
    options_.view.paused=true;
    options_.view.sheet=false;
    options_.view.ceremony=0;
    playback_={};
    photo_={};
    review_={};
    options_.view.selected=options_.circuit;
    options_.view.session=options_.session;
    options_.view.selectedLight=options_.light;
    audio_.publish({.gain=0});
    release();
    resetClock();
}
bool Drive::steeringLive() const {
    const auto& v=options_.view;
    return !change_ && panel()==Panel::driving && !v.showroom() &&
           !v.lesson.frozen() && !v.finished() && !v.pose.tumble.active &&
           !v.race.pending() && !v.race.countdown() && !v.race.entries[0].assisted() &&
           !v.duel.delayed && (!v.duel.active || (v.duel.joined && !v.duel.rival.empty()));
}
Panel Drive::panel() const {
    if(garage_) return Panel::garage;
    if(edit_.take.active) return Panel::film;
    if(photo_.active) return Panel::photo;
    if(playback_.active) return Panel::replay;
    if(options_.view.duel.dialog()) return Panel::pause;
    auto& view=options_.view;
    if(view.sheet) return review_.playing?Panel::replay:Panel::times;
    return view.paused?Panel::pause:Panel::driving;
}
void Drive::key(Key key,bool held,KeySource source) {
    if(held) options_.view.padHints=false;
    auto physical=drivingKey(key,source);
    if(physical!=DriveKey::count && panel()==Panel::driving && !change_ && !options_.view.finished() &&
       !options_.view.race.pending()) {
        keyboard_->change(physical,held);
        return;
    }
    activate(input_.change(key,held,source));
}
void Drive::button(Button button,bool down) {
    if(down) options_.view.padHints=true;
    auto mapping=panel();
    if(mapping==Panel::driving && options_.session.setup.transmission!=Transmission::automatic &&
       !spec(options_.view.car).electric()) mapping=Panel::manual;
    auto action=input_.change(button,down,mapping);
    if(button==Button::down && panel()==Panel::driving && options_.session.racing() &&
       options_.session.weekend.strategy && options_.view.race.phase==RacePhase::racing) {
        if(action==Key::details) {
            tireHold_=Clock::now();
            return;
        }
        if(!down && tireHold_!=Clock::time_point{}) {
            action=milliseconds(tireHold_)>450?Key::details:Key::times;
            tireHold_={};
        }
    }
    if(options_.view.sheet && button==Button::leftShoulder && action==Key::details) action=Key::confirm;
    if(panel()==Panel::replay && playback_.active && button==Button::menu && action==Key::pause && !options_.view.touch.screen)
        action=Key::inspect;
    if(panel()==Panel::replay && playback_.active && button==Button::leftShoulder && action==Key::details) action=Key::track;
    if(panel()==Panel::pause && options_.view.onPodium() && action==Key::light) action=Key::camera;
    if(panel()==Panel::pause && options_.view.session.racing() && action==Key::times) action=Key::inset;
    if(panel()==Panel::pause && (options_.view.finished() || !options_.session.racing()) &&
       action==Key::ghost) action=Key::replay;
    if(options_.profiles && panel()==Panel::pause && button==Button::up && action==Key::inset)
        action=Key::garage;
    activate(action);
}
void Drive::disconnect() {
    tireHold_={};
    input_.clearPad();
    options_.view.padHints=false;
}
bool Drive::coverage(Key key) {
    auto& view=options_.view;
    if(!playback_.active) {
        if(key!=Key::replay || view.sheet || options_.frames || view.inspecting ||
           (options_.session.timed() && !view.paused)) return false;
        if(view.time<.08f) return true;
        pauseInput();
        playback_={};
        playback_.duration=duel_?duel_->tape().duration():simulation_->tapeDuration();
        if(!playback_.duration) return true;
        playback_.cursor=std::max(0.,playback_.duration-16.);
        playback_.wasPaused=view.paused;
        view.paused=playback_.active=true;
        return true;
    }
    if(edit_.take.active) {
        editMovie(key);
        return true;
    }
    if(key==Key::lookBack && !view.touch.screen) {
        openEditor();
        return true;
    }
    if(photo_.active) {
        adjustPhoto(key);
        return true;
    }
    switch(key) {
        case Key::inspect:
            if(!view.touch.screen) {
                photo_={};
                photo_.active=true;
                input_.clear();
            }
            break;
        case Key::replay:case Key::times:case Key::pause:case Key::confirm:
            view.paused=playback_.wasPaused || view.finished();
            playback_={};
            input_.clear();
            resetClock();
            break;
        case Key::up:case Key::down:
            if(view.race.active() && !view.race.qualifying() && view.race.participants) {
                unsigned count=view.race.participants;
                playback_.subject=(playback_.subject+(key==Key::up?count-1:1))%count;
            }
            break;
        case Key::handbrake:
            if(playback_.cursor>=playback_.duration) playback_.cursor=0;
            playback_.still=!playback_.still;
            break;
        case Key::details:
            playback_.rate=(playback_.rate+1)%Playback::rates.size();
            break;
        case Key::track:case Key::ghost:
            if(duel_) duel_->tape().jump(playback_,key==Key::ghost);
            else simulation_->jump(playback_,key==Key::ghost);
            break;
        case Key::camera:playback_.camera();break;
        case Key::hud:view.hud=!view.hud;break;
        case Key::mute:view.muted=!view.muted;break;
        case Key::garage:
            playback_={};
            openGarage(!view.finished());
            break;
        default:break;
    }
    return true;
}
void Drive::startExercise() {
    auto& v=options_.view;
    auto event=options_.session.event;
    if(event.round>=exercises.size()) throw std::invalid_argument("Ejercicio desconocido");
    const auto& task=exercises[event.round];
    pauseInput();
    auto plan=simulation_->rehearse(false,task.turn);
    if(!plan || plan->exercise!=event) throw std::runtime_error("No se pudo preparar el ejercicio");
    rehearsal_=std::make_unique<CornerPractice>(track_,std::move(*plan));
    drillClock_={};
    drillSteering_.cancel();
    baseTime_=0;
    grade_={};
    try {
        if(garage_) grade_.best=garage_->view().hub.stable.training[event.round];
        else if(options_.driver && !options_.records.empty()) {
            RecordBook book(options_.records,RecordBook::LockWait::none);
            grade_.best=book.stable(options_.driver).training[event.round];
        }
    } catch(const std::exception&) {grade_.failed=true;}
    v.pose=rehearsal_->car().state();
    v.lesson=rehearsal_->view();
    v.sheet=v.paused=false;
}
void Drive::collectGrade() {
    if(!grade_.posting.valid()) return;
    try {
        grade_.best=grade_.posting.get();
        grade_.failed=false;
    } catch(const std::exception&) {grade_.failed=true;}
}
void Drive::postGrade(DrillView& lesson) {
    if(grade_.posting.valid() && grade_.posting.wait_for(std::chrono::seconds(0))==std::future_status::ready)
        collectGrade();
    if(!grade_.posting.valid() && lesson.attempt!=grade_.attempt && lesson.medal>grade_.best) {
        grade_.attempt=lesson.attempt;
        try {
            grade_.posting=std::async(std::launch::async,
                [dir=options_.records,driver=options_.driver,index=lesson.exercise.round,value=lesson.medal] {
                    if(!driver || dir.empty()) throw std::invalid_argument("Falta el perfil de escuela");
                    RecordBook book(dir,RecordBook::LockWait::shutdown);
                    return book.trainingResult(driver,index,value);
                });
        } catch(const std::exception&) {grade_.failed=true;}
    }
    lesson.record=grade_.best;
    lesson.saving=grade_.posting.valid();
    lesson.failed=grade_.failed;
}
void Drive::enterDrill() {
    auto& v=options_.view;
    if(!v.sheet || !review_.selected || options_.frames) return;
    auto plan=simulation_->rehearse(review_.completed,review_.selected);
    if(!plan) return;
    pauseInput();
    rehearsal_=std::make_unique<CornerPractice>(track_,std::move(*plan));
    drillClock_={};
    drillSteering_.cancel();
    baseTime_=v.time;
    v.lesson=rehearsal_->view();
    v.sheet=v.paused=false;
    review_.playing=false;
    resetClock();
}
void Drive::leaveDrill() {
    pauseInput();
    const bool school=rehearsal_->view().studying();
    rehearsal_.reset();
    auto& v=options_.view;
    v.lesson={};
    v.paused=true;
    v.sheet=!school;
    v.session=options_.session;
    auto parent=simulation_->read(review_.completed);
    v.pose=parent.pose;
    v.trial=parent.trial;
    v.time=float(parent.elapsed);
    v.trail=parent.trail;
    v.rubber=std::move(parent.rubber);
    resetClock();
    if(school) {
        collectGrade();
        openGarage(false);
        if(garage_ && grade_.failed) garage_->trainingError();
    }
}
void Drive::driveDrill(Controls input) {
    auto& v=options_.view;
    auto& lesson=*rehearsal_;
    auto time=Clock::now();
    v.steps=0;
    if(!lesson.view().done()) {
        v.steps=drillClock_.advance(v.intervalMs*.001,[&]{
            auto sample=keyboard_->consume();
            if(sample.tap) drillSteering_.press(sample.tap);
            lesson.step(drillSteering_.apply(input,sample.keys,lesson.car().state()));
        });
    }
    v.lesson=lesson.view();
    if(v.lesson.studying()) postGrade(v.lesson);
    v.time=float(baseTime_+lesson.elapsed());
    v.pose=v.lesson.done() || lesson.elapsed()==0?lesson.car().state():lesson.car().sample(drillClock_.blend());
    if(v.lesson.phase==DrillPhase::ready) {
        v.pose=lesson.car().state();
        v.pose.throttle=v.pose.brake=0;
    }
    v.trail=lesson.wake();
    v.rubber={};
    v.trial={};
    v.trial.mode=options_.ghost;
    v.trial.distance=lesson.car().contact().road.distance;
    if(auto ahead=lesson.guide();ahead && options_.ghost!=GhostMode::hidden) {
        v.trial.ghost=ahead->pose;
        v.trial.ghostDistance=ahead->station;
        v.trial.hasGhost=true;
    }
    v.physicsMs=milliseconds(time,Clock::now());
}
void Drive::activate(Key key) {
    if(key==Key::count || change_) return;
    auto& view=options_.view;
    if(garage_) {
        leaveGarage(garage_->key(key,view.padHints));
        return;
    }
    if(duel_) {
        auto& d=view.duel;
        if((playback_.active || d.hasReplay) && coverage(key)) return;
        if(key==Key::pause || key==Key::garage || (key==Key::confirm && d.dialog())) {
            if(d.finished || !d.error.empty() || d.rival.empty() || (d.leaving && key!=Key::pause))
                openGarage(false);
            else {
                d.leaving=!d.leaving;
                keyboard_->clear();
                input_.clear();
                duel_->brake();
            }
            return;
        }
        if(d.dialog() || (key!=Key::camera && key!=Key::reset && key!=Key::hud && key!=Key::details &&
            key!=Key::mute && key!=Key::adaptive && key!=Key::low && key!=Key::medium &&
            key!=Key::high && key!=Key::efficient)) return;
    }
    if(rehearsal_) {
        switch(key) {
            case Key::ghost:
                options_.ghost=options_.ghost==GhostMode::hidden?defaultGhost:GhostMode::hidden;
                view.ghostMode=options_.ghost;
                return;
            case Key::garage:leaveDrill();openGarage(true);return;
            case Key::times:case Key::pause:leaveDrill();return;
            case Key::confirm:case Key::reset:case Key::replay:
                pauseInput();
                rehearsal_->retry();
                drillClock_={};
                drillSteering_.cancel();
                view.lesson=rehearsal_->view();
                resetClock();
                return;
            case Key::camera:case Key::mute:case Key::hud:case Key::details:
            case Key::low:case Key::medium:case Key::high:case Key::adaptive:case Key::efficient:break;
            default:return;
        }
    } else if(view.sheet && key==Key::confirm) {enterDrill();return;}
    if(view.podium()) {
        if(key==Key::mute) view.muted=!view.muted;
        else if(key==Key::hud) view.hud=!view.hud;
        else if(key==Key::confirm || key==Key::camera || key==Key::pause || key==Key::handbrake ||
           key==Key::garage || key==Key::replay || key==Key::inspect) {
            view.ceremony=0;
            input_.clear();
            if(key==Key::garage) openGarage(false);
            else if(key==Key::replay || key==Key::inspect) activate(key);
        }
        return;
    }
    if(view.race.pending() && key!=Key::pause && key!=Key::mute) return;
    if(!duel_ && coverage(key)) return;
    if(view.inspecting) {
        if(key==Key::pause || key==Key::inspect || key==Key::confirm || key==Key::garage) {
            view.inspecting=false;
            input_.clear();
            release();
        }
        return;
    }
    if(key==Key::inspect && view.paused && !view.sheet && !view.touch.screen) {
        const auto& d=view.pose.damage;
        const float side=d.right>d.left?1.f:-1.f;
        view.inspectionAngle=side*degrees(d.front>=d.rear?48.f:132.f);
        view.inspecting=true;
        input_.clear();
        return;
    }
    if(view.finished()) {
        if(key==Key::camera && view.onPodium()) {
            view.ceremony=.0001f;
            last_={};
        }
        else if(key==Key::garage || key==Key::pause) openGarage(false);
        else if(key==Key::confirm && !options_.frames) {
            if(view.race.sport.team && !view.race.sport.remaining) {
                options_.session.sponsor=0;
                view.session.sponsor=0;
            }
            simulation_.reset();
            simulation_=std::make_unique<Simulation>(track_,false,-43,true,options_.session.timed(),
                options_.records,0,0,false,view.car,options_.driver,options_.session,keyboard_,options_.opponent.get());
            view.race={};view.trial={};view.retired=false;view.paused=false;
            view.pose={};view.time=0;view.trail={};view.traffic=nullptr;
            review_={};
            input_.clear();
            resetClock();
        }
        return;
    }
    if(key==Key::garage) {openGarage(true);return;}
    switch(key) {
        case Key::camera:
            if(view.sheet && review_.playing) {review_.lens();break;}
            view.camera=view.camera==Camera::front?Camera::chase:Camera((int(view.camera)+1)%4);
            break;
        case Key::reset: if(!view.paused) reset_=true;break;
        case Key::replay:
            if(!options_.session.timed() || view.paused || (options_.frames && !options_.trialSmoke)) break;
            // Snapshot first. The next display callback resolves whether
            // the last turn belongs to this lap or the one just completed.
            if(!view.trial.corner && !view.trial.last) break;
            pauseInput();
            view.paused=view.sheet=true;
            view.selected=options_.circuit;
            view.session=options_.session;
            review_={};
            review_.playing=true;
            break;
        case Key::times:
            if(!view.paused && options_.session.weekend.strategy && view.race.phase==RacePhase::racing) {
                cycleTires_=true;
                break;
            }
            if(!options_.session.timed() || (options_.frames && !options_.trialSmoke)) break;
            if(view.sheet && review_.playing) {review_.playing=false;break;}
            if(!view.paused) {
                view.paused=true;
                pauseInput();
                view.selected=options_.circuit;
                view.session=options_.session;
            }
            view.sheet=!view.sheet;
            review_={};
            break;
        case Key::inset:
            if(!view.paused && options_.session.racing()) break; // right D-pad requests service
            if(view.paused && !view.sheet && view.session.racing()) view.session.length();
            else if(!options_.session.racing()) view.autoReplay=!view.autoReplay;
            break;
        case Key::ghost:
            if(view.paused && !view.sheet && view.session.racing()) view.session.pace();
            else if(options_.session.timed() || (view.paused && view.session.timed()))
                view.ghostMode=options_.ghost=nextGhost(options_.ghost);
            break;
        case Key::up: case Key::down:
            if(view.sheet) review_.move(key==Key::up?-1:1);
            break;
        case Key::handbrake:
            if(view.sheet) review_.playOrPause();
            break;
        case Key::track:
            if(view.sheet) {review_.switchLap();break;}
            [[fallthrough]];
        case Key::left: case Key::right:
            if(view.sheet && !review_.playing) review_.jump=key==Key::left?-1:1;
            else if(view.paused && !view.sheet && !options_.frames)
                view.selected=cycleCircuit(view.selected,key==Key::left?-1:1);
            break;
        case Key::mode:
            if(view.paused && !view.sheet && !options_.frames) view.session.cycle();
            break;
        case Key::light:
            if(view.paused && !view.sheet && !options_.frames)
                view.selectedLight=nextLight(view.selectedLight);
            break;
        case Key::confirm:
            if(!view.paused || view.sheet || options_.frames) break;
            if(options_.profiles && options_.driver) {
                try {
                    RecordBook(options_.records).choose({options_.driver,view.car,view.selected,view.session.weather,view.session.aids});
                } catch(const std::exception& e) {std::fprintf(stderr,"Selección: %s\n",e.what());}
            }
            if(view.session!=options_.session || view.selected!=options_.circuit) {
                view.session.event={};
                options_.opponent.reset();
            }
            options_.circuit=view.selected;
            options_.session=view.session;
            options_.light=view.selectedLight;
            options_.startDistance=-43;
            view.paused=false;
            view.trial={};
            view.race={};
            change_=true;
            break;
        case Key::pause:
            view.paused=!view.paused;
            view.sheet=false;
            review_={};
            view.selected=options_.circuit;
            view.session=options_.session;
            view.selectedLight=options_.light;
            if(view.paused) pauseInput();
            else {input_.clear();resetClock();}
            break;
        case Key::hud: view.hud=!view.hud;if(!view.hud) view.details=false;break;
        case Key::details:
            if(view.sheet && review_.playing) review_.details=!review_.details;
            else view.details=!view.details;
            break;
        case Key::mute: view.muted=!view.muted;break;
        case Key::add:
            if(!view.sheet) {
                view.teamRadio=!view.teamRadio;
                showRadioUntil_=Clock::now()+std::chrono::milliseconds(1550);
            }
            break;
        case Key::adaptive:
            view.adaptive=true;
            scalePolicy_={};
            showScaleUntil_=Clock::now()+std::chrono::seconds(2);
            break;
        case Key::low: case Key::medium: case Key::high: case Key::efficient:
            // The launch-time --no-fx policy applies even after switching back.
            view.adaptive=false;
            view.preferMSL=key==Key::efficient;
            view.scale=key==Key::low?.67f:(key==Key::high?1.f:.8f);
            showScaleUntil_=Clock::now()+std::chrono::seconds(2);
            break;
        default: break;
    }
}
bool Drive::frame(CA::MetalDrawable* drawable,Controls pad,double targetPresentation,double callbackTime,unsigned latency) {
    auto now=Clock::now();
    auto& req=options_.view;
    req.showScale=now<showScaleUntil_;
    req.showRadio=now<showRadioUntil_ && !req.showScale;
    req.targetPresentation=targetPresentation;
    req.callbackTime=callbackTime;
    req.latency=latency;
    req.intervalMs=last_==Clock::time_point{} ? 0 : milliseconds(last_,now);
    last_=now;
    auto pressed=[this](Key k) {return input_.pressed(k) ? 1.f : 0.f;};
    Controls input{pad.throttle,pad.brake,
        std::clamp(pad.steer,-1.f,1.f),
        pressed(Key::reverse)>0 || pad.reverse,pressed(Key::handbrake)>0 || pad.handbrake};
    input.rack=pad.rack;
    input.slot=pad.slot;
    input.cycleTires=cycleTires_ || pad.cycleTires;
    cycleTires_=false;
    input.pit=pad.pit || pressed(Key::pit) || (req.padHints && pressed(Key::inset));
    input.clutch=std::max(pad.clutch,pressed(Key::clutch));
    input.shift=pad.shift?pad.shift:int(pressed(Key::upshift))-int(pressed(Key::downshift));
    if(rehearsal_) driveDrill(input);
    else if(duel_) {
        auto held=keyboard_->consume();
        if(!held.keys.direction) held.keys.direction=held.tap;
        duel_->frame(req,track_,traffic_,{input,held.keys,reset_});
        reset_=false;
    } else {
        simulation_->controls(req.race.pending()?Controls{}:input,req.paused,reset_,options_.ghost);
        reset_=false;
        auto snapshot=simulation_->read(req.sheet && review_.completed,req.session.racing()?&traffic_:nullptr);
        if(req.sheet) {
            if(!review_.initialized && !snapshot.trial.corner && snapshot.trial.last)
                snapshot.trial=simulation_->read(true).trial;
            review_.sync(snapshot.trial);
            req.selectedTurn=review_.selected;
        }
        req.pose=snapshot.pose;
        req.trail=snapshot.trail;
        req.rubber=std::move(snapshot.rubber);
        req.trial=snapshot.trial;
        if(!req.race.pending() && snapshot.race.pending()) {
            input_.clear();
            keyboard_->clear();
        }
        req.race=snapshot.race;
        req.retired=snapshot.retired;
        req.traffic=req.race.active()?&traffic_:nullptr;
        if(req.finished() && !req.paused && !options_.frames) {
            req.paused=true;
            pauseInput();
            if(req.pose.damage.wrecked()) activate(Key::inspect);
            else if(req.onPodium()) req.ceremony=.0001f;
        } else if(req.podium()) {
            req.ceremony+=float(std::clamp(req.intervalMs,0.,65.))*.001f;
            if(req.ceremony>=Request::ceremonyLength) req.ceremony=0;
        }
        if(req.inspecting)
            rotate(float(std::min(65.,req.intervalMs))*.00033f*(pressed(Key::left)-pressed(Key::right)));
        req.time=float(snapshot.elapsed);
        req.steps=snapshot.steps;
        req.physicsMs=snapshot.physicsMs;
    }
    req.radio=radio_.update(req,garage_ || playback_.active);
    maxKmh_=std::max(maxKmh_,req.pose.kmh());
    // A real-time input session can also render into private textures for
    // regression tests. Only a CAMetalDrawable supplies presentation times.
    if(drawable) {
        req.width=unsigned(drawable->texture()->width());
        req.height=unsigned(drawable->texture()->height());
        auto data=presented_;
        {
            std::lock_guard lock(data->mutex);
            req.displayed=data->cadence;
        }
        auto index=frames_;
        drawable->addPresentedHandler(^(MTL::Drawable* d){
            data->display(index,d->presentedTime());
        });
    }
    if(drawable && !garage_ && !photo_.active) scalePolicy_.update(req,latest());
    std::optional<Request> alternate;
    if(garage_) {
        garage_->receipt(req.race);
        garage_->animate();
        alternate=req;
        alternate->garage=&garage_->view();
        alternate->car=garage_->view().driver.car;
        alternate->session=garage_->view().session;
        alternate->trial={};
        alternate->race={};
        alternate->trail={};
        alternate->traffic=nullptr;
        alternate->pose={};
        alternate->camera=Camera::chase;
        alternate->motion=false;
    } else if(playback_.active) {
        int direction=int(pressed(Key::right)-pressed(Key::left));
        if(edit_.take.active) {
            if(export_ && export_->poll(edit_)) export_.reset();
            edit_.advance(req.intervalMs*.001,direction);
        } else if(!photo_.active) playback_.advance(req.intervalMs*.001,direction);
        auto read=[&](const Playback& player) {
            return duel_?duel_->tape().read(track_,player,video_):simulation_->broadcast(track_,player,video_);
        };
        Playback frame=edit_.take.active?edit_.take:playback_;
        if(photo_.active) {
            photo_.advance(req.width,req.height,direction,float(req.intervalMs*.001));
            frame.cursor=photo_.cursor(frame.cursor,frame.duration);
        }
        bool recorded=read(frame);
        if(recorded && photo_.active && frame.cursor!=playback_.cursor && !photo_.sameTake(video_))
            recorded=read(playback_); // teleport, pit cut or change of driver
        if(recorded) {
            alternate=tvView(req,video_);
            alternate->session=options_.session;
            alternate->selectedLight=options_.light;
            if(edit_.take.active) {
                alternate->muted=!edit_.stereo || req.muted;
                alternate->program=edit_.preview();
                alternate->hud=!edit_.preview() || edit_.overlay;
                if(!edit_.preview()) alternate->edit=&edit_;
            } else if(photo_.active) {
                photo_.compose(*alternate,track_);
                if(photo_.requested && photo_.sample>Photo::samples) savePhoto(*alternate);
            }
        } else {
            export_.reset();
            edit_={};
            photo_={};
            req.paused=playback_.wasPaused || req.finished();
            playback_={};
        }
    } else if(req.sheet && review_.playing) {
        review_.advance(req.intervalMs*.001,pressed(Key::right)-pressed(Key::left));
        if(auto clip=simulation_->review(review_.completed,review_.selected,review_.position,review_.details)) {
            review_.duration=clip->clip.duration;
            alternate=turnView(req,*clip,track_,review_.camera,review_.still);
        } else review_.playing=false;
    } else if(pressed(Key::lookBack) && !req.paused && !req.race.pending()) {
        alternate=req;
        alternate->camera=Camera::front;
    }
    const auto& display=alternate?*alternate:req;
    if(audioReady_) audio_.publish(driveSound(display,&track_));
    renderer_.draw(display,drawable);
    ++frames_;
    bool finished=options_.frames && frames_>=options_.frames+options_.warmup;
    if(finished) {
        simulation_->controls({},true);
        audio_.publish({.gain=0});
    }
    return finished;
}
bool Drive::finish() {
    audio_.stop();
    simulation_->controls({},true);
    simulation_->flushRecords();
    renderer_.drain();
    if(!options_.frames) return true;
    auto data=renderer_.metrics();
    unsigned displayed=0,skipped=0,pending=0;
    {
        std::lock_guard lock(presented_->mutex);
        double last=0;
        for(unsigned i=0;i<data.log.size();++i) {
            double stamp=presented_->seconds[i];
            data.log[i].presentTime=stamp;
            if(i>=options_.warmup) {
                if(stamp<0) ++pending;
                if(stamp==0) ++skipped;
            }
            if(stamp>0) {
                if(last>0) data.log[i].presentMs=(stamp-last)*1000;
                last=stamp;
                if(i>=options_.warmup) ++displayed;
            }
        }
    }
    if(!options_.csv.empty()) data.writeCSV(options_.csv.c_str());
    data.summary(options_.warmup);
    std::printf("Presentation | skipped=%u pending=%u\n",skipped,pending);
    auto snapshot=simulation_->read();
    std::printf("Window | submitted=%u | displayed after warmup=%u/%u | max %.2f km/h | ticks %llu | discarded %.4f s | audio callbacks=%u\n",
                frames_,displayed,options_.frames,maxKmh_,static_cast<unsigned long long>(snapshot.ticks),
                snapshot.discarded,audio_.callbacks());
    bool ok=frames_==options_.frames+options_.warmup && displayed>0;
    if(options_.trialSmoke) {
        const auto& log=data.log;
        bool check=log.size()==170 && displayed>0 &&
            log[0].lap==2 && log[0].hasGhost &&
            log[16].paused && log[16].lap==2 && log[17].lap==1 && log[18].lap==2 &&
            log[21].camera==unsigned(Camera::trackside) && log[21].paused &&
            log[42].simTime>log[21].simTime && log[43].ghostMode==unsigned(GhostMode::previous) &&
            !log[53].hasGhost && log[61].hasGhost &&
            log[70].camera==unsigned(Camera::chase) && log[84].camera==unsigned(Camera::cabin) &&
            !log[106].motion && log[116].simTime!=log[106].simTime &&
            log[135].paused && std::abs(log[135].elapsed-log[16].elapsed)<.00001 &&
            !log[136].paused && log.back().lap==2 && log.back().elapsed>log[16].elapsed &&
            log[147].reviewTurn>0 && log[147].reviewTurn==log[146].corner &&
            log[149].reviewTurn==log[147].reviewTurn && log[161].paused && !log[162].paused &&
            log.back().hasGhost && audioReady_ && audio_.callbacks()>0;
        std::printf("AppKit | lap / result / replay / seek / reference / resume | %s\n",check?"PASS":"FAIL");
        ok=ok && check;
    }
    if(options_.smoke) {
        unsigned cameras=0,scales=0,paused=0;
        bool tap=false,turn=false,overlap=false,centered=false,brake=false,reverse=false;
        for(const auto& row:data.log) {
            cameras|=1u<<row.camera;
            float ratio=float(row.width)/row.outputWidth;
            scales|=ratio<.72f?1u:ratio<.9f?2u:4u;
            paused+=row.paused;
            if(row.presentTime>0) {
                tap|=row.id>=7 && row.id<47 && row.steer<-.001f;
                turn|=row.id>=48 && row.id<=56 && row.steer>.01f;
                overlap|=row.id>56 && row.id<=65 && row.steer<-.01f;
                centered|=row.id>=75 && row.id<=84 && row.steer==0;
            }
            brake|=row.brake>.2f;
            reverse|=row.gear==-1 && row.kmh>1;
        }
        bool controls=cameras==31 && scales==7 && paused==1 && tap && turn && overlap && centered && brake && reverse;
        std::printf("AppKit | camera mask=%u scales=%u paused=%u tap=%d turn=%d overlap=%d centered=%d brake=%d reverse=%d | %s\n",
                    cameras,scales,paused,tap,turn,overlap,centered,brake,reverse,controls?"PASS":"FAIL");
        ok=ok && controls && maxKmh_>2 && snapshot.ticks>60 && audioReady_ && audio_.callbacks()>0;
    }
    std::fflush(stdout);
    return ok;
}
}
