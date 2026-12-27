#include "Drive.hpp"
#include "DriveSound.hpp"
#include "render/Device.hpp"
#include <cstdio>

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
                                             opts.lap,opts.leadSeconds,opts.follow,opts.view.car,opts.driver,opts.session,keyboard_)) {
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
}
void Drive::resetClock() {
    last_={};
    std::lock_guard lock(presented_->mutex);
    presented_->cadence={};
    presented_->last=0;
}
void Drive::pauseInput() {
    input_.clear();
    simulation_->controls({},true,false,options_.ghost);
}
void Drive::openGarage(bool resume) {
    if(!options_.profiles || change_ || garage_) return;
    auto& view=options_.view;
    pauseInput();
    reset_=false;
    review_={};
    view.paused=true;
    view.sheet=false;
    view.inspecting=false;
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
        if(!change_ && reset) {
            simulation_.reset();
            simulation_=std::make_unique<Simulation>(track_,false,options_.startDistance,true,options_.session.timed(),
                options_.records,0,0,false,view.car,options_.driver,options_.session,keyboard_);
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
        if(layout.retry.contains(px,py)) activate(Key::confirm);
        if(layout.home.contains(px,py)) activate(Key::garage);
        if(!v.touch.screen && layout.inspect.contains(px,py)) activate(Key::inspect);
        return;
    }
    if(!v.paused || v.sheet || !options_.profiles || v.touch.screen) return;
    auto scale=hudScale(v.width,v.height);
    float px=(x-.5f)*v.width/scale+362,py=(y-.5f)*v.height/scale+212;
    if(py>365 && py<424 && px>=512) openGarage(true);
    else if(py>365 && py<424 && px<218) activate(Key::pause);
    else if(py>365 && py<424 && v.session.timed()) activate(Key::times);
    else if(px>26 && px<358 && py>301 && py<345) activate(Key::confirm);
    else if(px>26 && px<358 && py>112 && py<190) activate(Key::track);
    else if(px>26 && px<358 && py>194 && py<218) activate(Key::mode);
    else if(px>26 && px<358 && py>=218 && py<244) activate(Key::ghost);
    else if(px>26 && px<358 && py>=244 && py<270) activate(Key::light);
    else if(px>26 && px<358 && py>=270 && py<293 && v.session.racing()) activate(Key::inset);
    else if(px>=410 && px<=697 && py>=316 && py<=354) activate(Key::inspect);
}
void Drive::suspend() {
    if(options_.frames || options_.sessionSmoke) return;
    pauseInput();
    options_.view.paused=true;
    options_.view.sheet=false;
    review_={};
    options_.view.selected=options_.circuit;
    options_.view.session=options_.session;
    options_.view.selectedLight=options_.light;
    audio_.publish({.gain=0});
    release();
    resetClock();
}
Panel Drive::panel() const {
    if(garage_) return Panel::garage;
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
    auto action=input_.change(button,down,panel());
    if(panel()==Panel::pause && options_.view.session.racing() && action==Key::times) action=Key::inset;
    if(options_.profiles && panel()==Panel::pause && button==Button::up && action==Key::inset)
        action=Key::garage;
    activate(action);
}
void Drive::disconnect() {
    input_.clearPad();
    options_.view.padHints=false;
}
void Drive::activate(Key key) {
    if(key==Key::count || change_) return;
    auto& view=options_.view;
    if(garage_) {
        leaveGarage(garage_->key(key,view.padHints));
        return;
    }
    if(view.race.pending() && key!=Key::pause && key!=Key::mute) return;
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
        if(key==Key::garage || key==Key::pause) openGarage(false);
        else if(key==Key::confirm && !options_.frames) {
            simulation_.reset();
            simulation_=std::make_unique<Simulation>(track_,false,-43,true,options_.session.timed(),
                options_.records,0,0,false,view.car,options_.driver,options_.session,keyboard_);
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
                view.selectedLight=Light((unsigned(view.selectedLight)+1)%3);
            break;
        case Key::confirm:
            if(!view.paused || view.sheet || options_.frames) break;
            if(options_.profiles && options_.driver) {
                try {
                    RecordBook(options_.records).choose({options_.driver,view.car,view.selected,view.session.weather,view.session.aids});
                } catch(const std::exception& e) {std::fprintf(stderr,"Selección: %s\n",e.what());}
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
        case Key::low: case Key::medium: case Key::high: case Key::efficient:
            // The launch-time --no-fx policy applies even after switching back.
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
    req.targetPresentation=targetPresentation;
    req.callbackTime=callbackTime;
    req.latency=latency;
    req.intervalMs=last_==Clock::time_point{} ? 0 : milliseconds(last_,now);
    last_=now;
    auto pressed=[this](Key k) {return input_.pressed(k) ? 1.f : 0.f;};
    Controls input{pad.throttle,pad.brake,
        std::clamp(pad.steer,-1.f,1.f),
        pressed(Key::reverse)>0 || pad.reverse,pressed(Key::handbrake)>0 || pad.handbrake};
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
    }
    if(req.inspecting)
        rotate(float(std::min(65.,req.intervalMs))*.00033f*(pressed(Key::left)-pressed(Key::right)));
    req.time=float(snapshot.elapsed);
    req.steps=snapshot.steps;
    req.physicsMs=snapshot.physicsMs;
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
    std::optional<Request> alternate;
    if(garage_) {
        garage_->receipt(req.race);
        garage_->animate();
        alternate=req;
        alternate->garage=&garage_->view();
        alternate->car=garage_->view().driver.car;
        alternate->trial={};
        alternate->race={};
        alternate->trail={};
        alternate->traffic=nullptr;
        alternate->pose={};
        alternate->camera=Camera::chase;
        alternate->motion=false;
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
