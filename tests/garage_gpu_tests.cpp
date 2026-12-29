#include "Check.hpp"
#include "render/Renderer.hpp"
#include "render/Device.hpp"
#include "app/Garage.hpp"
#include "sim/LapRun.hpp"
#include <unistd.h>
#include <cstdio>
#include <ctime>
#include <utility>

using namespace autodromo;
namespace {
using Image=std::vector<std::byte>;
unsigned changed(const Image& a,const Image& b,unsigned w,unsigned h,float x0,float y0,float x1,float y1) {
    CHECK(a.size()==b.size() && a.size()==4*w*h);
    unsigned count=0;
    for(unsigned y=unsigned(y0*h);y<unsigned(y1*h);++y)
        for(unsigned x=unsigned(x0*w);x<unsigned(x1*w);++x) {
            unsigned i=4*(x+y*w);
            int diff=0;
            for(int k=0;k<3;++k) diff+=std::abs(int(a[i+k])-int(b[i+k]));
            count+=diff>40;
        }
    return count;
}
}
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    CHECK(gpu);
    Track track(Circuit::panorama,argv[1]);
    Renderer renderer(gpu.get(),track,argv[1],0,4);
    Options setup;
    setup.resources=argv[1];
    setup.driverName="Piloto 1";
    GarageView menu=Garage(setup,track,false).view();
    menu.storage=true;
    menu.driver.id=1;
    menu.profiles={{menu.driver},{{2,"Luz Ñ2",Car::cala,Circuit::bahia}},{{3,"Inés",Car::filo}}};
    Request r;
    r.width=1760;
    r.height=990;
    r.hud=false;
    r.paused=true;
    r.garage=&menu;
    auto capture=[&](std::string name) {
        r.car=menu.driver.car;
        renderer.draw(r);
        Image pixels(r.width*r.height*4);
        renderer.copyFrame(pixels,r.width*4);
        if(argc==3) renderer.saveFrame(std::filesystem::path(argv[2])/(name+".png"));
        return pixels;
    };
    auto neutral=capture("garage-bruma");
    for(auto id:{Car::cala,Car::filo,Car::arco}) {
        menu.driver.car=id;
        auto model=capture(std::string("garage-")+spec(id).id);
        CHECK(changed(neutral,model,r.width,r.height,.32f,.14f,.94f,.70f)>59000);
        menu.orbit=-1.28f;
        auto rear=capture(std::string("rear-")+spec(id).id);
        CHECK(changed(model,rear,r.width,r.height,.32f,.14f,.94f,.70f)>92000);
        menu.orbit=0;
    }
    menu.driver.car=Car::bruma;
    auto temp=std::filesystem::temp_directory_path()/("ad-results-"+std::to_string(getpid()));
    CHECK(std::filesystem::create_directory(temp));
    {
        RecordBook db(temp);
        LapRun run(track,-43,true,temp,menu.driver.car,menu.driver.id);
        run.seek(6,0,true);
        run.trial.flush();
        menu.history=db.history(menu.key(),0,GarageView::lapRows);
        CHECK(menu.history.total==5);
        CHECK(db.awardRace(menu.key(),{newFinishId(),1,3,2,586.387,true}).credits>0);
        CHECK(db.awardRace(menu.key(),{newFinishId(),2,1,1,202.052,false}).credits>0);
        menu.awards=db.awardPage(menu.driver.id,0,menu.awardRows);
        CHECK(menu.awards.entries.size()==5 && menu.awards.entries[1].promotion && menu.awards.total==7);
        // Freeze the fixture's local display times for reproducible screenshots.
        // The ledger is still produced by the normal database writes above.
        std::tm end{};
        end.tm_year=126;end.tm_mon=11;end.tm_mday=20;end.tm_hour=16;end.tm_min=52;
        end.tm_isdst=-1;
        auto time=std::mktime(&end);
        CHECK(time>0);
        for(auto& receipt:menu.awards.entries) {
            CHECK(receipt.date>0);
            receipt.date=time;
            time-=std::time_t(receipt.seconds)+(receipt.kind==AwardKind::race?100:0);
        }
        menu.profiles=db.drivers();
        menu.driver.career=db.career(menu.driver.id);
        menu.profiles.push_back({{2,"Inés",Car::filo}});
        menu.profiles.push_back({{3,"Luz Ñ2",Car::cala,Circuit::bahia}});
    }
    std::filesystem::remove_all(temp);
    for(int phone:{0,1}) {
        std::string prefix=phone?"phone-":"mac-";
        if(phone) {
            r.touch.screen={844,390,47,0,47,21};
            r.width=2532;r.height=1170;
            r.scale=.67f;
            r.preferMSL=true;
        }
        menu.page=GaragePage::cars;
        menu.canResume=true;
        auto home=capture(prefix+"home");
        for(unsigned j=0;j<hubTitles.size();++j) {
            menu.guide=HubTab(j);
            r.padHints=j==unsigned(HubTab::workshop);
            auto guide=capture(prefix+"guide-"+std::to_string(j));
            CHECK(changed(home,guide,r.width,r.height,.06f,.24f,.93f,.75f)>30000);
        }
        menu.guide.reset();
        r.padHints=false;
        if(!phone) {
            menu.page=GaragePage::awards;
            auto full=capture(prefix+"awards");
            auto history=std::exchange(menu.awards,{});
            auto totals=std::exchange(menu.driver.career,{});
            auto empty=capture(prefix+"awards-empty");
            CHECK(changed(full,empty,r.width,r.height,.36f,.24f,.96f,.82f)>12000);
            menu.awards=std::move(history);
            menu.driver.career=totals;
        }
        menu.page=GaragePage::settings;
        auto dry=capture(prefix+"settings-dry");
        menu.session.weather=Weather::rain;
        menu.session.aids={.line=true,.abs=true};
        menu.choice=3;
        auto wet=capture(prefix+"settings");
        CHECK(changed(dry,wet,r.width,r.height,.04f,.23f,.96f,.91f)>3000);
        menu.session={};
        menu.page=GaragePage::routes;
        menu.choice=2;
        auto tracks=capture(prefix+"circuits");
        menu.page=GaragePage::format;
        menu.choice=1;menu.session.mode=Discipline::race;
        auto format=capture(prefix+"modes");
        CHECK(changed(tracks,format,r.width,r.height,.06f,.23f,.94f,.76f)>30000);
        menu.session.mixed=true;
        auto mixed=capture(prefix+"mixed");
        CHECK(changed(mixed,format,r.width,r.height,.4f,.54f,.78f,.969f)>500);
        menu.session.mixed=false;
        menu.page=GaragePage::cars;
        menu.driver.circuit=Circuit::spa;
        menu.canResume=false;
        capture(prefix+"race-setup");
        menu.driver.circuit=Circuit::panorama;
        menu.session={};
        menu.page=GaragePage::drivers;
        auto users=capture(prefix+"profiles");
        CHECK(changed(home,users,r.width,r.height,.06f,.23f,.54f,.76f)>30000);
        menu.page=GaragePage::create;
        menu.input="Sebastián";
        capture(prefix+"editor");
        menu.page=GaragePage::history;
        auto laps=capture(prefix+"times");
        menu.page=GaragePage::lap;
        auto detail=capture(prefix+"detail");
        CHECK(changed(laps,detail,r.width,r.height,.12f,.24f,.84f,.78f)>30000);
    }
    r.garage=nullptr;
    r.paused=false;
    r.hud=true;
    r.pose=Vehicle(track).state();
    capture("first-drive");
    renderer.drain();
}
