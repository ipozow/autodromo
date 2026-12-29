#include "Check.hpp"
#include "app/Garage.hpp"
#include "sim/LapRun.hpp"
#include <chrono>
#include <filesystem>
#include <thread>
#include <atomic>
#include <sqlite3.h>

using namespace autodromo;
namespace fs=std::filesystem;
namespace {
template<class F> void rejected(F f) {
    try {f();} catch(const std::invalid_argument&) {return;}
    CHECK(false);
}
LapResult clocked(Event event,double time=0) {
    auto target=objective(event);
    if(!time) time=target.target;
    LapTimes result{time,{time*.3,time*.4,time*.3}};
    result.corners.fill(2.34);
    auto now=std::chrono::system_clock::now().time_since_epoch();
    return {result,std::chrono::duration_cast<std::chrono::seconds>(now).count(),newFinishId(),event};
}
Reward complete(RecordBook& db,Event event,double time=0) {
    auto goal=objective(event);
    auto lap=clocked(event,time);
    RecordKey key{1,goal.car,goal.circuit,goal.weather};
    auto payout=db.save(key,std::span(&lap,1));
    CHECK(!db.save(key,std::span(&lap,1)).credits);
    return payout;
}
void medals(const fs::path& dir,const fs::path& assets) {
    Options opts;
    opts.records=dir;
    opts.resources=assets;
    Garage::prepare(opts);
    auto pilot=opts.driver;
    DriverID other{};
    Setup custom{Transmission::clutch,2,0,1,190,13,0,Compound::soft};
    {
        RecordBook db(dir);
        db.equip(pilot,Car::cala,custom,{});
        rejected([&]{db.trainingResult(pilot,9,Medal::gold);});
        rejected([&]{db.trainingResult(pilot,0,Medal::none);});
        for(unsigned i=0;i<exercises.size();++i) {
            CHECK(db.trainingResult(pilot,i,Medal::silver)==Medal::silver);
            CHECK(db.trainingResult(pilot,i,Medal::bronze)==Medal::silver);
        }
        other=db.create("Alicia").id;
        db.selectDriver(pilot);
        db.trainingResult(other,1,Medal::gold);
    }
    Track track(opts.circuit,assets);
    for(unsigned i=0;i<exercises.size();++i) {
        Garage garage(opts,track,false);
        garage.key(Key::career);
        garage.choose({GarageAction::item,i/3});
        garage.key(Key::mode);
        CHECK(garage.view().hub.tier==i/3);
        garage.choose({GarageAction::item,i%3});
        CHECK(garage.key(Key::confirm)==Garage::Result::drive);
        Options picked=opts;
        garage.apply(picked);
        CHECK(picked.session.event==Event({EventKind::exercise,i}));
        CHECK(picked.session.setup==Setup{});
        CHECK(picked.circuit==lessons[i/3].circuit && picked.view.car==lessons[i/3].car);
        CHECK(picked.session.weather==lessons[i/3].weather);
        CHECK(picked.session.aids==DrivingAids({true,true,false,true}));
    }
    RecordBook db(dir);
    auto info=db.stable(pilot);
    CHECK(!info.license && !db.career(pilot).credits && db.recentAwards(pilot).empty());
    for(auto result:info.training) CHECK(result==Medal::silver);
    CHECK(info.car(Car::cala).setup==custom);
    CHECK(db.active().id==pilot && db.active().circuit==opts.circuit);
    CHECK(db.stable(other).training[1]==Medal::gold && db.stable(other).training[2]==Medal::none);
}
void importGarage(const fs::path& dir) {
    Setup previous{Transmission::sequential,-1,1,2,195,23,powerKit,Compound::rain};
    Livery classic{3,2,91};
    int64_t balance=0;
    {
        RecordBook db(dir);
        complete(db,{EventKind::school,0});
        db.buy(1,Car::cala,Item::power);
        db.equip(1,Car::cala,previous,classic);
        balance=db.career(1).credits;
    }
    sqlite3* file=nullptr;
    CHECK(sqlite3_open((dir/"Autodromo.sqlite3").c_str(),&file)==SQLITE_OK);
    CHECK(sqlite3_exec(file,R"SQL(
        ALTER TABLE builds RENAME COLUMN compound TO v11;
        ALTER TABLE builds ADD COLUMN compound INTEGER NOT NULL DEFAULT 0 CHECK(compound BETWEEN 0 AND 3);
        UPDATE builds SET compound=v11;
        ALTER TABLE builds DROP COLUMN v11;
        ALTER TABLE builds DROP COLUMN brake_bias;
        ALTER TABLE builds DROP COLUMN rear_pressure;
        ALTER TABLE builds DROP COLUMN compression;
        ALTER TABLE builds DROP COLUMN rebound;
        ALTER TABLE builds DROP COLUMN bars;
        ALTER TABLE builds DROP COLUMN coast;
        ALTER TABLE builds DROP COLUMN aero_balance;
        ALTER TABLE builds DROP COLUMN gearing;
        ALTER TABLE builds DROP COLUMN badge;
        ALTER TABLE builds DROP COLUMN calipers;
        ALTER TABLE builds DROP COLUMN rims;
        ALTER TABLE builds DROP COLUMN accent;
        ALTER TABLE builds DROP COLUMN finish;
        PRAGMA user_version=7;
    )SQL",nullptr,nullptr,nullptr)==SQLITE_OK);
    CHECK(sqlite3_close(file)==SQLITE_OK);
    Livery next{14,6,91,2,11,10,3,2};
    {
        RecordBook db(dir);
        auto car=db.stable(1).car(Car::cala);
        CHECK(car.owned && car.upgrades==powerKit && car.setup==previous && car.paint==classic);
        CHECK(db.career(1).credits==balance && db.stable(1).license==1);
        auto touring=previous;
        touring.compound=Compound::touring;
        db.equip(1,Car::cala,touring,classic);
        CHECK(db.stable(1).car(Car::cala).setup==touring);
        db.equip(1,Car::cala,previous,classic);
        rejected([&]{db.equip(1,Car::cala,previous,Livery{.finish=5});});
        rejected([&]{db.equip(1,Car::cala,previous,Livery{.rims=99});});
        rejected([&]{db.equip(1,Car::cala,previous,Livery{.badge=3});});
        CHECK(!next.hasNumber(0) && next.hasNumber(2));
        CHECK(Livery({.number=45}).hasNumber(0) && !Livery{}.hasNumber(0));
        previous.tune={2,4,-3,-2,1,0,-4,3};
        db.equip(1,Car::cala,previous,next);
    }
    RecordBook restored(dir);
    auto car=restored.stable(1).car(Car::cala);
    CHECK(car.paint==next && car.setup==previous && restored.career(1).credits==balance);
}
void progression(const fs::path& dir) {
    RecordBook db(dir);
    auto before=db.stable(1);
    CHECK(before.car(Car::cala).owned && !before.car(Car::bruma).owned && !before.license);
    rejected([&]{db.buy(1,Car::arco,Item::car);});
    rejected([&]{db.buy(1,Car::arco,Item::brakes);});
    rejected([&]{db.sign(1,1);});
    rejected([&]{db.equip(1,Car::bruma,{.upgrades=1},{});});
    rejected([&]{db.equip(1,Car::bruma,{},Livery{16,0,3});});
    CHECK(complete(db,{EventKind::school,2})==lapReward());
    CHECK(complete(db,{EventKind::school,0},104)==lapReward());
    CHECK(db.stable(1).license==0);
    for(unsigned i=0;i<3;++i) {
        Event exam{EventKind::school,i};
        CHECK(complete(db,exam).credits==lapReward().credits+lessons[i].bonus);
        CHECK(complete(db,exam)==lapReward());
        auto passed=db.stable(1);
        CHECK(passed.license==i+1 && passed.best(exam)==lessons[i].target);
        CHECK(complete(db,exam,lessons[i].silver())==lapReward());
        CHECK(complete(db,exam,lessons[i].gold)==lapReward());
        CHECK(complete(db,exam)==lapReward());
        CHECK(db.stable(1).best(exam)==lessons[i].gold);
    }
    auto weekly=Event{EventKind::weekly,competitionWeek()};
    CHECK(complete(db,weekly).credits==1440);
    CHECK(db.stable(1).weeklyWon && !db.stable(1,competitionWeek()+1).weeklyWon);
    CHECK(complete(db,weekly,objective(weekly).gold).credits==40);
    CHECK(db.stable(1).best(weekly)==objective(weekly).gold);
    CHECK(!db.stable(1,competitionWeek()+1).best(weekly));
    CHECK(complete(db,{EventKind::challenge,1}).credits==1640);
    CHECK(db.stable(1).challenges==2);
    CHECK(competitionWeek(4*86400-1)==0 && competitionWeek(4*86400)==1);
    auto credits=db.career(1).credits;
    db.buy(1,Car::bruma,Item::car);
    db.buy(1,Car::bruma,Item::power);
    rejected([&]{db.buy(1,Car::bruma,Item::power);});
    rejected([&]{db.buy(1,Car::bruma,Item::car);});
    CHECK(db.active().career.credits==credits-prices[1]-price(Car::bruma,Item::power));
    CHECK(db.active().career==db.career(1));
    auto setup=Setup{Transmission::clutch,-1,-2,1,185,25,1,Compound::rain};
    rejected([&]{db.equip(1,Car::bruma,{.compound=Compound::automatic},{});});
    auto paint=Livery{4,3,98,4,5,9,11,1};
    db.equip(1,Car::bruma,setup,paint);
    auto stored=RecordBook(dir).stable(1);
    CHECK(stored.car(Car::bruma).owned && stored.car(Car::bruma).setup==setup && stored.car(Car::bruma).paint==paint);
    std::atomic<int> successes{};
    auto buy=[&] {
        RecordBook other(dir);
        try {other.buy(1,Car::bruma,Item::tires);++successes;} catch(const std::invalid_argument&) {}
    };
    std::thread a(buy),b(buy);
    a.join();b.join();
    CHECK(successes==1);
    CHECK(db.stable(1).car(Car::bruma).setup.upgrades==5);
    CHECK(db.stable(1).car(Car::bruma).setup.compound==Compound::rain);
    CHECK(db.stable(1).car(Car::bruma).setup.stock().compound==Compound::road);
    CHECK(db.active().career.credits==credits-1600-650-400);
    auto rookie=db.create("Rookie");
    CHECK(!db.stable(rookie.id).license && !db.stable(rookie.id).car(Car::bruma).owned);
    db.selectDriver(1);
    db.sign(1,3);
    rejected([&]{db.sign(1,2);});
    rejected([&]{db.newSeason(1,EventKind::regional);});
    CHECK(!db.stable(1).eligible({EventKind::world,0},Car::bruma));
    for(unsigned series=0;series<2;++series) {
        for(unsigned i=0;i<3;++i) {
            Event e{series?EventKind::world:EventKind::regional,i};
            auto stage=meeting(e);
            RecordKey key{1,Car::bruma,stage.circuit,stage.weather};
            RaceFinish win{newFinishId(),1,stage.laps,stage.skill,500.,i!=1,e,{0,2,3,1,5,4},true};
            unsigned extra=(!series && i!=1?1100:0)+(i==2?(series?3000:1500):0);
            auto receipt=db.awardRaceWithReceipt(key,win);
            CHECK(receipt.reward.credits==raceReward(win).credits+extra);
            const auto& sport=receipt.sport;
            CHECK(sport.bonus()==extra && sport.rank==1 && sport.points==25 && sport.total==25*(i+1));
            CHECK(sport.season==1 && sport.team==(series?0u:3u));
            CHECK(sport.remaining==(series?0:2-i));
            CHECK(!db.awardRace(key,win).credits);
            auto account=db.stable(1);
            CHECK(account.remaining==(series?0:2-i));
            CHECK(account.championships[series].points[0]==25*(i+1));
            CHECK(account.championships[series].points[2]==18*(i+1));
        }
        CHECK(db.stable(1).championships[series].position()==1);
        db.newSeason(1,series?EventKind::world:EventKind::regional);
        auto archive=db.stable(1);
        CHECK(archive.championships[series].season==2 && !archive.championships[series].rounds);
        auto& earlier=archive.season(series,1);
        CHECK(earlier.season==1 && earlier.points[0]==75 && earlier.position()==1);
        CHECK(earlier.finishes(0,1)==3 && earlier.places[0][2]==2 && earlier.places[2][1]==4);
        CHECK(db.stable(rookie.id).archive[series].empty());
        CHECK(db.stable(1).eligible({EventKind::world,0},Car::bruma));
    }
    // The same tie-breaker determines the saved bonus, the next screen
    // and the archive, even when the player finishes ahead in the finale.
    constexpr std::array fields{Standings::Field{1,0,4,3,5,2},Standings::Field{2,1,0,5,3,4},Standings::Field{3,0,2,5,4,1}};
    for(unsigned i=0;i<fields.size();++i) {
        Event e{EventKind::world,i};
        auto round=meeting(e);
        RecordKey key{1,Car::bruma,round.circuit,round.weather};
        RaceFinish finish{newFinishId(),i==1?3u:2u,round.laps,round.skill,500.,true,e,fields[i],true};
        auto receipt=db.awardRaceWithReceipt(key,finish);
        if(i==2) CHECK(receipt.sport.rank==2 && receipt.sport.total==51 && receipt.sport.seriesBonus==1500);
    }
    auto balance=db.active().career.credits;
    db.newSeason(1,EventKind::world);
    auto log=db.stable(1);
    CHECK(log.archive[1].size()==2 && log.season(1,1).position()==2 && log.season(1,2).position()==1);
    CHECK(log.season(1,1).places[2][0]==2 && log.season(1,1).places[2][1]==6);
    CHECK(db.active().career.credits==balance);
}
void seasons(const fs::path& dir,const fs::path& assets) {
    Options settings;
    settings.resources=assets;
    settings.records=dir;
    Garage::prepare(settings);
    Track track(settings.circuit,assets);
    Garage menu(settings,track,false);
    using A=GarageAction;
    const auto& hub=menu.view().hub;
    menu.key(Key::career);
    menu.choose({A::section,unsigned(HubTab::cups)});
    menu.key(Key::down);
    menu.key(Key::mode,true);
    CHECK(hub.records() && hub.row==1 && hub.adjustable() && !hub.seasonsBack);
    menu.key(Key::left,true);
    CHECK(hub.seasonsBack==1);
    auto tap=[&](A action) {
        GarageLayout l(menu.view(),1266,585,{844,390,47,0,47,21});
        auto box=l.box(action);
        auto hit=l.at(l.scale*(box.x+box.w*.5f),l.scale*(box.y+box.h*.5f));
        CHECK(hit.action==action);
        CHECK(menu.choose(hit)==Garage::Result::stay);
    };
    tap(A::less);
    CHECK(hub.seasonsBack==2);
    tap(A::more);
    CHECK(hub.seasonsBack==1);
    menu.key(Key::up);
    CHECK(hub.row==0 && !hub.seasonsBack);
    menu.key(Key::left);
    CHECK(hub.seasonsBack==1);
    tap(A::apply);
    CHECK(!hub.records() && !hub.seasonsBack && hub.row==0);
    tap(A::tuning);
    CHECK(hub.records());
    menu.key(Key::details);
    CHECK(!hub.records());
}

void countback() {
    Standings recent;
    recent.post(scoring);
    recent.post({18,25,15,12,8,10});
    CHECK(recent.points[0]==recent.points[1] && recent.position()==2 && recent.order()[0]==1);
    rejected([&]{recent.post({25,25,15,12,10,8});});
    CHECK(recent.rounds==2 && recent.points[0]==43);
    recent.post({25,18,15,12,10,8});
    CHECK(recent.position()==1 && recent.finishes(0,1)==2);
    rejected([&]{recent.post(scoring);});
    Standings wins;
    wins.post({18,25,8,12,15,10});
    wins.post({15,18,25,10,8,12});
    wins.post({18,8,15,25,10,12});
    CHECK(wins.points[0]==51 && wins.points[1]==51 && wins.position()==2);
    CHECK(wins.order()==Standings::Field({1,0,2,3,5,4}));
}

void instructors(const fs::path& dir,const fs::path& assets) {
    RecordBook db(dir);
    for(unsigned n=0;n<lessons.size();++n) {
        const auto& lesson=lessons[n];
        Track track(lesson.circuit,assets);
        SessionConfig setup;
        setup.aids={true,true,false,true};
        setup.weather=lesson.weather;
        setup.event={EventKind::school,n};
        RecordKey key{1,lesson.car,lesson.circuit,lesson.weather,setup.aids};
        LapRun run(track,-43,true,dir,lesson.car,1,setup);
        const double reference=run.trial.read().reference;
        CHECK(reference>0 && reference<=lesson.target && run.trial.read().instructor);
        CHECK(!run.trial.read().best && !db.history(key,0,1).total && !db.career(1).credits);
        bool coach=false,advice=false,braking=false;
        for(unsigned i=0;i<95*FixedClock::hz && !advice;++i) {
            run.step(run.car.benchmarkInput(.92f));
            if(i%20) continue;
            auto current=run.trial.read();
            CHECK(!run.trial.read(GhostMode::hidden).instructor);
            coach|=current.hasGhost && current.instructor && current.reference==reference;
            braking|=current.brakeTurn && current.brakeIn>=0 && current.brakeIn<=145;
            if(current.debrief.compared && braking) {
                auto review=run.trial.review(GhostMode::best,false,current.corner,.5,true);
                CHECK(review && review->clip.advice.compared && review->timing.instructor);
                CHECK(std::abs(current.cornerDelta-current.debrief.delta)<.0001);
                advice=true;
            }
        }
        CHECK(coach && advice && braking);
        run.trial.flush();
        CHECK(!db.history(key,0,1).total && !db.career(1).credits);
    }
}
void session(const fs::path& dir,const fs::path& assets) {
    Options settings;
    settings.resources=assets;
    settings.records=dir;
    Garage::prepare(settings);
    Track track(settings.circuit,assets);
    Garage app(settings,track,false);
    using A=GarageAction;
    auto go=[&](HubTab tab){app.key(Key::career);app.choose({A::section,unsigned(tab)});};
    go(HubTab::school);
    CHECK(app.view().page==GaragePage::hub);
    for(unsigned i=0;i<hubTitles.size();++i) {
        app.choose({A::section,i});
        for(auto screen:std::array<phone::Screen,2>{{{},{844,390,47,0,47,21}}}) {
            GarageLayout layout(app.view(),screen?2532:1366,screen?1170:768,screen);
            for(unsigned box=0;box<layout.count;++box) {
                auto [hit,area]=layout.controls[box];
                CHECK(layout.at((area.x+.5f*area.w)*layout.scale,(area.y+.5f*area.h)*layout.scale)==hit);
            }
        }
    }
    app.choose({A::section,unsigned(HubTab::school)});
    CHECK(app.key(Key::confirm)==Garage::Result::drive);
    app.apply(settings);
    CHECK(settings.session.timed() && settings.session.event.kind==EventKind::school && settings.view.car==Car::cala);
    Track school(settings.circuit,assets);
    {
        LapRun run(school,-43,true,dir,settings.view.car,1,settings.session);
        for(int i=0;i<120*FixedClock::hz && !run.trial.read().last;++i) run.step(run.car.benchmarkInput());
        run.trial.flush();
        CHECK(run.trial.read().last>0);
        CHECK(run.trial.read().reward.credits==lessons[0].bonus+lapReward().credits);
    }
    RecordBook db(dir);
    CHECK(db.stable(1).license==1);
    Garage cup(settings,school,false);
    CHECK(cup.view().page==GaragePage::hub && cup.view().hub.tab==HubTab::school && cup.view().hub.row==1);
    cup.choose({A::section,unsigned(HubTab::teams)});
    CHECK(cup.key(Key::confirm)==Garage::Result::stay);
    CHECK(cup.view().session.sponsor==1);
    cup.choose({A::section,unsigned(HubTab::design)});
    cup.key(Key::right);
    cup.key(Key::down);
    cup.key(Key::left);
    CHECK(db.stable(1).car(Car::cala).paint==Livery({1,7,7}));
    cup.choose({A::section,unsigned(HubTab::workshop)});
    cup.key(Key::down);cup.key(Key::right);
    CHECK(db.stable(1).car(Car::cala).setup.springs==1);
    cup.choose({A::item,6});
    cup.key(Key::right);
    CHECK(db.stable(1).car(Car::cala).setup.compound==Compound::endurance);
    cup.key(Key::mode);
    CHECK(cup.view().hub.advanced && !cup.view().hub.row);
    for(auto field:ChassisSettings::controls()) {
        cup.key(Key::right);
        CHECK(db.stable(1).car(Car::cala).setup.tune.*field==1);
        CHECK(db.stable(1).car(Car::bruma).setup.tune.*field==0);
        cup.key(Key::down);
    }
    cup.choose({A::tuning});
    CHECK(!cup.view().hub.advanced);
    cup.choose({A::item,4});
    for(int i=0;i<10;++i) cup.key(Key::right);
    CHECK(cup.view().session.setup.cold(0)==240 && cup.view().session.setup.cold(2)==245);
    cup.key(Key::mode);
    cup.key(Key::down);cup.key(Key::right);
    CHECK(cup.view().session.setup.cold(2)==245);
    cup.choose({A::section,unsigned(HubTab::rules)});
    cup.choose({A::item,7});
    cup.key(Key::left);
    CHECK(cup.view().session.weekend.tires==Compound::rain);
    cup.choose({A::section,unsigned(HubTab::cups)});
    CHECK(cup.key(Key::confirm)==Garage::Result::drive);
    cup.apply(settings);
    CHECK(settings.session.weekend.tires==Compound::rain);
    CHECK(settings.session.event.kind==EventKind::regional && settings.session.weekend.stewards && settings.session.sponsor==1);
    {
        LapRun run(school,-43,false,dir,settings.view.car,1,settings.session);
        for(int i=0;i<300*FixedClock::hz && !run.race->complete();++i) run.step(run.race->scriptedInput());
        CHECK(run.race->complete());
        auto sport=run.field().sport;
        CHECK(sport.season && sport.rank==run.field().position && sport.points==scoring[sport.rank-1]);
        CHECK(sport.team==1 && sport.remaining==2);
    }
    CHECK(db.stable(1).championships[0].rounds==1);
    Garage next(settings,school,false);
    CHECK(next.view().page==GaragePage::hub && next.view().hub.tab==HubTab::cups);
    CHECK(next.view().hub.event()==Event({EventKind::regional,1}));
    next.key(Key::mode);
    CHECK(next.view().hub.records() && !next.view().hub.adjustable());
    CHECK(next.key(Key::confirm)==Garage::Result::stay && !next.view().hub.records());
    CHECK(next.view().hub.event()==Event({EventKind::regional,1}));
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    auto dir=fs::temp_directory_path()/("autodromo-workshop-"+std::to_string(newFinishId()));
    countback();
    medals(dir/"students",argv[1]);
    importGarage(dir/"legacy");
    progression(dir/"progress");
    seasons(dir/"progress",argv[1]);
    session(dir/"live",argv[1]);
    instructors(dir/"instructors",argv[1]);
    fs::remove_all(dir);
}
