#include "app/Garage.hpp"
#include "Check.hpp"
#include <unistd.h>

using namespace autodromo;
namespace fs=std::filesystem;
namespace {
using Action=GarageAction;
using Result=Garage::Result;
using Page=GaragePage;
void boxes(const GarageView& view) {
    for(auto screen:std::array<phone::Screen,6>{{{}, {844,390,47,0,47,21},{667,375,0,0,0,0},
                                                 {852,393,59,0,59,21},{1024,768},{1512,720}}}) {
        unsigned width=screen?unsigned(screen.width*3):3456;
        unsigned height=screen?unsigned(screen.height*3):2234;
        GarageLayout layout(view,width,height,screen);
        CHECK(layout.count<=layout.controls.size());
        for(unsigned i=0;i<layout.count;++i) {
            auto [hit,area]=layout.controls[i];
            CHECK(area.x*layout.scale>=screen.left*3-.1f && area.y*layout.scale>=screen.top*3-.1f);
            CHECK((area.x+area.w)*layout.scale<=width-screen.right*3+.1f);
            CHECK((area.y+area.h)*layout.scale<=height-screen.bottom*3+.1f);
            CHECK(area.w>0 && area.h>0);
            CHECK(layout.at((area.x+.5f*area.w)*layout.scale,(area.y+.5f*area.h)*layout.scale)==hit);
        }
    }
}
void test(const fs::path& assets,const fs::path& store) {
    Options settings;
    settings.resources=assets;
    settings.records=store;
    auto benchmark=settings;
    benchmark.frames=10;
    Garage::prepare(benchmark);
    CHECK(!benchmark.startInGarage && !fs::exists(store));
    Garage::prepare(settings);
    CHECK(settings.profiles && settings.startInGarage && settings.driver==1 && settings.session.timed());
    Track track(settings.circuit,assets);
    Garage app(settings,track,false);
    auto& ui=app.view();
    CHECK(ui.driver.name=="Piloto 1" && !ui.canResume && ui.driver.car==Car::bruma);
    CHECK(ui.maps[0].turns==8 && ui.maps[1].turns==23);
    CHECK(ui.maps[1].names[0]!=nullptr && ui.maps[0].length>1800);
    boxes(ui);
    CHECK(ui.maps[2].turns==19 && ui.maps[2].relief>99);
    app.choose({Action::track});
    CHECK(ui.page==Page::routes && ui.choice==0);
    boxes(ui);
    app.key(Key::left,true);
    app.key(Key::confirm,true);
    CHECK(ui.page==Page::cars && ui.driver.circuit==Circuit::spa);
    app.key(Key::track);
    CHECK(ui.driver.circuit==Circuit::panorama);
    app.key(Key::mode);
    CHECK(ui.page==Page::format && ui.choice==0);
    boxes(ui);
    app.key(Key::right,true);
    CHECK(ui.session.racing() && !ui.session.mixed);
    app.key(Key::times,true);
    CHECK(ui.session.mixed);
    app.key(Key::ghost);
    CHECK(!ui.session.mixed);
    app.choose({Action::lineup});
    CHECK(ui.session.mixed);
    boxes(ui);
    app.key(Key::track,true);
    app.key(Key::light,true);
    app.key(Key::confirm,true);
    CHECK(ui.page==Page::cars && ui.session.laps==5 && ui.session.level==2);
    boxes(ui);
    app.choose({Action::mode});
    app.choose({Action::rule,2});
    CHECK(ui.session.mode==Discipline::practice);
    app.choose({Action::rule,0});
    app.choose({Action::done});
    CHECK(ui.ghost==GhostMode::best);
    app.key(Key::ghost);
    CHECK(ui.ghost==GhostMode::previous);
    app.key(Key::ghost);
    CHECK(ui.ghost==GhostMode::hidden);
    app.key(Key::ghost);
    CHECK(ui.ghost==GhostMode::best);
    app.key(Key::up);
    CHECK(ui.page==Page::drivers);
    app.key(Key::reset);
    CHECK(ui.page==Page::rename);
    app.text("Álvaro");
    app.key(Key::confirm);
    CHECK(ui.page==Page::drivers && ui.driver.name=="Álvaro");
    app.key(Key::add);
    boxes(ui);
    app.text("álvaro");
    app.key(Key::confirm);
    CHECK(!ui.message.empty() && ui.page==Page::create);
    app.key(Key::pause);
    app.key(Key::add);
    app.text("Bad/");
    CHECK(!ui.message.empty() && ui.input.empty());
    app.text("Luz");
    app.choose({Action::space});
    app.choose({Action::character,29});
    CHECK(ui.input=="Luz Ñ");
    app.choose({Action::erase});
    app.text("Ñ2");
    app.key(Key::confirm);
    CHECK(ui.driver.name=="Luz Ñ2" && ui.driver.id==2 && ui.page==Page::cars);
    app.key(Key::right);
    app.key(Key::track);
    app.key(Key::light);
    CHECK(ui.driver.car==Car::filo && ui.driver.circuit==Circuit::bahia && ui.light==Light::afternoon);
    CHECK(app.key(Key::confirm)==Result::drive);
    app.apply(settings);
    CHECK(settings.driver==2 && settings.circuit==Circuit::bahia && !settings.startInGarage && settings.ghost==GhostMode::best);
    RecordBook db(store);
    CHECK(db.active().id==2 && db.active().car==Car::filo);
    std::array<LapResult,7> samples{};
    for(unsigned i=0;i<samples.size();++i) {
        auto& t=samples[i].times;
        t.lap=84.+i;
        t.sectors={24.,28.,32.+i};
        t.corners.fill(5.);
    }
    db.save(ui.key(),samples);
    CHECK(db.drivers()[1].laps==7 && db.drivers()[1].best==84 && !db.drivers().front().laps);
    Options reloaded;
    reloaded.records=store;
    reloaded.resources=assets;
    Garage::prepare(reloaded);
    CHECK(reloaded.startInGarage && reloaded.driver==2 && reloaded.view.car==Car::filo);
    Track coast(reloaded.circuit,assets);
    Garage active(reloaded,coast,true);
    auto& m=active.view();
    CHECK(m.canResume && m.history.total==7 && m.history.best==84);
    boxes(m);
    active.key(Key::down,true);
    CHECK(m.page==Page::history && m.history.laps.size()==5);
    boxes(m);
    active.key(Key::mode,true);
    CHECK(m.firstLap==5 && m.history.laps.size()==2 && m.history.laps[1].times.lap==84);
    active.key(Key::down,true);
    active.key(Key::confirm,true);
    CHECK(m.page==Page::lap && m.lapCursor==1);
    boxes(m);
    active.key(Key::pause,true);
    active.key(Key::left,true);
    CHECK(!m.history.total && !m.firstLap && m.history.laps.empty());
    active.key(Key::right,true);
    CHECK(m.history.total==7);
    active.key(Key::track,true);
    CHECK(!m.history.total);
    active.key(Key::track,true);
    active.choose({Action::drivers});
    active.key(Key::up,true);
    active.key(Key::confirm,true);
    CHECK(m.driver.id==1 && !m.canResume && m.page==Page::history && !m.history.total);
    CHECK(m.driver.car==Car::bruma && m.driver.circuit==Circuit::panorama);
    active.key(Key::pause);
    CHECK(active.key(Key::pause)==Result::stay);
    active.choose({Action::drivers});
    active.key(Key::mode,true);
    active.key(Key::confirm,true);
    active.key(Key::left,true);
    active.key(Key::confirm,true);
    CHECK(m.input=="QP");
    active.key(Key::garage,true);
    CHECK(m.driver.id==3 && m.driver.name=="QP");
    for(int i=0;i<7;++i) db.create("Piloto "+std::to_string(i+2));
    active.choose({Action::drivers});
    boxes(m);
    active.choose({Action::next});
    CHECK(m.firstDriver==5);
    boxes(m);
    active.choose({Action::previous});
    active.choose({Action::driver,1});
    CHECK(m.driver.id==2 && m.canResume && m.history.total==7);
    CHECK(active.key(Key::pause)==Result::resume);
    auto guest=reloaded;
    guest.records.clear();
    Garage::prepare(guest);
    Garage offline(guest,coast,false);
    CHECK(!guest.driver && !offline.view().storage && offline.key(Key::confirm)==Result::drive);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    auto temp=fs::temp_directory_path()/("ad-menu-"+std::to_string(getpid()));
    CHECK(fs::create_directory(temp));
    test(argv[1],temp/"Records");
    fs::remove_all(temp);
    std::puts("Profiles, local history, per-driver setup, keyboard, pad and safe-area menu controls passed");
}
