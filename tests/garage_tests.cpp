#include "app/Garage.hpp"
#include "Check.hpp"
#include <chrono>
#include <sqlite3.h>
#include <thread>
#include <unistd.h>

using namespace autodromo;
namespace fs=std::filesystem;
namespace {
using Action=GarageAction;
using Result=Garage::Result;
using Page=GaragePage;
void staleCards(const fs::path& assets,const fs::path& store) {
    RecordBook db(store);
    auto other=db.create("Eva");
    db.choose({1});
    Options options;
    options.resources=assets;
    options.records=store;
    Garage::prepare(options);
    Track track(options.circuit,assets);
    Garage first(options,track,false),second(options,track,false);
    first.choose({Action::drivers});
    second.choose({Action::drivers});
    second.choose({Action::driver,1});
    second.choose({Action::nextCar});
    second.choose({Action::nextCar});
    second.choose({Action::cycleTrack});
    second.choose({Action::settings});
    second.choose({Action::weather,1});
    second.choose({Action::aid,1});
    second.choose({Action::done});
    CHECK(second.choose({Action::start})==Result::drive);
    auto saved=second.view().key();
    CHECK(saved.driver==other.id && saved.car==Car::arco && saved.circuit==Circuit::bahia);
    db.rename(other.id,"Eva Uno");
    db.awardRace(saved,{newFinishId(),2,1,0,91.,true});

    // First still displays the old profile card. Selecting it should
    // retrieve the latest setup, name and balance in one transaction.
    first.choose({Action::driver,1});
    const auto& menu=first.view();
    CHECK(menu.driver.id==other.id && menu.driver.name=="Eva Uno");
    CHECK(menu.driver.career.credits==420 && menu.driver.career.races==1);
    CHECK(menu.driver.car==saved.car && menu.driver.circuit==saved.circuit);
    CHECK(menu.session.weather==Weather::rain && menu.session.aids.traction);

    // Re-selecting the active driver keeps the local draft until Start.
    first.choose({Action::nextCar});
    first.choose({Action::cycleTrack});
    first.choose({Action::settings});
    first.choose({Action::weather,2});
    first.choose({Action::aid,3});
    first.choose({Action::done});
    first.choose({Action::drivers});
    first.key(Key::confirm);
    CHECK(menu.driver.id==other.id && menu.driver.car==Car::cala && menu.driver.circuit==Circuit::spa);
    CHECK(menu.session.weather==Weather::storm && menu.session.aids.traction && menu.session.aids.abs);
    auto active=db.active();
    CHECK(active.id==other.id && active.car==saved.car && active.circuit==saved.circuit);
    CHECK(active.weather==saved.weather && active.aids==saved.aids);
}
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
    CHECK(ui.session.weather==Weather::dry && !ui.session.aids.active() && !ui.session.aids.line);
    app.key(Key::settings);
    CHECK(ui.page==Page::settings);
    boxes(ui);
    app.key(Key::down);
    app.key(Key::confirm);
    CHECK(ui.session.weather==Weather::rain);
    app.choose({Action::aid,0});
    CHECK(ui.session.aids.line && !ui.session.aids.active());
    app.key(Key::down,true);
    app.key(Key::confirm,true);
    CHECK(ui.session.aids.traction && ui.session.aids.active());
    app.choose({Action::aid,2});
    app.choose({Action::aid,3});
    app.choose({Action::weather,2});
    CHECK(ui.key().weather==Weather::storm && ui.session.aids.stability && ui.session.aids.abs);
    app.key(Key::settings);
    CHECK(ui.page==Page::cars);
    CHECK(app.key(Key::confirm)==Result::drive);
    Options saved;
    saved.resources=assets;
    saved.records=store;
    Garage::prepare(saved);
    CHECK(saved.session.weather==Weather::storm && saved.session.aids==ui.session.aids);
    saved.session={};
    saved.weatherExplicit=saved.aidsExplicit=true;
    Garage::prepare(saved);
    CHECK(saved.session.weather==Weather::dry && !saved.session.aids.active());
    app.key(Key::garage,true);
    CHECK(ui.page==Page::settings);
    for(unsigned i=0;i<4;++i) app.choose({Action::aid,i});
    app.choose({Action::weather,0});
    app.choose({Action::done});
    CHECK(app.key(Key::confirm)==Result::drive);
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
        samples[i].event=newFinishId();
        samples[i].date=1'745'000'000+i;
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
    active.key(Key::inspect);
    CHECK(m.page==Page::awards && m.awards.entries.size()==5 && m.awards.entries.front().seconds==90.);
    CHECK(m.driver.career.laps==7 && m.driver.career.credits==7*lapReward().credits);
    CHECK(m.awards.total==7 && m.awards.entries.front().car==Car::filo);
    boxes(m);
    active.key(Key::right,true);
    CHECK(m.firstAward==5 && m.awards.entries.size()==2 && m.awards.entries.back().reputationAfter==2);
    active.key(Key::right,true);
    CHECK(m.firstAward==5 && m.history.total==7 && m.firstLap==0);
    active.key(Key::left,true);
    CHECK(m.firstAward==0 && m.awards.entries.size()==5);
    active.key(Key::track,true);
    CHECK(m.page==Page::drivers);
    active.choose({Action::driver,0});
    CHECK(m.page==Page::awards && m.driver.id==1 && m.awards.entries.empty() && m.driver.career==Career{});
    CHECK(!m.awards.total && !m.firstAward);
    active.key(Key::up,true);
    active.choose({Action::driver,1});
    CHECK(m.page==Page::awards && m.driver.id==2 && m.awards.entries.size()==5 && m.canResume);
    active.key(Key::confirm,true);
    CHECK(m.page==Page::cars);
    active.choose({Action::drivers});
    active.key(Key::track,true);
    CHECK(m.page==Page::awards);
    active.key(Key::inspect);
    CHECK(m.page==Page::cars);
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
    // Late credits must follow the driver who took the flag. Do not
    // displace a cursor, reset a car choice or credit a different profile.
    reloaded.view.race.saving=true;
    Garage award(reloaded,coast,true);
    auto& status=award.view();
    award.receipt(reloaded.view.race);
    CHECK(status.saving && !status.saveFailed);
    award.key(Key::right);
    CHECK(status.driver.car==Car::arco);
    award.choose({Action::awards});
    award.choose({Action::next});
    CHECK(status.firstAward==5 && status.awards.total==7);
    Garage other(reloaded,coast,true);
    other.choose({Action::drivers});
    other.choose({Action::driver,0});
    other.choose({Action::drivers});
    other.receipt(reloaded.view.race);
    CHECK(!other.view().saving && other.view().driver.id==1);
    Garage draft(reloaded,coast,true);
    draft.choose({Action::drivers});
    draft.choose({Action::rename});
    draft.text("Elena");
    draft.text("/");
    auto validation=draft.view().message;
    CHECK(!validation.empty());
    sqlite3* lock{};
    CHECK(sqlite3_open((store/"Autodromo.sqlite3").c_str(),&lock)==SQLITE_OK);
    CHECK(sqlite3_exec(lock,"BEGIN EXCLUSIVE",nullptr,nullptr,nullptr)==SQLITE_OK);
    Garage locked(reloaded,coast,true);
    locked.receipt(reloaded.view.race);
    CHECK(locked.view().saving && !locked.view().storage);
    CHECK(sqlite3_exec(lock,"ROLLBACK",nullptr,nullptr,nullptr)==SQLITE_OK);
    RaceView final;
    final.reward=db.awardRace({2,Car::filo,Circuit::bahia},{newFinishId(),1,1,0,92.543,true});
    CHECK(final.reward.credits>0);
    auto updated=db.career(2);
    draft.receipt(final);
    CHECK(!draft.receiptPending() && draft.view().driver.career==updated);
    CHECK(draft.view().page==Page::rename && draft.view().input=="Elena" && draft.view().message==validation);

