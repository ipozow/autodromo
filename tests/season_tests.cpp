#include "Check.hpp"
#include "app/Garage.hpp"
#include "sim/LapRun.hpp"
#include <cstdio>
#include <filesystem>

using namespace autodromo;
namespace fs=std::filesystem;
namespace {
using E=EventKind;
using A=GarageAction;
constexpr std::array itinerary{
    Event{E::school,0},Event{E::regional,0},Event{E::regional,1},Event{E::regional,2},
    Event{E::school,1},Event{E::school,2},Event{E::world,0},Event{E::world,1},Event{E::world,2}
};
Options fresh(const fs::path& folder,const fs::path& assets) {
    Options o;
    o.resources=assets;
    o.records=folder;
    Garage::prepare(o);
    CHECK(o.driver==1 && o.startInGarage && !o.records.empty());
    return o;
}
void select(Garage& menu,HubTab tab,unsigned index) {
    menu.choose({A::career});
    menu.choose({A::section,unsigned(tab)});
    menu.choose({A::item,index});
    CHECK(menu.view().hub.tab==tab && menu.view().hub.row==index);
}
void registerTeam(Garage& menu,unsigned team) {
    select(menu,HubTab::teams,team-1);
    CHECK(menu.key(Key::confirm)==Garage::Result::stay);
    CHECK(menu.view().session.sponsor==team && menu.view().hub.stable.remaining==3);
    menu.key(Key::garage);
}
void purchase(Garage& menu) {
    auto balance=menu.view().driver.career.credits;
    select(menu,HubTab::dealer,unsigned(Car::bruma));
    CHECK(menu.key(Key::confirm)==Garage::Result::stay);
    CHECK(menu.view().hub.stable.car(Car::bruma).owned);
    menu.choose({A::item,unsigned(cars.size())});
    CHECK(menu.key(Key::confirm)==Garage::Result::stay);
    auto cost=price(Car::bruma,Item::car)+price(Car::bruma,Item::power);
    CHECK(menu.view().driver.career.credits==balance-cost);
    CHECK(menu.view().session.setup.upgrades==powerKit);
    select(menu,HubTab::design,0);
    menu.key(Key::right);
    menu.key(Key::confirm);
    CHECK(menu.view().page==GaragePage::cars);
    CHECK(menu.view().session.paint!=Livery{});
}
void schedule(Options& o,Event event) {
    Track current(o.circuit,o.resources);
    Garage menu(o,current,false);
    if(event==Event{E::regional,0}) registerTeam(menu,1);
    if(event==Event{E::world,0}) {
        purchase(menu);
        registerTeam(menu,3);
    }
    CHECK(menu.view().page==GaragePage::cars && menu.view().itinerary());
    // Use the actual next-objective action after a complete restart,
    // including the return from the borrowed Arco to an owned car.
    if(event.round%2) menu.key(Key::pause,true);
    else menu.key(Key::add);
    CHECK(menu.view().page==GaragePage::hub && menu.view().hub.event()==event);
    CHECK(menu.key(Key::confirm)==Garage::Result::drive);
    menu.apply(o);
    CHECK(o.session.event==event);
    if(event.kind==E::school) {
        auto goal=objective(event);
        CHECK(o.session.timed() && o.view.car==goal.car && o.circuit==goal.circuit);
        CHECK(o.session.weather==goal.weather && !o.session.setup.upgrades);
        return;
    }
    auto rules=meeting(event);
    CHECK(o.session.racing() && o.session.weekend.qualifying && o.session.weekend.stewards);
    CHECK(o.session.laps==rules.laps && o.circuit==rules.circuit && o.session.changing()==rules.evolving);
    CHECK(o.session.weekend.strategy==(rules.laps>1));
    if(event.kind==E::world) {
        CHECK(o.view.car==Car::bruma && o.session.setup.upgrades==powerKit);
        CHECK(o.session.sponsor==3 && o.session.paint!=Livery{});
    } else CHECK(o.view.car==Car::cala && o.session.sponsor==1);
}
void licence(LapRun& run,const Options& o) {
    auto goal=objective(o.session.event);
    for(unsigned n=0;n<350*FixedClock::hz && run.trial.lap()<2 && !run.retired();++n)
        run.step(run.car.benchmarkInput());
    run.trial.flush();
    auto result=run.trial.read();
    std::printf("Licence %c | %s | %.3f s, %u CR\n",int('C'-o.session.event.round),
                spec(o.view.car).id,result.last,result.reward.credits);
    CHECK(result.last>0 && goal.grade(result.last)!=Medal::none);
    CHECK(result.reward.credits==goal.bonus+lapReward().credits);
    RecordBook db(o.records);
    RecordKey key{o.driver,o.view.car,o.circuit,o.session.weather,o.session.aids};
    CHECK(db.stable(1).license==o.session.event.round+1);
    CHECK(db.history(key).total==1 && !db.submission(key,false).empty());
}
void grandPrix(LapRun& run,const Options& o) {
    CHECK(run.race && run.race->qualifying());
    for(unsigned n=0;n<2200*FixedClock::hz && !run.race->complete();++n)
        run.step(run.race->scriptedInput());
    auto r=run.field();
    auto& car=r.entries[0];
    auto sport=r.sport;
    auto e=o.session.event;
    std::printf("Series %u round %u | %s | Q %.3f s, P%u in %.3f s, %u stops, %u points, %u CR\n",
                unsigned(e.kind==E::world)+1,e.round+1,spec(o.view.car).id,
                car.qualifyingTime,r.position,car.finish,car.stops,sport.total,r.reward.credits);
    CHECK(r.complete() && car.finish>0 && car.qualifyingTime>0 && !car.retired && !car.missedStop);
    CHECK(o.session.laps==1 || car.stops);
    CHECK(r.reward.credits && !r.saveFailed && sport.team==o.session.sponsor && sport.remaining==2-e.round);
    CHECK(sport.points==scoring[r.position-1] && sport.season==1);
    CHECK((sport.seriesBonus>0)==(e.round==2));
    auto state=RecordBook(o.records).stable(o.driver);
    auto& table=state.championships[e.kind==E::world];
    CHECK(state.remaining==sport.remaining && table.rounds==e.round+1);
    CHECK(table.points[0]==sport.total && table.position()==sport.rank);
    CHECK(table.places[e.round][0]==r.position);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    auto folder=fs::temp_directory_path()/("autodromo-season-"+std::to_string(newFinishId()));
    std::int64_t expectedCredits=0,expectedRep=0;
    for(auto event:itinerary) {
        Options o=fresh(folder,argv[1]);
        schedule(o,event);
        if(event==Event{E::world,0}) expectedCredits-=price(Car::bruma,Item::car)+price(Car::bruma,Item::power);
        CHECK(RecordBook(folder).career(1).credits==expectedCredits);
        Track track(o.circuit,o.resources);
        LapRun run(track,-43,o.session.timed(),folder,o.view.car,o.driver,o.session);
        if(event.series()) grandPrix(run,o);
        else licence(run,o);
        auto paid=event.series()?run.field().reward:run.trial.read().reward;
        expectedCredits+=paid.credits;
        expectedRep+=paid.reputation;
        auto posted=RecordBook(folder).career(1);
        CHECK(posted.credits==expectedCredits && posted.reputation==expectedRep);
        std::fflush(stdout);
    }
    {
        auto o=fresh(folder,argv[1]);
        Track track(o.circuit,o.resources);
        Garage app(o,track,false);
        auto& view=app.view();
        auto& career=view.driver.career;
        CHECK(career.races==6 && career.laps==3 && career.credits>0 && career.reputation>0);
        CHECK(view.hub.stable.license==3 && !view.hub.stable.remaining);
        app.key(Key::add);
        CHECK(view.hub.event().kind==E::weekly);
        CHECK(app.key(Key::confirm)==Garage::Result::drive);
        app.apply(o);
        CHECK(o.session.timed() && !o.session.setup.upgrades);
        std::printf("Weekly event unlocked | %lld CR, %lld REP\n",
                    static_cast<long long>(career.credits),static_cast<long long>(career.reputation));
    }
    fs::remove_all(folder);
}
