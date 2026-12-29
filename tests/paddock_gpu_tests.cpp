#include "Check.hpp"
#include "render/Renderer.hpp"
#include "render/Device.hpp"
#include "render/GarageLayout.hpp"
#include "sim/LapRun.hpp"
#include "app/Garage.hpp"
#include "sim/RacingLine.hpp"
#include <unistd.h>
#include <cstdio>

using namespace autodromo;
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto device=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    CHECK(device);
    Track track(Circuit::bahia,argv[1]);
    Renderer renderer(device.get(),track,argv[1],0,4);
    GarageView m;
    m.driver.id=1;
    m.driver.name="Martina";
    m.driver.car=Car::filo;
    m.driver.career={2510,275};
    m.page=GaragePage::hub;
    m.hub.stable.license=1;
    m.hub.stable.certificates[0]=79.132;
    m.hub.stable.results={60.444,160.554,0.,0.};
    m.hub.stable.fleet[2].owned=true;
    m.hub.stable.week=competitionWeek();
    m.session.paint={3,4,63};
    m.session.mode=Discipline::race;
    m.session.weekend={true,true,true,true,true};
    m.driver.circuit=Circuit::bahia;
    for(unsigned i=0;i<210;++i) m.maps[0].points[i]=track.at(i*track.length()/210.f).point/track.length();
    Request request;
    request.width=1366; request.height=768;
    request.paused=true;
    request.car=m.driver.car;
    request.garage=&m;
    auto image=[&](const std::string& name) {
        request.session=m.session;
        renderer.draw(request);
        std::vector<std::byte> rgba(4*request.width*request.height);
        renderer.copyFrame(rgba,request.width*4);
        if(argc==3) renderer.saveFrame(std::filesystem::path(argv[2])/(name+".png"));
        return rgba;
    };
    SteeringWheel wheel;
    m.rig=&wheel;
    m.page=GaragePage::settings;
    image("controls");
    m.page=GaragePage::peripherals;
    m.choice=SteeringWheel::calibrate;
    auto initial=image("no-wheel");
    wheel.enabled=wheel.connected=wheel.pattern=true;
    wheel.installed.fill(true);
    wheel.degrees=900;
    wheel.product="Volante de prueba";
    wheel.poll({.steer=.28f,.pedals={.78f,.25f,.33f},.slot=2});
    auto pedals=image("pedals");
    CHECK(initial!=pedals);
    m.rig=nullptr;
    m.page=GaragePage::hub;
    for(unsigned i=0;i<hubTitles.size();++i) {
        m.hub.tab=HubTab(i);
        if(m.hub.tab==HubTab::dealer) m.hub.row=2;
        else m.hub.row=0;
        image("hub"+std::to_string(i));
    }
    {
        auto saved=m;
        m.hub.tab=HubTab::cups;
        m.hub.row=1;
        m.hub.stable.license=3;
        m.hub.stable.championships[0].season=2;
        auto& cup=m.hub.stable.championships[1];
        cup.post({18,25,8,12,15,10});
        cup.post({15,18,25,10,8,12});
        image("cup-active");
        cup.post({18,8,15,25,10,12});
        m.hub.stable.archive[1].push_back(cup);
        cup=Standings{};
        cup.season=2;
        cup.post({25,18,15,12,10,8});
        m.hub.advanced=true;
        auto season=image("cup-current");
        m.hub.seasonsBack=1;
        auto previous=image("cup-history");
        CHECK(previous!=season);
        auto backup=request;
        request.width=1266;request.height=585;
        request.touch.screen={844,390,47,0,47,21};
        m.driver.name="Guillermo Calderón";
        image("cup-phone");
        request=backup;
        m=saved;
    }
    {
        auto saved=m;
        auto folder=std::filesystem::temp_directory_path()/("ad-practice-"+std::to_string(getpid()));
        CHECK(std::filesystem::create_directory(folder));
        {
            Options opts;
            opts.resources=argv[1];
            opts.records=folder;
            Garage::prepare(opts);
            Garage menu(opts,track,false);
            menu.key(Key::career);
            menu.key(Key::mode);
            m=menu.view();
            image("school-start");
            m.hub.stable.training[0]=Medal::gold;
            m.hub.stable.training[1]=Medal::bronze;
            m.hub.row=1;
            image("school-c");
            m.hub.tier=1;
            image("school-b");
            m.hub.tier=2;m.hub.row=2;
            image("school-a");
            request.touch.screen={568,320,0,0,0,0};
            request.width=1136; request.height=640;
            image("school-phone");
            request.touch={};request.width=1366;request.height=768;
        }
        std::filesystem::remove_all(folder);
        m=saved;
    }
    m.hub.tab=HubTab::dealer;
    m.hub.testing=true;
    m.hub.row=5;
    auto waiting=image("testing");
    auto measure=[&] {
        for(unsigned i=0;i<2;++i) {
            auto rig=m.rigFor(i);
            m.hub.trials[i]=Hub::Trial{rig,rig.measure()};
            CHECK(m.hub.trials[i]->result.complete);
        }
    };
    measure();
    CHECK(image("rotors")!=waiting);
    m.hub.surface=Weather::storm;
    m.hub.row=4;
    measure();
    image("bench");
    request.touch.screen={844,390,47,0,47,21};
    request.width=1688;
    request.height=780;
    image("bench-phone");
    request.touch={};request.width=1366;request.height=768;
    m.hub.tab=HubTab::workshop;
    m.hub.surface=Weather::dry;
    m.hub.advanced=true;
    m.hub.row=7;
    m.session.setup.tune.gearing=3;
    m.session.setup.compound=Compound::soft;
    measure();
    image("compare");
    m.hub.testing=false;
    m.session.setup={};
    m.session.setup.tune={2,-1,3,2,-4,3,-1,-2};
    for(unsigned i=0;i<ChassisSettings::controls().size();++i) {
        m.hub.row=i;
        image("tune"+std::to_string(i));
    }
    m.hub.advanced=false;
    m.hub.tab=HubTab::online;
    m.session.setup.tune={};
    auto& league=m.hub.league;
    league.origin="http://127.0.0.1:8765";
    league.loaded=true;
    league.board={89,12,5,7,2,0,1346,9,3,24,{},{},{},0};
    for(unsigned i=0;i<7;++i)
        league.board.items.push_back({i+1,i==1?"Martina":entrants[1+i%5].name,62.811+i*.472,i+1,94-i});
    league.index=3;
    m.hub.row=2;
    image("standings");
    m.hub.row=4;
    image("ranked");
    league.access.mode=online::Match::host;
    image("host");
    league.access.mode=online::Match::visit;
    m.page=GaragePage::invitation;
    m.input="403123";
    image("keypad");
    m.input.clear();
    m.page=GaragePage::hub;
    league.meeting=online::Category{Circuit::spa,Car::cala,Weather::rain,true};
    league.access.invitation="40312340";
    image("invited");
    league.access={};
    league.meeting.reset();
    m.hub.row=5;
    image("server");
    m.hub.row=6;
    league.board.openings={{{Circuit::spa,Car::bruma,Weather::storm,true},1,1},
                           {{Circuit::panorama,Car::arco,Weather::rain,false},2,1},
                           {{Circuit::bahia,Car::filo,Weather::dry,true},1,0}};
    league.opening=2;
    image("lobby");
    m.hub.row=7;
    for(unsigned i=0;i<7;++i)
        league.board.league.push_back({i+1,i==2?"Martina":entrants[1+i%5].name,1406-30*i,91-i,9-i,19-i,11-i,i==2});
    league.ranked=2;
    image("ladder");
    m.page=GaragePage::server;
    m.input=league.origin;
    m.replaceName=true;
    image("address");
    m.input="https://"+std::string(50,'m')+"."+std::string(58,'w')+".example:65432";
    m.replaceName=false;
    image("longaddress");
    m.input.clear();
    m.page=GaragePage::hub;
    m.hub.row=2;
    m.hub.tab=HubTab::design;
    auto painted=image("competition");
    m.session.sponsor=1;
    auto signedUp=image("surco");
    m.session.sponsor=2;
    auto changed=image("cumbre");
    m.session.sponsor=3;
    auto pro=image("atria");
    auto decalPixels=[&](auto& a,auto& b){
        unsigned pixels=0;
        for(unsigned i=0;i<a.size();i+=4)
            pixels+=std::abs(int(a[i+1])-int(b[i+1]))>24 || std::abs(int(a[i+2])-int(b[i+2]))>24;
        return pixels;
    };
    CHECK(decalPixels(signedUp,painted)>70 && decalPixels(signedUp,changed)>24 && decalPixels(changed,pro)>24);
    m.session.sponsor=0;
    m.session.paint={};
    auto base=image("stock");
    unsigned diff=0;
    for(unsigned i=0;i<base.size();i+=4)
        diff+=std::abs(int(base[i+1])-int(painted[i+1]))>18 || std::abs(int(base[i+2])-int(painted[i+2]))>18;
    CHECK(diff>17000);
    m.hub.row=4;
    m.session.paint={2,0,41,0,14,13,4,0};
    auto bright=image("gloss");
    for(unsigned i=1;i<paintFinishes.size();++i) {
        m.session.paint.finish=i;
        auto finish=image("coat"+std::to_string(i));
        CHECK(decalPixels(bright,finish)>700);
    }
    m.hub.row=1;
    for(unsigned i=5;i<decals.size();++i) {
        m.session.paint.design=i;
        m.session.paint.finish=3;
        m.session.paint.accent=5;
        image("pattern"+std::to_string(i));
    }
    m.page=GaragePage::cars;
    m.session.paint={2,1,24};
    image("showroom");
    request.garage=nullptr;
    request.paused=false;
    LapRun simulation(track,-43,false,{},request.car,0,m.session);
    auto snap=[&](const std::string& label) {
        request.pose=simulation.car.state();
        request.race=simulation.field();
        request.time=float(simulation.ticks)/FixedClock::hz;
        image(label);
    };
    snap("qualify");
    request.camera=Camera::quarter;
    request.hud=false;
    request.pose=simulation.car.state();
    request.race=simulation.field();
    m.session.paint={10,0,41};
    auto numbered=image("independent");
    m.session.paint.badge=2;
    auto street=image("street");
    CHECK(decalPixels(numbered,street)>420);
    m.session.paint={10,0,41,4,8,7,1,1};
    auto pearl=image("track-coat");
    CHECK(decalPixels(pearl,numbered)>5000);
    m.session.paint={2,1,24};
    request.hud=true;
    request.camera=Camera::chase;
    bool splits=false,grid=false;
    while(simulation.race->qualifying() && simulation.ticks<200*FixedClock::hz) {
        simulation.step();
        auto field=simulation.field();
        if(!splits && field.entries[0].lastGate()==2 && field.qualifyingSplit(2).compared()) {
            snap("sectors");
            splits=true;
        }
        if(!grid && field.qualifying() && field.qualifyingDone && field.qualifyingSplit(3).posted==fieldSize) {
            snap("pole");
            grid=true;
        }
    }
    CHECK(grid && splits);
    CHECK(simulation.field().countdown());
    snap("lineup");
    while(!simulation.race->servicing() && simulation.ticks<300*FixedClock::hz) simulation.step();
    CHECK(simulation.race->servicing());
    snap("service");
    for(unsigned i=0;i<5;++i) {
        constexpr double shots[]{1.4,3.83,6.82,8.75,11.6};
        for(;;) {
            const auto state=simulation.field();
            CHECK(state.entries[0].inPit);
            if(state.entries[0].serviceTotal-state.entries[0].serviceLeft>=shots[i]) break;
            simulation.step();
        }
        snap("pit"+std::to_string(i));
    }
    while(!simulation.race->complete() && simulation.ticks<600*FixedClock::hz) simulation.step();
    CHECK(simulation.race->complete());
    m.session.event={EventKind::world,2};
    snap("final");
    auto without=image("score");
    request.race.sport={3,0,1100,2,25,68,1,3000};
    request.race.reward={5620,54};
    request.race.reputationAfter=351;
    auto championship=image("championship");
    CHECK(championship!=without);
    request.touch.screen={844,390,47,0,47,21};
    request.width=1688;
    request.height=780;
    image("championship-phone");
    request={};
    request.width=1366;
    request.height=768;
    request.car=Car::cala;
    request.selected=track.id();
    m.session={};
    m.session.event={EventKind::school,0};
    m.session.aids.line=true;
    LapRun instructor(track,-43,true,{},request.car,0,m.session);
    instructor.seek(2,0);
    request.trial=instructor.trial.read(defaultGhost,true);
    request.pose=instructor.car.state();
    request.sheet=request.paused=true;
    request.selectedTurn=3;
    image("coaching");
    auto drill=instructor.trial.rehearse(defaultGhost,true,3);
    CHECK(drill);
    CornerPractice practice(track,std::move(*drill));
    request.trial={};
    request.sheet=request.paused=false;
    auto cue=[&](const std::string& name) {
        request.lesson=practice.view();
        request.pose=practice.car().state();
        request.time=float(practice.elapsed());
        request.trial={};
        if(auto p=practice.guide()) {
            request.trial.hasGhost=true;
            request.trial.ghost=p->pose;
            request.trial.ghostDistance=p->station;
        }
        image(name);
        request.touch.screen={568,320,0,0,0,0};
        request.width=1136; request.height=640;
        image(name+"-phone");
        request.touch={};
        request.width=1366; request.height=768;
    };
    cue("get-ready");
    while(!practice.view().done() && practice.view().progress<.31f)
        practice.step(practice.car().benchmarkInput(.934f));
    CHECK(!practice.view().done());
    cue("try");
    while(!practice.view().done()) practice.step(practice.car().benchmarkInput(.934f));
    CHECK(practice.view().phase==DrillPhase::result);
    cue("tip");
    if(argc==3) {
        auto report=image("debrief");
        request.lesson.trace.reset();
        CHECK(report!=image("debrief-simple"));
        request.lesson=practice.view();
    }
    RacingLine path(track);
    m.session.aids={true,true,false,true};
    for(unsigned i=0;i<3;++i) {
        m.session.event={EventKind::exercise,i};
        LapRun course(track,-43,true,{},request.car,0,m.session);
        auto sample=course.trial.rehearse(defaultGhost,false,exercises[i].turn);
        CHECK(sample && sample->path);
        CornerPractice skill(track,std::move(*sample));
        auto record=[&](std::string stamp) {
            request.lesson=skill.view();
            request.pose=skill.car().state();
            request.trial={};
            request.time=float(skill.elapsed());
            if(auto guide=skill.guide()) {
                request.trial.hasGhost=true;
                request.trial.ghost=guide->pose;
                request.trial.ghostDistance=guide->station;
            }
            stamp+=std::to_string(i);
            auto raw=image(stamp);
            if(!skill.view().done()) {
                request.lesson.path.reset();
                if(argc==3) CHECK(image(stamp+"-normal")!=raw);
            }
            request.lesson=skill.view();
            request.touch.screen={568,320,0,0,0,0};
            request.width=1136; request.height=640;
            image(stamp+"-phone");
            request.touch={};request.width=1366;request.height=768;
        };
        record("ready");
        bool middle=false;
        while(!skill.view().done()) {
            auto& car=skill.car();
            float lead=7+.63f*car.state().speed;
            float offset=.82f*path.at(car.contact().road.distance+lead).offset;
            skill.step(car.benchmarkInput(1.f,offset));
            if(!middle && skill.view().progress>(i==2?.70f:.32f)) {
                middle=true;
                record("inside");
            }
        }
        CHECK(middle && skill.view().medal==Medal::gold);
        record("gold");
    }
    renderer.drain();
}