    // A different writer may acquire an exclusive lock between the
    // successful payout and its first read on the display thread.
    CHECK(sqlite3_exec(lock,"BEGIN EXCLUSIVE",nullptr,nullptr,nullptr)==SQLITE_OK);
    reloaded.view.race=final;
    Garage reopened(reloaded,coast,true);
    reopened.choose({Action::awards});
    for(auto* menu:{&award,&other,&locked,&reopened}) {
        menu->receipt(final);
        CHECK(menu->receiptPending() && !menu->view().saveFailed);
        CHECK(menu->view().saving==(menu!=&other));
    }
    CHECK(status.firstAward==5 && status.awards.total==7 && status.driver.career!=updated);
    CHECK(sqlite3_exec(lock,"ROLLBACK",nullptr,nullptr,nullptr)==SQLITE_OK);
    CHECK(sqlite3_close(lock)==SQLITE_OK);
    std::this_thread::sleep_for(std::chrono::milliseconds(160));
    for(auto* menu:{&award,&other,&locked,&reopened}) {
        menu->receipt(final);
        menu->receipt(final);
        CHECK(menu->view().storage && !menu->view().saving && !menu->view().saveFailed && !menu->receiptPending());
    }
    CHECK(status.driver.career==updated && status.driver.car==Car::arco && status.firstAward==5);
    CHECK(status.awards.entries.size()==3 && status.awards.total==8);
    CHECK(other.view().profiles[1].driver.career==updated && other.view().driverCursor==0);
    CHECK(other.view().driver.career==Career{} && other.view().driver.id==1);
    CHECK(locked.view().driver.career==updated && locked.view().message.empty());
    CHECK(reopened.view().page==Page::awards && reopened.view().driver.career==updated);
    CHECK(reopened.view().awards.total==8 && db.career(2)==updated);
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
    staleCards(argv[1],temp/"stale");
    fs::remove_all(temp);
    std::puts("Profiles, local history, per-driver setup, keyboard, pad and safe-area menu controls passed");
}
