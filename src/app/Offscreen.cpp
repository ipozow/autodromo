#include "PitRadio.hpp"
#include "Options.hpp"
#include "Pacing.hpp"
#include "render/Renderer.hpp"
#include "render/Device.hpp"
#include "sim/LapRun.hpp"
#include <cstdio>
#include <dispatch/dispatch.h>
#include <pthread.h>

namespace autodromo {
namespace {
// A strict one-shot dispatch timer avoids the millisecond-scale coalescing
// of ordinary thread sleeps. The synthetic 60 Hz source owns no window.
// Its wake latency remains part of every reported GPU readiness deadline.
class BenchmarkTimer {
    dispatch_semaphore_t signal_;
    dispatch_source_t timer_;
public:
    BenchmarkTimer() {
        signal_=dispatch_semaphore_create(0);
        timer_=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,DISPATCH_TIMER_STRICT,
                                      dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0));
        auto signal=signal_;
        dispatch_source_set_event_handler(timer_,^{dispatch_semaphore_signal(signal);});
        dispatch_source_set_cancel_handler(timer_,^{dispatch_release(signal);});
        dispatch_activate(timer_);
    }
    BenchmarkTimer(const BenchmarkTimer&)=delete;
    BenchmarkTimer& operator=(const BenchmarkTimer&)=delete;
    ~BenchmarkTimer() {
        dispatch_source_cancel(timer_);
        dispatch_release(timer_);
    }
    void wait(double due) {
        for(;;) {
            double remaining=due-uptime();
            if(remaining<=0) return;
            auto delta=std::int64_t(std::ceil(remaining*NSEC_PER_SEC));
            dispatch_source_set_timer(timer_,dispatch_time(DISPATCH_TIME_NOW,delta),DISPATCH_TIME_FOREVER,0);
            dispatch_semaphore_wait(signal_,DISPATCH_TIME_FOREVER);
        }
    }
};
}
int offscreen(const Options& o) {
    // Match the scheduling class of an interactive display callback.
    if(o.paced) pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE,0);
    auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    queryDevice(gpu.get()).print();
    Track track(o.circuit,o.resources);
    LapRun run(track,o.startDistance,o.session.timed(),{},o.view.car,0,o.session);
    unsigned total=o.frames+o.warmup;
    std::vector<double> serial(o.serial?total:0);
    std::vector<FrameRelease> schedule(o.paced?total:0);
    std::optional<BenchmarkTimer> timer;
    if(o.paced) timer.emplace();
    double anchor=0.;
    Renderer renderer(gpu.get(),track,o.resources,total,o.samples,o.light);
    AdaptiveScale scale;
    Request req=o.view;
    VideoFrame tv;
    PitRadio radio;
    RivalTrails traffic;
    req.performance=o.scripted;
    req.selected=o.circuit;
    req.selectedLight=o.light;
    req.session=o.session;
    req.ghostMode=o.ghost;
    run.seek(o.lap,o.leadSeconds,o.follow);
    auto last=Clock::now(),start=last;
    for(unsigned i=0;i<total;++i) {
        auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        if(i==o.warmup) {
            renderer.drain();
            start=Clock::now();
        }
        if(o.paced) {
            // Absolute deadlines never slide after a late frame. Reset only
            // after draining warm-up work. Keep the normal ring in flight.
            unsigned slot=i<o.warmup?i:i-o.warmup;
            if(!slot) anchor=uptime();
            double due=anchor+double(slot)/60.;
            timer->wait(due);
            schedule[i]={due,uptime()};
        }
        auto now=Clock::now();
        req.intervalMs=i && i!=o.warmup ? milliseconds(last,now):0;
        last=now;
        const bool timeline=o.serial || o.paced;
        auto physics=Clock::now();
        auto threadStart=timeline?clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID):0;
        if(o.scripted) {
            for(unsigned j=0;j<FixedClock::hz/60;++j) run.step();
        }
        if(timeline) req.physicsThreadMs=double(clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID)-threadStart)*1.e-6;
        req.physicsMs=o.scripted?milliseconds(physics):0;
        req.steps=o.scripted ? FixedClock::hz/60 : 0;
        req.pose=run.car.state();
        req.retired=run.retired();
        if(run.race) {
            req.race=run.field();
            run.race->readTrails(traffic);
            req.traffic=&traffic;
        }
        req.trail=run.wake();
        req.rubber=run.rubber.snapshot();
        req.trial=run.trial.read(o.ghost,o.completed);
        if(o.completed && !req.trial.completed)
            throw std::runtime_error("Aún no se ha completado una vuelta");
        req.time=float(run.ticks)/FixedClock::hz;
        if(o.scripted) req.radio=radio.update(req);
        if(o.replay.active) {
            if(!run.tape.read(track,o.replay,tv)) throw std::runtime_error("No hay repetición");
            req=tvView(req,tv);
        }
        if(o.review) {
            auto replay=run.trial.review(o.ghost,o.completed,o.review,o.cursor,o.view.details);
            if(!replay) throw std::runtime_error("La curva seleccionada aún no tiene registro");
            req=turnView(req,*replay,track,o.view.camera,false);
        }
        if(o.paced) scale.update(req,renderer.metrics().latest);
        renderer.draw(req);
        // A serial sample includes simulation, encoding, GPU work and the
        // completion wait, without overlap with a previous in-flight frame.
        if(o.serial) {
            renderer.drain();
            // Measure this frame directly, including the first and last.
            serial[i]=milliseconds(now);
        }
    }
    renderer.drain();
    double elapsed=milliseconds(start);
    if(req.race.active()) std::printf("%s | %s | race P%u/%u | lap %u/%u | %.3f s | phase %u\n",
        track.name(),o.session.lineup(),req.race.position,fieldSize,req.race.entries[0].lap,req.race.laps,req.race.seconds,unsigned(req.race.phase));
    if(o.session.timed()) std::printf("%s | lap %u · sector %u · %.3f s · previous %.3f s · delta %+.3f s · station %.1f m · ghost %.1f m\n",
        track.name(),req.trial.lap,req.trial.sector+1,req.trial.elapsed,req.trial.last,req.trial.delta,
        req.trial.distance,req.trial.ghostDistance);
    if(o.scripted) {
        std::printf("Offscreen | %u frames in %.2f ms | %.2f frames/s (not display FPS)\n",
                    o.frames,elapsed,1000*o.frames/elapsed);
        renderer.metrics().summary(o.warmup);
    }
    if(o.paced) {
        const auto& log=renderer.metrics().log;
        if(log.size()!=total) throw std::runtime_error("Faltan fotogramas del reloj de 60 Hz");
        unsigned late=0;
        double peak=0;
        for(unsigned i=o.warmup;i<total;++i) {
            double dt=(log[i].gpuEnd-schedule[i].scheduled)*1000.;
            if(!(dt>0)) throw std::runtime_error("La GPU no entregó un tiempo de finalización válido");
            late+=dt>1000./60.;
            peak=std::max(peak,dt);
        }
        std::printf("60 Hz offscreen | %u/%u late at GPU completion, worst %.3f ms (no presentation)\n",late,o.frames,peak);
    }
    if(!o.csv.empty()) renderer.metrics().writeCSV(o.csv.c_str(),serial,schedule);
    if(!o.capture.empty()) renderer.saveFrame(o.capture);
    return 0;
}
}
