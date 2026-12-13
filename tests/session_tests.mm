#import <Foundation/Foundation.h>
#include "app/SessionCheck.hpp"
#include "render/Device.hpp"
#include "Check.hpp"

using namespace autodromo;
using namespace std::chrono_literals;
namespace {
// Same real-time simulation worker, controls, review and Metal 4 submissions
// as interactive driving. There is no display link or sound device here.
void submit(Drive& game,Controls controls={}) {
    @autoreleasepool {
        CHECK(!game.frame(nullptr,controls,0,0,0));
        CHECK(!game.view().displayed && game.view().muted);
    }
}
void finish(Drive& game) {
    CHECK(game.finish());
    auto& sample=game.latest();
    CHECK(sample.id && sample.draws && sample.mainTriangles && sample.gpuMs>0);
    CHECK(sample.presentTime<0 && sample.presentMs<0);
}
void keyboard(MTL::Device* gpu,Options config) {
    Drive game(gpu,config);
    submit(game);
    auto& v=game.view();
    CHECK(game.panel()==Panel::driving && v.selected==Circuit::panorama);
    CHECK(v.trial.phase==TrialPhase::approach && v.timed && v.autoReplay);
    CHECK(v.ghostMode==GhostMode::previous && !v.trial.hasGhost);
    game.key(Key::replay,true);
    game.key(Key::replay,false);
    CHECK(game.panel()==Panel::driving);
    game.key(Key::up,true);
    game.key(Key::left,true);
    auto until=Clock::now()+2s;
    do {
        submit(game);
        std::this_thread::sleep_for(10ms);
    } while((v.pose.speed<1 || v.pose.steer>-.02f) && Clock::now()<until);
    CHECK(v.pose.speed>=1 && v.pose.steer<-.02f);
    game.suspend();
    submit(game);
    auto pausedTime=v.time;
    CHECK(game.idle() && game.panel()==Panel::pause);
    std::this_thread::sleep_for(30ms);
    submit(game);
    CHECK(v.time==pausedTime);
    auto setScale=[&](Key key,float scale,bool preferMSL) {
        game.key(key,true);
        game.key(key,false);
        for(int i=0;i<4;++i) submit(game);
        CHECK(v.time==pausedTime && v.showScale);
        CHECK(v.scale==scale && v.preferMSL==preferMSL && v.useFX==config.view.useFX);
        auto& s=game.latest();
        CHECK(s.width==std::lround(v.width*scale) && s.height==std::lround(v.height*scale));
        if(preferMSL || scale==1) CHECK(!s.metalFX);
    };
    setScale(Key::efficient,.8f,true);
    setScale(Key::medium,.8f,false);
    setScale(Key::low,.67f,false);
    setScale(Key::high,1,false);
    game.key(Key::pause,true);
    game.key(Key::pause,false);
    submit(game);
    CHECK(!game.paused());
    auto prior=v.pose.steer;
    std::this_thread::sleep_for(45ms);
    submit(game);
    CHECK(v.time>pausedTime && v.pose.steer>prior);
    game.key(Key::reset,true);
    game.key(Key::reset,false);
    submit(game);
    until=Clock::now()+2s;
    while(Clock::now()<until && v.pose.speed>.01f) {
        std::this_thread::sleep_for(10ms);
        submit(game);
    }
    CHECK(v.pose.speed<.01f);
    finish(game);
}
void gamepad(MTL::Device* gpu,Options config) {
    auto controller=[GCController controllerWithExtendedGamepad];
    auto pad=controller.extendedGamepad;
    CHECK(pad);
    SessionCheck check;
    std::unique_ptr<Drive> game;
    auto* current=&game;
    auto* counter=&check;
    buttons(controller,^(Button key,bool down) {
        CHECK(*current);
        (*current)->button(key,down);
        if(down) ++counter->presses;
        else ++counter->releases;
    });
    config.sessionSmoke=true;
    unsigned sessions=0;
    for(;;) {
        @autoreleasepool {
            if(!game || game->change()) {
                if(game) {
                    config=*game->change();
                    finish(*game);
                    game.reset();
                }
                config.scripted=config.follow=sessions==0;
                config.lap=sessions==0?2:0;
                config.leadSeconds=sessions==0?118.5f:0;
                game=std::make_unique<Drive>(gpu,config);
                ++sessions;
            }
            submit(*game,axes(pad));
            if(check.next(*game,config,pad)) break;
            // Pump only the run loop of this process, until the scheduled
            // press and release have both arrived. No desktop input events.
            auto deadline=Clock::now()+3s;
            while(check.releases<check.step && Clock::now()<deadline)
                [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
            CHECK(check.releases==check.step && check.presses==check.step);
        }
    }
    buttons(controller,nil);
    CHECK(check.step==18 && sessions==3);
    finish(*game);
    CHECK(game->latest().light==unsigned(Light::sunset));
}
void review(MTL::Device* gpu,Options config) {
    config.lap=2;
    config.scripted=config.follow=true;
    config.leadSeconds=118.5f;
    Drive game(gpu,config);
    submit(game);
    auto& v=game.view();
    CHECK(v.trial.corner==14 && v.trial.hasGhost);
    auto press=[&](Key key) {
        game.key(key,true);
        game.key(key,false);
        submit(game);
    };
    press(Key::replay);
    CHECK(game.panel()==Panel::replay && v.selectedTurn==14);
    auto time=v.trial.elapsed;
    press(Key::handbrake);
    CHECK(game.idle());
    press(Key::ghost);
    CHECK(v.trial.mode==GhostMode::best && v.trial.hasGhost);
    press(Key::ghost);
    CHECK(v.trial.mode==GhostMode::hidden && !v.trial.hasGhost);
    press(Key::ghost);
    CHECK(v.trial.mode==GhostMode::previous && v.trial.hasGhost);
    press(Key::times);
    CHECK(game.panel()==Panel::times && v.trial.elapsed==time);
    press(Key::left);
    CHECK(v.selectedTurn==11 && v.trial.elapsed==time);
    press(Key::right);
    CHECK(v.selectedTurn==14 && v.trial.elapsed==time);
    press(Key::handbrake);
    CHECK(game.panel()==Panel::replay && v.selectedTurn==14);
    press(Key::times);
    press(Key::track);
    CHECK(v.trial.completed && v.trial.lap==1 && v.selectedTurn==23);
    press(Key::track);
    CHECK(!v.trial.completed && v.trial.lap==2 && v.trial.elapsed==time);
    press(Key::up);
    CHECK(v.selectedTurn==13);
    press(Key::handbrake);
    press(Key::camera);
    press(Key::details);
    game.key(Key::right,true);
    std::this_thread::sleep_for(40ms);
    submit(game);
    game.key(Key::right,false);
    submit(game);
    CHECK(game.idle() && v.trial.elapsed==time && game.panel()==Panel::replay);
    finish(game);
    auto& result=game.latest();
    CHECK(result.paused && result.still && result.reviewTurn==13 && result.reviewTime>0);
    CHECK(result.camera==unsigned(Camera::chase));
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    @autoreleasepool {
        auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        CHECK(gpu);
        auto config=arguments(1,argv);
        config.resources=argv[1];
        config.offscreen=config.view.muted=true;
        config.view.width=960;
        config.view.height=600;
        CHECK(config.records.empty() && !config.scripted && !config.frames);
        @autoreleasepool {keyboard(gpu.get(),config);}
        @autoreleasepool {review(gpu.get(),config);}
        @autoreleasepool {gamepad(gpu.get(),config);}
    }
}
