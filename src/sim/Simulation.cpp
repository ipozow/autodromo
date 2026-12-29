#include "Simulation.hpp"
#include <pthread.h>
#include <utility>

namespace autodromo {
Simulation::Simulation(const Track& track,bool scripted,float startDistance,bool paused,
                       bool timed,std::filesystem::path records,unsigned lap,double at,bool follow,Car model,DriverID driver,
                       SessionConfig config,std::shared_ptr<DrivingKeyboard> keyboard,
                       const SharedLap* opponent)
  :session_(track,startDistance,timed,scripted?std::filesystem::path{}:std::move(records),model,driver,config,opponent),
   keyboard_(std::move(keyboard)),scripted_(scripted),paused_(paused) {
    if(scripted && (lap || at>0 || follow)) {
        session_.seek(lap,at,follow);
        leadIn_=session_.ticks*FixedClock::period;
    }
    previous_=current_=session_.car.state();
    before_=after_=session_.trial.read();
    raceBefore_=raceAfter_=session_.field();
    retired_=session_.retired();
    trail_=session_.wake();
    rubber_=session_.rubber.snapshot();
    if(session_.race) session_.race->readTrails(traffic_);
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
void Simulation::controls(Controls state,bool paused,bool reset,GhostMode mode) {
    std::unique_lock lock(mutex_);
    controls_=state;
    if(paused || reset) {
        if(keyboard_) {
            if(paused) keyboard_->clear();
            else keyboard_->consume(); // discard a pending tap, keep physical holds through recovery
        }
        clearSteering_=true;
    }
    mode_=mode;
    // Publish a changed reference while the worker is still parked. The
    // first frame after leaving the garage can precede the first 240 Hz step.
    if(paused_ && !paused && !stepping_ && after_.mode!=mode_)
        before_=after_=session_.trial.read(mode_);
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
double Simulation::tapeDuration() {
    std::lock_guard lock(mutex_);
    return paused_ && !stepping_?session_.tape.duration():0.;
}
void Simulation::jump(Playback& replay,bool next) {
    std::lock_guard lock(mutex_);
    if(paused_ && !stepping_ && !reset_) session_.tape.jump(replay,next);
}
bool Simulation::broadcast(const Track& track,const Playback& replay,VideoFrame& target) {
    std::lock_guard lock(mutex_);
    return paused_ && !stepping_ && !reset_ && session_.tape.read(track,replay,target);
}
void Simulation::flushRecords() {
    std::unique_lock lock(mutex_);
    if(!paused_ || stepping_) return;
    if(raceAfter_.saving || raceAfter_.saveFailed) {
        // A garage transition may follow the finish immediately. Ask the
        // worker to try now and give a fast commit time to reach the menu.
        awardRequested_=true;
        cv_.notify_all();
        cv_.wait_for(lock,std::chrono::milliseconds(35),[&]{return !awardRequested_ || stop_;});
        return;
    }
    session_.trial.flush();
    before_=after_=session_.trial.read(mode_);
}
Snapshot Simulation::read(bool completed,RivalTrails* traffic) {
    std::lock_guard lock(mutex_);
    double alpha=std::chrono::duration<double>(Timer::now()-boundary_).count()*FixedClock::hz;
    float blend=paused_ ? 1.f : saturate(float(alpha));
    if(traffic) {
        for(unsigned i=0;i<rivals;++i) {
            if(traffic_[i]) (*traffic)[i]=*traffic_[i];
            else (*traffic)[i].reset();
        }
    }
    auto pose=raceAfter_.complete() || raceAfter_.pending()?current_:interpolate(previous_,current_,blend);
    auto timing=completed && paused_ && !stepping_?session_.trial.read(mode_,true):blendTrial(before_,after_,blend);
    return {pose,leadIn_+ticks_*FixedClock::period,std::exchange(work_,0.),std::exchange(steps_,0),ticks_,discarded_,timing,trail_,interpolateRace(raceBefore_,raceAfter_,blend),retired_,rubber_};
}
std::optional<DrillPlan> Simulation::rehearse(bool completed,unsigned turn) {
    std::lock_guard lock(mutex_);
    if(!paused_ || stepping_ || reset_) return {};
    return session_.trial.rehearse(mode_,completed,turn);
}
std::optional<TurnReplay> Simulation::review(bool completed,unsigned turn,double position,bool telemetry) {
    std::lock_guard lock(mutex_);
    if(!paused_ || stepping_ || reset_) return {};
    return session_.trial.review(mode_,completed,turn,position,telemetry);
}
void Simulation::retryAward(std::unique_lock<std::mutex>& lock) {
    using namespace std::chrono_literals;
    constexpr std::array delays{60ms,140ms,300ms,600ms,1200ms,2400ms,3000ms};
    auto requested=[&]{return stop_ || awardRequested_;};
    // The race is frozen. Keep the worker available while the driver
    // inspects the standings, even if the display link has been paused.
    unsigned next=0;
    while(!stop_ && raceAfter_.saveFailed) {
        if(next<delays.size()) {
            raceAfter_.saving=true;
            raceAfter_.saveFailed=false;
            if(!cv_.wait_for(lock,delays[next],requested)) ++next;
        } else cv_.wait(lock,requested);
        if(stop_) return;
        lock.unlock();
        session_.retryAward();
        lock.lock();
        raceBefore_=raceAfter_=session_.field();
        awardRequested_=false;
        cv_.notify_all();
    }
}
void Simulation::run() {
    pthread_setname_np("Autodromo • 240 Hz");
    // The render callback samples this worker. A delayed update costs
    // input latency even when the renderer itself meets its deadline.
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE,0);
    auto last=Timer::now();
    FixedClock clock;
    SteeringInput steering;
    std::unique_lock lock(mutex_);
    while(!stop_) {
        if(reset_) {
            session_.recover();
            raceBefore_=raceAfter_=session_.field();
            previous_=current_=session_.car.state();
            trail_.reset();
            if(session_.race) session_.race->readTrails(traffic_);
            before_=after_=session_.trial.read(mode_);
            reset_=false;
        }
        if(paused_) {
            cv_.wait(lock,[&]{return stop_ || reset_ || !paused_;});
            last=Timer::now();
            previous_=current_;
            raceBefore_=raceAfter_;
            before_=after_;
            continue;
        }
        auto next=last+std::chrono::duration_cast<Timer::duration>(
            std::chrono::duration<double>((1.-clock.blend())*FixedClock::period));
        if(cv_.wait_until(lock,next,[&]{return stop_ || reset_ || paused_;})) continue;
        auto inputs=controls_;
        if(std::exchange(clearSteering_,false)) steering.cancel();
        auto mode=mode_;
        auto a=before_,b=after_;
        RaceView racersA{},racersB{};
        if(session_.race) racersB=raceAfter_;
        stepping_=true;
        lock.unlock();
        auto now=Timer::now();
        auto n=clock.advance(std::chrono::duration<double>(now-last).count(),[&]{
            if(scripted_) session_.step();
            else {
                // Re-read even during catch-up, so a release is never held
                // for the rest of a long batch of fixed physics steps.
                auto sample=keyboard_?keyboard_->consume():DrivingKeyboard::Sample{};
                if(sample.tap) steering.press(sample.tap);
                session_.step(steering.apply(inputs,sample.keys,session_.car.state()));
            }
            a=b;
            b=session_.trial.read(mode);
            if(session_.race) {racersA=racersB;racersB=session_.field();}
        });
        auto marks=session_.rubber.snapshot();
        auto cpu=std::chrono::duration<double,std::milli>(Timer::now()-now).count();
        last=now;
        lock.lock();
        stepping_=false;
        if(paused_) cv_.notify_all();
        if(n>0) {
            retired_=session_.retired();
            previous_=session_.car.previous();
            current_=session_.car.state();
            before_=a;
            after_=b;
            if(session_.race) {
                raceBefore_=racersA;
                raceAfter_=racersB;
                session_.race->readTrails(traffic_);
            }
            trail_=session_.wake();
            rubber_=std::move(marks);
            boundary_=now-std::chrono::duration_cast<Timer::duration>(
                std::chrono::duration<double>(clock.blend()*FixedClock::period));
            ticks_=clock.ticks();
            work_+=cpu;
            steps_+=n;
            discarded_=clock.discarded();
            if(raceAfter_.saveFailed) retryAward(lock);
        }
    }
    lock.unlock();
    session_.retryAward(true);
}
}
