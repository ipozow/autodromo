#include "Options.hpp"
#include "render/Renderer.hpp"
#include "render/Device.hpp"
#include "sim/LapRun.hpp"
#include <cstdio>

namespace autodromo {
int offscreen(const Options& o) {
    auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    queryDevice(gpu.get()).print();
    Track track(o.circuit,o.resources);
    LapRun run(track,o.startDistance,o.session.timed(),{},o.view.car,0,o.session);
    unsigned total=o.frames+o.warmup;
    Renderer renderer(gpu.get(),track,o.resources,total,o.samples,o.light);
    Request req=o.view;
    RivalTrails traffic;
    req.performance=o.scripted;
    req.selected=o.circuit;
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
        auto now=Clock::now();
        req.intervalMs=i && i!=o.warmup ? milliseconds(last,now):0;
        last=now;
        auto physics=Clock::now();
        if(o.scripted) {
            for(unsigned j=0;j<FixedClock::hz/60;++j) run.step();
        }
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
        req.trial=run.trial.read(o.ghost,o.completed);
        if(o.completed && !req.trial.completed)
            throw std::runtime_error("Aún no se ha completado una vuelta");
        req.time=float(run.ticks)/FixedClock::hz;
        if(o.review) {
            auto replay=run.trial.review(o.ghost,o.completed,o.review,o.cursor,o.view.details);
            if(!replay) throw std::runtime_error("La curva seleccionada aún no tiene registro");
            req=turnView(req,*replay,track,o.view.camera,false);
        }
        renderer.draw(req);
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
    if(!o.csv.empty()) renderer.metrics().writeCSV(o.csv.c_str());
    if(!o.capture.empty()) renderer.saveFrame(o.capture);
    return 0;
}
}
