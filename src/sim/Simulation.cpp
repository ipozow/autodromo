#include "Simulation.hpp"
#include "SteeringInput.hpp"
#include <pthread.h>
#include <utility>

namespace autodromo {
Simulation::Simulation(const Track& track,bool scripted,float startDistance,bool paused,
                       bool timed,std::filesystem::path records,unsigned lap,double at,bool follow)
  :session_(track,startDistance,timed,scripted?std::filesystem::path{}:std::move(records)),
   scripted_(scripted),paused_(paused) {
    if(scripted && (lap || at>0 || follow)) {
        session_.seek(lap,at,follow);
        leadIn_=session_.ticks*FixedClock::period;
    }
    previous_=current_=session_.car.state();
    before_=after_=session_.trial.read();
    trail_=session_.wake();
    boundary_=Timer::now();
    worker_=std::thread(&Simulation::run,this);
}
Simulation::~Simulation() {
    {
        std::lock_guard lock(mutex_);
        stop_=true;
    }
    cv_.notify_one();
    worker_.join();
}
void Simulation::controls(Controls state,bool paused,bool reset,GhostMode mode,int steeringKeys) {
    std::unique_lock lock(mutex_);
    controls_=state;
    steeringKeys_=steeringKeys;
    mode_=mode;
    reset_|=reset;
    if(paused_!=paused || reset) {
        paused_=paused;
        cv_.notify_one();
    }
    // A transition into review must see a stable tape, including the final
    // tick of a batch already in flight. Ordinary driving never waits for it.
    if(paused_ && stepping_) cv_.wait(lock,[&]{return !stepping_ || stop_;});
    if(paused_ && after_.mode!=mode_) before_=after_=session_.trial.read(mode_);
}
Snapshot Simulation::read(bool completed) {
    std::lock_guard lock(mutex_);
    double alpha=std::chrono::duration<double>(Timer::now()-boundary_).count()*FixedClock::hz;
    float blend=paused_ ? 1.f : saturate(float(alpha));
    auto pose=interpolate(previous_,current_,blend);
    auto timing=completed && paused_ && !stepping_?session_.trial.read(mode_,true):blendTrial(before_,after_,blend);
    return {pose,leadIn_+ticks_*FixedClock::period,std::exchange(work_,0.),std::exchange(steps_,0),ticks_,discarded_,timing,trail_};
}
std::optional<TurnReplay> Simulation::review(bool completed,unsigned turn,double position,bool telemetry) {
    std::lock_guard lock(mutex_);
    if(!paused_ || stepping_ || reset_) return {};
    return session_.trial.review(mode_,completed,turn,position,telemetry);
}
void Simulation::run() {
    pthread_setname_np("Autodromo • 240 Hz");
    auto last=Timer::now();
    FixedClock clock;
    SteeringInput steering;
    std::unique_lock lock(mutex_);
    while(!stop_) {
        if(reset_) {
            steering.reset();
            session_.car.reset(session_.car.contact().road.distance);
            previous_=current_=session_.car.state();
            session_.trail.clear();
            trail_.reset();
            session_.trial.recover(session_.car.contact().road.distance);
            before_=after_=session_.trial.read(mode_);
            reset_=false;
        }
        if(paused_) {
            steering.reset();
            cv_.wait(lock,[&]{return stop_ || reset_ || !paused_;});
            last=Timer::now();
            previous_=current_;
            before_=after_;
            continue;
        }
        auto next=last+std::chrono::duration_cast<Timer::duration>(
            std::chrono::duration<double>((1.-clock.blend())*FixedClock::period));
        if(cv_.wait_until(lock,next,[&]{return stop_ || reset_ || paused_;})) continue;
        auto inputs=controls_;
        int keys=steeringKeys_;
        auto mode=mode_;
        auto a=before_,b=after_;
        stepping_=true;
        lock.unlock();
        auto now=Timer::now();
        auto n=clock.advance(std::chrono::duration<double>(now-last).count(),[&]{
            if(scripted_) session_.step();
            else {
                auto command=inputs;
                command.steer=steering.step(inputs.steer,keys,session_.car.state().speed);
                session_.step(command);
            }
            a=b;
            b=session_.trial.read(mode);
        });
        auto cpu=std::chrono::duration<double,std::milli>(Timer::now()-now).count();
        last=now;
        lock.lock();
        stepping_=false;
        if(paused_) cv_.notify_all();
        if(n>0) {
            previous_=session_.car.previous();
            current_=session_.car.state();
            before_=a;
            after_=b;
            trail_=session_.wake();
            boundary_=now-std::chrono::duration_cast<Timer::duration>(
                std::chrono::duration<double>(clock.blend()*FixedClock::period));
            ticks_=clock.ticks();
            work_+=cpu;
            steps_+=n;
            discarded_=clock.discarded();
        }
    }
}
}
