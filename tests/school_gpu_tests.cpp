#include "Check.hpp"
#include "app/Drive.hpp"
#include "render/Device.hpp"
#include "render/DrillLayout.hpp"
#include "sim/RacingLine.hpp"
#include <cstdio>
#include <unistd.h>

using namespace autodromo;
namespace fs=std::filesystem;
namespace {
void exercise(MTL::Device* device,Options opts) {
    Drive game(device,opts);
    auto render=[&](Controls pad={}) {
        auto frame=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        CHECK(!game.frame(nullptr,pad,0,0,0));
    };
    auto press=[&](Key key){game.key(key,true);game.key(key,false);render();};
    auto tap=[&](Button button){game.button(button,true);game.button(button,false);render();};
    CHECK(game.garage());
    render();
    press(Key::career);
    tap(Button::y);
    const Event event{EventKind::exercise,0};
    CHECK(game.garage()->hub.event()==event);
    tap(Button::a);
    CHECK(!game.change() && !game.garage() && !game.paused());
    const auto& d=game.view().lesson;
    CHECK(d.studying() && d.turn==1 && d.phase==DrillPhase::ready && d.path);
    auto position=game.view().pose.position;
    press(Key::reset);
    CHECK(d.attempt==2 && simd_distance(position,game.view().pose.position)<.001f);

    // Generate the instructor's own control stream in a separate world,
    // then play it through ordinary frame-rate analog gamepad input.
    // The Drive session advances on its wall clock and receives no poses.
    Track track(opts.circuit,opts.resources);
    RacingLine path(track);
    TimeTrial reference(track,true,{},0,Car::cala,Weather::dry,{true,true,false,true},event);
    auto plan=reference.rehearse(defaultGhost,false,1);
    CHECK(plan && plan->start);
    auto instructor=*plan->start;
    auto controls=[&] {
        float lead=7+.63f*instructor.state().speed;
        float offset=.82f*path.at(instructor.contact().road.distance+lead).offset;
        return instructor.benchmarkInput(1.f,offset);
    };
    unsigned ticks=0;
    auto start=Clock::now();
    while(!d.done() && milliseconds(start)<18000) {
        auto target=unsigned(std::round(game.view().time*FixedClock::hz));
        while(ticks<target) {
            instructor.step(controls());
            ++ticks;
        }
        render(controls());
    }
    std::printf("Exercise | attempt %u phase %u, %.3fs, brake %.2f m vs %.2f m, %s\n",
        d.attempt,unsigned(d.phase),d.seconds,d.analysis.own.brakeBefore,d.analysis.reference.brakeBefore,medalName(d.medal));
    CHECK(d.phase==DrillPhase::result && d.medal>=Medal::bronze && d.trace);
    auto earned=d.medal;
    // Clicking inside the new chart never activates either action.
    auto scale=hudScale(game.view().width,game.view().height);
    auto w=game.view().width/scale,h=game.view().height/scale;
    DrillLayout report(w,h,d);
    CHECK(report.chart && report.hit(report.center-209,report.top+270)==DrillLayout::retry);
    game.press((report.center+329)/w,(report.top+270)/h);
    CHECK(d.done() && !game.garage());
    game.press((report.center+134)/w,(report.top+270)/h);
    render();
    CHECK(game.garage() && game.garage()->hub.event()==event);
    CHECK(game.garage()->hub.stable.training.front()==earned);
    CHECK(!game.garage()->hub.stable.license && !game.garage()->driver.career.credits);
    press(Key::right);
    CHECK(game.garage()->hub.tier==1);
    press(Key::confirm);
    CHECK(game.change() && game.change()->circuit==Circuit::spa);
    auto next=*game.change();
    Drive spa(device,next);
    CHECK(spa.view().lesson.studying() && spa.view().lesson.exercise.round==3);
    spa.suspend();
    CHECK(spa.garage() && spa.garage()->hub.tier==1 && spa.paused());
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    CHECK(gpu);
    Options opts;
    opts.records=fs::temp_directory_path()/("ad-school-"+std::to_string(getpid()));
    CHECK(fs::create_directory(opts.records));
    opts.resources=argv[1];
    opts.circuit=Circuit::bahia;
    opts.view.width=960;
    opts.view.height=540;
    opts.view.muted=opts.noPresent=opts.circuitExplicit=true;
    opts.samples=2;
    Garage::prepare(opts);
    exercise(gpu.get(),opts);
    fs::remove_all(opts.records);
}
