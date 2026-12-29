#import <Foundation/Foundation.h>
#include "app/SessionCheck.hpp"
#include "render/Device.hpp"
#include "Check.hpp"
#include <unistd.h>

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
void garage(MTL::Device* gpu,Options config) {
    using A=GarageAction;
    using Page=GaragePage;
    namespace fs=std::filesystem;
    auto path=fs::temp_directory_path()/("ad-session-"+std::to_string(getpid()));
    CHECK(fs::create_directory(path));
    config.records=path;
    config.offscreen=false;
    Garage::prepare(config);
    config.offscreen=true;
    auto click=[](Drive& game,GarageAction action,unsigned i=0){
        auto& v=game.view();
        CHECK(game.garage());
        GarageLayout layout(*game.garage(),v.width,v.height,v.touch.screen);
        auto b=layout.box(action,i);
        CHECK(b.w>0 && b.h>0);
        float x=(b.x+b.w*.5f)*layout.scale/v.width;
        float y=(b.y+b.h*.5f)*layout.scale/v.height;
        game.hover(x,y);
        game.press(x,y);
        game.release();
    };
    auto pad=[](Drive& game,Button button) {
        game.button(button,true);
        game.button(button,false);
    };
    {
        Drive game(gpu,config);
        submit(game);
        CHECK(game.panel()==Panel::garage && game.idle() && !game.steeringLive());
        game.press(.58f,.41f);
        CHECK(game.rotating());
        game.rotate(.18f);
        game.release();
        CHECK(game.garage()->orbit>1);
        click(game,A::drivers);
        click(game,A::add);
        game.type("Río");
        click(game,A::accept);
        CHECK(game.garage()->driver.name=="Río" && game.garage()->driver.id==2);
        click(game,A::previousCar);
        submit(game);
        CHECK(!game.idle());
        click(game,A::start);
        CHECK(!game.garage() && !game.paused() && !game.change() && game.view().car==Car::cala);
        submit(game,{.throttle=1});
        CHECK(game.view().trial.phase==TrialPhase::approach && game.view().trial.best==0);
        game.key(Key::add,true);
        game.key(Key::add,false);
        submit(game);
        CHECK(game.view().showRadio && !game.view().teamRadio && game.view().radio.call==Call::none);
        game.key(Key::garage,true);
        game.key(Key::garage,false);
        CHECK(game.garage() && game.garage()->canResume && !game.garage()->teamRadio);
        click(game,A::settings);
        click(game,A::aid,4);
        click(game,A::done);
        CHECK(game.garage()->teamRadio);
        submit(game);
        auto when=game.view().time;
        click(game,A::resume);
        submit(game);
        CHECK(!game.paused() && game.view().time>=when && game.view().teamRadio);
        pad(game,Button::menu);
        pad(game,Button::up);
        CHECK(game.garage());
        pad(game,Button::leftShoulder);
        pad(game,Button::rightShoulder);
        pad(game,Button::a);
        CHECK(game.change() && game.change()->circuit==Circuit::bahia && game.change()->light==Light::afternoon);
        CHECK(!game.change()->view.garage && !game.change()->startInGarage);
        config=*game.change();
        finish(game);
    }
    auto& model=config.view.car;
    double best{};
    CHECK(config.driver==2 && model==Car::cala);
    {
        // Complete two physically simulated laps outside the real-time worker.
        Track track(config.circuit,config.resources);
        LapRun run(track,-43,true,path,model,config.driver);
        run.seek(3,0,true);
        best=run.trial.read().best;
        CHECK(best>0);
    }
    config.offscreen=false;
    config.view.car=Car::filo;
    config.driver=1;
    Garage::prepare(config);
    CHECK(config.view.car==Car::cala && config.driver==2);
    config.offscreen=true;
    config.view.width=1266;
    config.view.height=585;
    {
        Drive game(gpu,config);
        phone::State mobile;
        mobile.screen={844,390,47,0,47,21};
        game.touchState(mobile);
        submit(game);
        CHECK(game.garage()->history.total==2 && game.garage()->history.best==best);
        click(game,A::history);
        click(game,A::lap);
        submit(game);
        CHECK(game.garage()->page==Page::lap);
        click(game,A::home);
        CHECK(game.garage()->ghost==GhostMode::best);
        click(game,A::start);
        submit(game);
        CHECK(game.view().trial.best==best && game.view().trial.storage==RecordStatus::saved);
        CHECK(game.view().trial.mode==GhostMode::best);
        game.key(Key::garage,true);
        game.key(Key::garage,false);
        click(game,A::drivers);
        click(game,A::driver,0);
        CHECK(!game.garage()->canResume && game.garage()->history.total==0);
        click(game,A::track);
        click(game,A::route,1);
        click(game,A::previousCar);
        CHECK(game.garage()->history.total==0 && game.garage()->driver.car==Car::cala);
        click(game,A::start);
        submit(game);
        CHECK(game.view().trial.best==0 && !game.view().trial.hasGhost);
        CHECK(std::string_view(game.view().driver.data())=="Piloto 1");
        finish(game);
    }
    fs::remove_all(path);
}
void garageReference(MTL::Device* gpu,Options config) {
    namespace fs=std::filesystem;
    auto path=fs::temp_directory_path()/("ad-reference-"+std::to_string(getpid()));
    CHECK(fs::create_directory(path));
    config.records=path;
    {
        RecordBook db(path);
        db.create("Iris");
        db.choose({1,Car::bruma,Circuit::bahia,Weather::storm,{.traction=true}});
    }
    config.offscreen=false;
    Garage::prepare(config);
    config.offscreen=true;
    Track track(config.circuit,config.resources);
    auto record=[&](float pace) {
        LapRun other(track,-43,true,path,config.view.car,config.driver,config.session);
        while(other.trial.lap()<2 && other.ticks<150*FixedClock::hz)
            other.step(other.car.benchmarkInput(pace));
        other.trial.flush();
        auto result=other.trial.read();
        CHECK(result.lap==2 && result.improved && result.reward==lapReward());
        return result.best;
    };
    auto first=record(.81f);
    double newest{};
    {
        Drive game(gpu,config);
        auto press=[&](Key key) {game.key(key,true);game.key(key,false);};
        submit(game);
        CHECK(game.garage() && game.garage()->history.best==first);
        auto second=record(.91f);
        press(Key::drivers);press(Key::down);press(Key::confirm);
        CHECK(game.garage() && game.garage()->driver.id==2 && !game.garage()->history.total);
        press(Key::drivers);press(Key::up);press(Key::confirm);
        CHECK(game.garage() && game.garage()->driver.id==1 && game.garage()->history.best==second);
        press(Key::confirm);
        submit(game);
        CHECK(!game.garage() && game.view().trial.best==second && game.view().trial.reference==second);
        // A faster external save cannot replace a running comparison on Resume.
        press(Key::garage);
        CHECK(game.garage() && game.garage()->canResume);
        newest=record(.99f);
        press(Key::pause);
        submit(game);
        CHECK(!game.paused() && game.view().trial.reference==second);
        press(Key::garage);
        press(Key::confirm);
        submit(game);
        CHECK(game.view().trial.reference==newest);
        finish(game);
    }
    config.startInGarage=false;
    {
        Drive direct(gpu,config);
        submit(direct);
        CHECK(!direct.garage() && direct.view().trial.reference==newest);
        submit(direct);
        finish(direct);
    }
    CHECK(RecordBook(path).career(1).laps==3 && !RecordBook(path).career(2).laps);
    fs::remove_all(path);
}
void classified(MTL::Device* gpu,Options config,bool returnHome) {
    // Start at the end of a complete simulated race. Exercise the exact
    // button rectangles used by UIKit, including the landscape safe area.
    config.scripted=true;
    config.leadSeconds=315;
    config.profiles=true;
    config.driverName="Invitado";
    config.circuit=Circuit::spa;
    config.session={Discipline::race,1,returnHome?0u:2u};
    config.view.width=1266;
    config.view.height=585;
    Drive game(gpu,config);
    phone::State mobile;
    mobile.screen={844,390,47,0,47,21};
    game.touchState(mobile);
    submit(game);
    const auto& view=game.view();
    CHECK(view.race.complete() && view.race.entries[0].finish>0);
    if(returnHome) CHECK(view.onPodium());
    if(view.onPodium()) {
        CHECK(view.podium() && !game.idle());
        double seconds=view.race.seconds;
        bool muted=view.muted, graphics=view.hud;
        for(int i=0;i<2;++i) {
            for(auto key:{Key::mute,Key::hud}) {game.key(key,true);game.key(key,false);}
            CHECK(view.podium() && view.muted==(i?muted:!muted) && view.hud==(i?graphics:!graphics));
        }
        game.press(.4f,.5f);
        game.release();
        submit(game);
        CHECK(!view.podium() && game.idle());
        ResultsLayout layout(view.width,view.height,view.touch.screen);
        auto b=layout.podium;
        game.press((b.x+.5f*b.w)*layout.scale/view.width,(b.y+.5f*b.h)*layout.scale/view.height);
        game.release();
        submit(game);
        CHECK(view.podium() && !game.idle());
        for(auto key:{Key::confirm,Key::camera,Key::pause}) {
            game.key(key,true);
            game.key(key,false);
            submit(game);
            CHECK(view.podium()==(key==Key::camera));
        }
        game.button(Button::rightShoulder,true);
        game.button(Button::rightShoulder,false);
        submit(game);
        CHECK(view.podium() && view.race.seconds==seconds);
        game.suspend();
        CHECK(!view.podium() && view.paused && game.idle());
    }
    CHECK(game.idle());
    CHECK(!view.trial.best && !view.trial.hasGhost && !game.garage());
    auto finishTime=view.race.seconds;
    auto tap=[&](Key key) {game.key(key,true);game.key(key,false);submit(game);};
    ResultsLayout buttons(view.width,view.height,view.touch.screen);
    auto tv=buttons.inspect;
    game.press((tv.x+tv.w*.5f)*buttons.scale/view.width,(tv.y+tv.h*.5f)*buttons.scale/view.height);
    game.release();
    submit(game);
    CHECK(game.broadcasting() && game.panel()==Panel::replay && !game.idle() && !game.steeringLive());
    game.scrub(.46f);
    submit(game);
    tap(Key::handbrake);
    CHECK(game.idle());
    tap(Key::ghost);
    CHECK(!game.idle());
    game.button(Button::leftShoulder,true);
    game.button(Button::leftShoulder,false);
    submit(game);
    CHECK(game.panel()==Panel::replay && !game.idle());
    tap(Key::down);
    tap(Key::camera);
    tap(Key::details);
    game.key(Key::left,true);
    submit(game);
    CHECK(!game.idle());
    game.key(Key::left,false);
    tap(Key::replay);
    CHECK(game.panel()==Panel::pause && view.race.seconds==finishTime);
    game.press(.5f,.4f);
    submit(game);
    CHECK(game.paused() && view.race.seconds==finishTime);
    ResultsLayout layout(view.width,view.height,view.touch.screen);
    auto box=returnHome?layout.home:layout.retry;
    game.press((box.x+.5f*box.w)*layout.scale/view.width,(box.y+.5f*box.h)*layout.scale/view.height);
    game.release();
    if(returnHome) {
        submit(game);
        CHECK(game.garage() && !game.garage()->canResume);
        CHECK(game.garage()->session==config.session && game.garage()->driver.circuit==config.circuit);
        game.key(Key::pause,true);
        game.key(Key::pause,false);
        CHECK(game.garage());
        game.button(Button::a,true);
        game.button(Button::a,false);
    }
    submit(game);
    CHECK(!game.change() && !game.garage() && !game.paused());
    CHECK(view.race.countdown() && view.race.position==4 && view.session==config.session);
    game.button(Button::menu,true);
    game.button(Button::menu,false);
    submit(game);
    CHECK(game.paused() && game.idle() && !view.sheet);
    game.button(Button::x,true);
    game.button(Button::x,false);
    game.button(Button::y,true);
    game.button(Button::y,false);
    CHECK(view.session.laps==3 && view.session.level==(config.session.level+1)%3);
    game.button(Button::b,true);
    game.button(Button::b,false);
    submit(game);
    CHECK(!view.paused && view.session==config.session && view.race.countdown() && !game.steeringLive());
    finish(game);
}
void paddles(MTL::Device* gpu,Options config) {
    config.session={Discipline::race,3,1};
    config.session.weekend.strategy=true;
    config.session.setup.transmission=Transmission::clutch;
    Drive game(gpu,config);
    auto& view=game.view();
    auto waitFor=[&](auto condition,double limit,Controls controls={}) {
        auto until=Clock::now()+std::chrono::duration<double>(limit);
        do {
            submit(game,controls);
            if(condition()) return;
            std::this_thread::sleep_for(15ms);
        } while(Clock::now()<until);
        CHECK(condition());
    };
    waitFor([&]{return view.race.phase==RacePhase::racing;},7);
    CHECK(!view.race.entries[0].callPit);
    game.button(Button::down,true);
    game.button(Button::down,false);
    waitFor([&]{return view.race.entries[0].choice==Compound::road;},2);
    CHECK(!view.details);
    game.button(Button::right,true);
    waitFor([&]{return view.race.entries[0].callPit;},2);
    game.button(Button::right,false);
    auto phase=view.race.seconds;
    waitFor([&]{return view.race.seconds>phase+.05;},2);
    waitFor([&]{return !view.race.entries[0].callPit;},2,{.pit=true});
    game.button(Button::x,true);
    game.button(Button::rightShoulder,true);
    waitFor([&]{return view.pose.gear==2;},2);
    game.button(Button::rightShoulder,false);
    game.button(Button::x,false);
    phase=view.race.seconds;
    waitFor([&]{return view.race.seconds>phase+.38;},2);
    waitFor([&]{return view.pose.gear==1;},2,{.shift=-1,.clutch=1});
    finish(game);
}
void keyboard(MTL::Device* gpu,Options config) {
    config.view.car=Car::filo;
    Drive game(gpu,config);
    submit(game);
    auto& v=game.view();
    CHECK(game.panel()==Panel::driving && v.selected==Circuit::panorama && game.steeringLive());
    CHECK(v.trial.phase==TrialPhase::approach && v.session.timed() && v.autoReplay);
    CHECK(v.ghostMode==GhostMode::best && !v.trial.hasGhost);
    game.key(Key::replay,true);
    game.key(Key::replay,false);
    CHECK(game.panel()==Panel::driving);
    // Two edges between submissions used to leave the wheel straight.
    constexpr auto arrows=KeySource::arrows;
    game.key(Key::right,true,arrows);
    game.key(Key::right,false,arrows);
    std::this_thread::sleep_for(35ms);
    submit(game);
    CHECK(v.pose.steer>.001f);
    // Deliver a key-up on GameController's queue during a stalled frame.
    // Do not pump the main run loop or send an AppKit key-up until later.
    GCController* device=[GCController controllerWithExtendedGamepad];
    auto queue=dispatch_queue_create("Autodromo.release",DISPATCH_QUEUE_SERIAL);
    device.handlerQueue=queue;
    auto* virtualKey=device.extendedGamepad.buttonX;
    for(auto turn:{Key::left,Key::right}) {
        auto sign=turn==Key::left?-1:1;
        releaseOnKeyUp(virtualKey,drivingKey(turn,arrows),game.keyboard());
        [virtualKey setValue:1];
        game.key(turn,true,arrows);
        std::this_thread::sleep_for(100ms);
        submit(game);
        CHECK(v.pose.steer*sign>.02f);
        auto start=v.time;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,20*NSEC_PER_MSEC),queue,^{[virtualKey setValue:0];});
        std::this_thread::sleep_for(220ms);
        submit(game);
        CHECK(v.time>start+.12 && v.pose.steer==0);
        // A delayed AppKit release and the next accelerator press must not
        // restore the stale turn or synthesize an extra tap.
        game.key(turn,false,arrows);
        game.key(Key::up,true);
        game.key(Key::up,false);
        std::this_thread::sleep_for(25ms);
        submit(game);
        CHECK(v.pose.steer==0);
    }
    releaseOnKeyUp(virtualKey,DriveKey::right,{});
    game.key(Key::up,true);
    game.key(Key::left,true);
    auto until=Clock::now()+2s;
    do {
        submit(game);
        std::this_thread::sleep_for(10ms);
    } while((v.pose.speed<1 || v.pose.steer>-.02f) && Clock::now()<until);
    CHECK(v.pose.speed>=1 && v.pose.steer<-.02f);
    // Last key wins, then releasing that arrow restores the held A key.
    for(bool held:{true,false}) {
        game.key(Key::right,held,arrows);
        auto sign=held?1:-1;
        until=Clock::now()+2s;
        do {
            std::this_thread::sleep_for(10ms);
            submit(game);
        } while(v.pose.steer*sign<.02f && Clock::now()<until);
        CHECK(v.pose.steer*sign>=.02f);
    }
    game.suspend();
    submit(game);
    auto pausedTime=v.time;
    CHECK(game.idle() && game.panel()==Panel::pause && !game.steeringLive());
    game.key(Key::inspect,true);
    game.key(Key::inspect,false);
    CHECK(v.inspecting && game.idle());
    auto before=v.inspectionAngle;
    game.key(Key::left,true,arrows);
    CHECK(!game.idle());
    std::this_thread::sleep_for(12ms);
    submit(game);
    game.key(Key::left,false,arrows);
    CHECK(game.idle() && v.inspectionAngle!=before && v.paused && v.time==pausedTime);
    game.button(Button::b,true);
    game.button(Button::b,false);
    CHECK(!v.inspecting && v.paused && game.idle());
    game.button(Button::down,true);
    game.button(Button::down,false);
    CHECK(v.inspecting && v.paused);
    game.key(Key::inspect,true);
    game.key(Key::inspect,false);
    CHECK(!v.inspecting && v.paused);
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
    CHECK(check.step==21 && sessions==3);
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
    CHECK(v.trial.mode==GhostMode::previous && v.trial.hasGhost);
    press(Key::ghost);
    CHECK(v.trial.mode==GhostMode::hidden && !v.trial.hasGhost);
    press(Key::ghost);
    CHECK(v.trial.mode==GhostMode::best && v.trial.hasGhost);
    press(Key::times);
    CHECK(game.panel()==Panel::times && v.trial.elapsed==time);
    auto pc=v.pose;
    press(Key::confirm);
    CHECK(game.panel()==Panel::driving && v.lesson.turn==14 && v.lesson.frozen());
    auto launch=v.pose.position;
    press(Key::reset);
    CHECK(v.lesson.attempt==2 && simd_distance(v.pose.position,launch)<.001f);
    press(Key::pause);
    CHECK(game.panel()==Panel::times && v.trial.elapsed==time && !v.lesson.turn);
    CHECK(simd_distance(pc.position,v.pose.position)<.001f && pc.fuelL==v.pose.fuelL);
    game.button(Button::rightShoulder,true);
    game.button(Button::rightShoulder,false);
    submit(game);
    CHECK(game.panel()==Panel::driving && v.lesson.turn==14 && v.lesson.attempt==1);
    press(Key::times);
    CHECK(game.panel()==Panel::times && v.trial.elapsed==time && v.selectedTurn==14);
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
        @autoreleasepool {garage(gpu.get(),config);}
        @autoreleasepool {garageReference(gpu.get(),config);}
        @autoreleasepool {classified(gpu.get(),config,true);}
        @autoreleasepool {classified(gpu.get(),config,false);}
        @autoreleasepool {paddles(gpu.get(),config);}
        @autoreleasepool {keyboard(gpu.get(),config);}
        @autoreleasepool {review(gpu.get(),config);}
        @autoreleasepool {gamepad(gpu.get(),config);}
    }
}
