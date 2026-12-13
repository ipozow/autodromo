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
   simulation_(track_,opts.scripted,opts.startDistance,true,opts.timed,opts.records,opts.lap,opts.leadSeconds,opts.follow) {
    options_.view.selected=opts.circuit;
    options_.view.timed=opts.timed;
    options_.view.selectedLight=opts.light;
    options_.view.ghostMode=opts.ghost;
    presented_=std::make_shared<Presentation>(opts.frames+opts.warmup);
    if(!opts.offscreen) {
        audioReady_=audio_.start();
        if(!audioReady_) options_.view.audioUnavailable=true;
    }
}
void Drive::suspend() {
    if(options_.frames || options_.sessionSmoke) return;
    input_.clear();
    options_.view.paused=true;
    options_.view.sheet=false;
    review_={};
    options_.view.selected=options_.circuit;
    options_.view.timed=options_.timed;
    options_.view.selectedLight=options_.light;
    simulation_.controls({},true,false,options_.ghost);
    audio_.publish({.gain=0});
    last_={};
    std::lock_guard lock(presented_->mutex);
    presented_->cadence={};
    presented_->last=0;
}
Panel Drive::panel() const {
    auto& view=options_.view;
    if(view.sheet) return review_.playing?Panel::replay:Panel::times;
    return view.paused?Panel::pause:Panel::driving;
}
void Drive::key(Key key,bool held) {
    if(held) options_.view.padHints=false;
    activate(input_.change(key,held));
}
void Drive::button(Button button,bool down) {
    if(down) options_.view.padHints=true;
    activate(input_.change(button,down,panel()));
}
void Drive::disconnect() {
    input_.clearPad();
    options_.view.padHints=false;
}
void Drive::activate(Key key) {
    auto& view=options_.view;
    switch(key) {
        case Key::camera:
            if(view.sheet && review_.playing) {review_.lens();break;}
            view.camera=view.camera==Camera::front?Camera::chase:Camera((int(view.camera)+1)%4);
            break;
        case Key::reset: if(!view.paused) reset_=true;break;
        case Key::replay:
            if(!options_.timed || view.paused || (options_.frames && !options_.trialSmoke)) break;
            // Snapshot first. The next display callback resolves whether
            // the last turn belongs to this lap or the one just completed.
            if(!view.trial.corner && !view.trial.last) break;
            input_.clear();
            view.paused=view.sheet=true;
            view.selected=options_.circuit;
            view.timed=true;
            review_={};
            review_.playing=true;
            break;
        case Key::times:
            if(!options_.timed || (options_.frames && !options_.trialSmoke)) break;
            if(view.sheet && review_.playing) {review_.playing=false;break;}
            if(!view.paused) {
                view.paused=true;
                input_.clear();
                view.selected=options_.circuit;
                view.timed=true;
            }
            view.sheet=!view.sheet;
            review_={};
            break;
        case Key::inset: view.autoReplay=!view.autoReplay;break;
        case Key::ghost:
            if(options_.timed || (view.paused && view.timed))
                view.ghostMode=options_.ghost=GhostMode((unsigned(options_.ghost)+1)%3);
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
                view.selected=view.selected==Circuit::panorama?Circuit::bahia:Circuit::panorama;
            break;
        case Key::mode:
            if(view.paused && !view.sheet && !options_.frames) view.timed=!view.timed;
            break;
        case Key::light:
            if(view.paused && !view.sheet && !options_.frames)
                view.selectedLight=Light((unsigned(view.selectedLight)+1)%3);
            break;
        case Key::confirm:
            if(!view.paused || view.sheet || options_.frames) break;
            options_.circuit=view.selected;
            options_.timed=view.timed;
            options_.light=view.selectedLight;
            options_.startDistance=-43;
            view.paused=false;
            view.trial={};
            change_=true;
            break;
        case Key::pause:
            view.paused=!view.paused;
            view.sheet=false;
            review_={};
            view.selected=options_.circuit;
            view.timed=options_.timed;
            view.selectedLight=options_.light;
            input_.clear();
            if(!view.paused) {
                last_={};
                std::lock_guard lock(presented_->mutex);
                presented_->last=0;
                presented_->cadence={};
            }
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
    Controls input{std::max(pressed(Key::up),pad.throttle),std::max(pressed(Key::down),pad.brake),
        std::clamp(pad.steer,-1.f,1.f),
        pressed(Key::reverse)>0 || pad.reverse,pressed(Key::handbrake)>0 || pad.handbrake};
    int keys=int(input_.pressed(Key::right))-int(input_.pressed(Key::left));
    simulation_.controls(input,req.paused,reset_,options_.ghost,keys);
    reset_=false;
    auto snapshot=simulation_.read(req.sheet && review_.completed);
    if(req.sheet) {
        if(!review_.initialized && !snapshot.trial.corner && snapshot.trial.last)
            snapshot.trial=simulation_.read(true).trial;
        review_.sync(snapshot.trial);
        req.selectedTurn=review_.selected;
    }
    req.pose=snapshot.pose;
    req.trail=snapshot.trail;
    req.trial=snapshot.trial;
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
    if(req.sheet && review_.playing) {
        review_.advance(req.intervalMs*.001,pressed(Key::right)-pressed(Key::left));
        if(auto clip=simulation_.review(review_.completed,review_.selected,review_.position,review_.details)) {
            review_.duration=clip->clip.duration;
            alternate=turnView(req,*clip,track_,review_.camera,review_.still);
        } else review_.playing=false;
    } else if(pressed(Key::lookBack) && !req.paused) {
        alternate=req;
        alternate->camera=Camera::front;
    }
    const auto& display=alternate?*alternate:req;
    if(audioReady_) audio_.publish(driveSound(display));
    renderer_.draw(display,drawable);
    ++frames_;
    bool finished=options_.frames && frames_>=options_.frames+options_.warmup;
    if(finished) {
        simulation_.controls({},true);
        audio_.publish({.gain=0});
    }
    return finished;
}
bool Drive::finish() {
    audio_.stop();
    simulation_.controls({},true);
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
    auto snapshot=simulation_.read();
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
            log[42].simTime>log[21].simTime && log[43].ghostMode==unsigned(GhostMode::best) &&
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
        bool turn=false,brake=false,reverse=false;
        for(const auto& row:data.log) {
            cameras|=1u<<row.camera;
            float ratio=float(row.width)/row.outputWidth;
            scales|=ratio<.72f?1u:ratio<.9f?2u:4u;
            paused+=row.paused;
            turn|=row.steer>.01f;
            brake|=row.brake>.2f;
            reverse|=row.gear==-1 && row.kmh>1;
        }
        bool controls=cameras==31 && scales==7 && paused==1 && turn && brake && reverse;
        std::printf("AppKit | camera mask=%u scales=%u paused=%u turn=%d brake=%d reverse=%d | %s\n",
                    cameras,scales,paused,turn,brake,reverse,controls?"PASS":"FAIL");
        ok=ok && controls && maxKmh_>2 && snapshot.ticks>60 && audioReady_ && audio_.callbacks()>0;
    }
    std::fflush(stdout);
    return ok;
}
}
