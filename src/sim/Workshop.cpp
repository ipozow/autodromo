#include "Storage.hpp"
#include <bit>

namespace autodromo {
using namespace storage;
namespace {
void validateDriver(sqlite3* db,DriverID driver) {
    Query query(db,"SELECT id FROM drivers WHERE id=?");
    query.integer(1,driver);
    if(!query.next()) throw std::invalid_argument("Selecciona un piloto local");
}
void validateCar(Car car) {
    if(unsigned(car)>=cars.size()) throw std::invalid_argument("Auto desconocido");
}
}
void RecordBook::migrateWorkshop() {
    // Credits are derived from the same immutable receipts and the
    // purchase ledger. Upgrading never rewrites a previous award.
    run(db_,R"SQL(
        CREATE TABLE IF NOT EXISTS purchases(
          driver INTEGER NOT NULL REFERENCES drivers(id), car INTEGER NOT NULL CHECK(car BETWEEN 0 AND 3),
          item INTEGER NOT NULL CHECK(item IN (0,1,2,4)), cost INTEGER NOT NULL CHECK(cost>=0),
          PRIMARY KEY(driver,car,item));
        CREATE TABLE IF NOT EXISTS builds(
          driver INTEGER NOT NULL REFERENCES drivers(id), car INTEGER NOT NULL CHECK(car BETWEEN 0 AND 3),
          paint INTEGER NOT NULL, design INTEGER NOT NULL, number INTEGER NOT NULL, transmission INTEGER NOT NULL,
          spring INTEGER NOT NULL, diff INTEGER NOT NULL, wing INTEGER NOT NULL, pressure INTEGER NOT NULL,
          fuel INTEGER NOT NULL, installed INTEGER NOT NULL, PRIMARY KEY(driver,car));
        CREATE TABLE IF NOT EXISTS objectives(
          driver INTEGER NOT NULL REFERENCES drivers(id), kind INTEGER NOT NULL, stage INTEGER NOT NULL,
          best REAL NOT NULL CHECK(best>0), PRIMARY KEY(driver,kind,stage));
        CREATE TABLE IF NOT EXISTS contracts(
          driver INTEGER PRIMARY KEY REFERENCES drivers(id), team INTEGER NOT NULL CHECK(team BETWEEN 1 AND 3),
          remaining INTEGER NOT NULL CHECK(remaining BETWEEN 0 AND 3));
        CREATE TABLE IF NOT EXISTS seasons(
          driver INTEGER NOT NULL REFERENCES drivers(id), series INTEGER NOT NULL CHECK(series IN (0,1)),
          season INTEGER NOT NULL CHECK(season>=1), PRIMARY KEY(driver,series));
        CREATE TABLE IF NOT EXISTS standings(
          driver INTEGER NOT NULL REFERENCES drivers(id), series INTEGER NOT NULL, season INTEGER NOT NULL,
          round INTEGER NOT NULL CHECK(round BETWEEN 0 AND 2),
          p0 INTEGER NOT NULL, p1 INTEGER NOT NULL, p2 INTEGER NOT NULL,
          p3 INTEGER NOT NULL, p4 INTEGER NOT NULL, p5 INTEGER NOT NULL,
          PRIMARY KEY(driver,series,season,round));
        DROP VIEW IF EXISTS career;
        CREATE VIEW career AS
           SELECT a.driver, sum(a.credits)-COALESCE((SELECT SUM(p.cost) FROM purchases p WHERE p.driver=a.driver),0) AS credits,
                  sum(a.reputation) AS reputation, sum(a.position=1) AS wins,
                  sum(a.position BETWEEN 1 AND 3) AS podiums, sum(a.position>0) AS races,count(a.lap) AS laps
           FROM awards a GROUP BY a.driver;
        PRAGMA user_version=6;
    )SQL");
}

// Skills have their own medal ledger and never pay a lap, update
// a personal ghost, issue a licence or publish a leaderboard entry.
Medal RecordBook::trainingResult(DriverID driver,unsigned exercise,Medal value) {
    if(exercise>=exercises.size() || value<Medal::bronze || value>Medal::gold)
        throw std::invalid_argument("Resultado de escuela inválido");
    Transaction tx(db_);
    validateDriver(db_,driver);
    Query save(db_,"INSERT INTO objectives VALUES(?,?,?,?) ON CONFLICT(driver,kind,stage) "
                   "DO UPDATE SET best=max(best,excluded.best) RETURNING best");
    save.integer(1,driver);
    save.integer(2,unsigned(EventKind::exercise));
    save.integer(3,exercise);
    save.integer(4,unsigned(value));
    if(!save.next()) throw std::runtime_error("Falta el resultado de escuela");
    auto best=Medal(save.number(0));
    save.next();
    tx.commit();
    return best;
}
Stable RecordBook::stable(DriverID driver,unsigned week) const {
    validateDriver(db_,driver);
    Stable out;
    out.week=week;
    Query owned(db_,"SELECT car,item FROM purchases WHERE driver=?");
    owned.integer(1,driver);
    while(owned.next()) {
        auto& equipment=out.fleet.at(owned.number(0));
        if(!owned.number(1)) equipment.owned=true;
        else equipment.upgrades|=unsigned(owned.number(1));
    }
    Query builds(db_,"SELECT car,paint,design,number,transmission,spring,diff,wing,pressure,fuel,installed,compound,"
                     "finish,accent,rims,calipers,badge,brake_bias,rear_pressure,compression,rebound,bars,"
                     "coast,aero_balance,gearing FROM builds WHERE driver=?");
    builds.integer(1,driver);
    while(builds.next()) {
        auto& equipment=out.fleet.at(builds.number(0));
        Livery paint{unsigned(builds.number(1)),unsigned(builds.number(2)),unsigned(builds.number(3)),
                     unsigned(builds.number(12)),unsigned(builds.number(13)),unsigned(builds.number(14)),
                     unsigned(builds.number(15)),unsigned(builds.number(16))};
        Setup setup{Transmission(builds.number(4)),int(builds.number(5)),int(builds.number(6)),int(builds.number(7)),
                    unsigned(builds.number(8)),unsigned(builds.number(9)),unsigned(builds.number(10)),
                    Compound(builds.number(11)),
                    {int(builds.number(17)),int(builds.number(18)),int(builds.number(19)),int(builds.number(20)),
                     int(builds.number(21)),int(builds.number(22)),int(builds.number(23)),int(builds.number(24))}};
        setup.upgrades&=equipment.upgrades;
        if(paint.valid()) equipment.paint=paint;
        if(setup.valid()) equipment.setup=setup;
    }
    Query done(db_,"SELECT kind,stage,best FROM objectives WHERE driver=? AND (kind!=? OR stage=?)");
    done.integer(1,driver);
    done.integer(2,unsigned(EventKind::weekly));
    done.integer(3,week);
    while(done.next()) {
        auto kind=EventKind(done.number(0));
        auto stage=unsigned(done.number(1));
        if(kind==EventKind::exercise && stage<exercises.size())
            out.training[stage]=Medal(std::clamp<std::int64_t>(done.number(2),0,3));
        if(kind==EventKind::school && stage<lessons.size()) {
            out.license=std::max(out.license,stage+1);
            out.certificates[stage]=done.seconds(2);
        }
        if(kind==EventKind::challenge && stage<challenges.size()) {
            out.challenges|=1u<<stage;
            out.results[stage]=done.seconds(2);
        }
        if(kind==EventKind::weekly && stage==week) {
            out.weeklyWon=true;
            out.weeklyTime=done.seconds(2);
        }
    }
    Query sponsor(db_,"SELECT team,remaining FROM contracts WHERE driver=? AND remaining>0");
    sponsor.integer(1,driver);
    if(sponsor.next()) {
        out.team=unsigned(sponsor.number(0));
        out.remaining=unsigned(sponsor.number(1));
    }
    Query seasons(db_,"SELECT series,season FROM seasons WHERE driver=?");
    seasons.integer(1,driver);
    while(seasons.next()) out.championships.at(seasons.number(0)).season=unsigned(seasons.number(1));
    // Preserve each earlier table. The original transaction already
    // wrote one complete set of scores per round, so there is no need to
    // replay an award or backfill the driver's account.
    Query points(db_,"SELECT series,season,round,p0,p1,p2,p3,p4,p5 FROM standings WHERE driver=? ORDER BY series,season,round");
    points.integer(1,driver);
    while(points.next()) {
        auto series=unsigned(points.number(0)),season=unsigned(points.number(1));
        auto* table=&out.championships.at(series);
        if(!season || season>table->season) throw std::runtime_error("Temporada inválida");
        if(season<table->season) {
            auto& log=out.archive.at(series);
            if(log.empty() || log.back().season!=season) log.emplace_back().season=season;
            table=&log.back();
        }
        if(table->rounds!=points.number(2)) throw std::runtime_error("Falta una prueba en el campeonato");
        Standings::Field scores;
        for(unsigned i=0;i<scores.size();++i) scores[i]=unsigned(points.number(i+3));
        table->post(scores);
    }
    return out;
}

void RecordBook::buy(DriverID driver,Car car,Item item) {
    validateCar(car);
    if(item!=Item::car && item!=Item::brakes && item!=Item::power && item!=Item::tires)
        throw std::invalid_argument("Mejora no disponible");
    Transaction tx(db_);
    auto account=stable(driver);
    auto& equipment=account.fleet[unsigned(car)];
    auto cost=price(car,item);
    if(item==Item::car?equipment.owned:(equipment.upgrades&unsigned(item))!=0)
        throw std::invalid_argument("Ya está en tu garaje");
    if(item!=Item::car && !equipment.owned) throw std::invalid_argument("Compra el auto primero");
    if(career(driver).credits<cost) throw std::invalid_argument("Créditos insuficientes");
    Query purchase(db_,"INSERT INTO purchases(driver,car,item,cost) VALUES(?,?,?,?)");
    purchase.integer(1,driver);
    purchase.integer(2,unsigned(car));
    purchase.integer(3,unsigned(item));
    purchase.integer(4,cost);
    purchase.next();
    if(item!=Item::car) {
        equipment.setup.upgrades|=unsigned(item);
        Query fit(db_,"INSERT INTO builds(driver,car,paint,design,number,transmission,spring,diff,wing,pressure,fuel,installed) "
                      "VALUES(?,?,0,0,7,0,0,0,0,205,48,?) "
                      "ON CONFLICT(driver,car) DO UPDATE SET installed=excluded.installed");
        fit.integer(1,driver);
        fit.integer(2,unsigned(car));
        fit.integer(3,equipment.setup.upgrades);
        fit.next();
    }
    tx.commit();
}

void RecordBook::equip(DriverID driver,Car car,Setup setup,Livery paint) {
    validateCar(car);
    if(!setup.valid() || !paint.valid()) throw std::invalid_argument("Configuración fuera de rango");
    Transaction tx(db_);
    auto account=stable(driver);
    if(setup.upgrades & ~account.car(car).upgrades) throw std::invalid_argument("Mejora sin comprar");
    if(spec(car).electric()) setup.transmission=Transmission::automatic;
    Query build(db_,"INSERT OR REPLACE INTO builds(driver,car,paint,design,number,transmission,spring,diff,wing,pressure,"
                    "fuel,installed,compound,finish,accent,rims,calipers,badge,brake_bias,rear_pressure,compression,"
                    "rebound,bars,coast,aero_balance,gearing) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    build.integer(1,driver);
    build.integer(2,unsigned(car));
    build.integer(3,paint.color);
    build.integer(4,paint.design);
    build.integer(5,paint.number);
    build.integer(6,unsigned(setup.transmission));
    build.integer(7,setup.springs);
    build.integer(8,setup.differential);
    build.integer(9,setup.wing);
    build.integer(10,setup.pressure);
    build.integer(11,setup.fuel);
    build.integer(12,setup.upgrades);
    build.integer(13,unsigned(setup.compound));
    build.integer(14,paint.finish);
    build.integer(15,paint.accent);
    build.integer(16,paint.rims);
    build.integer(17,paint.calipers);
    build.integer(18,paint.badge);
    const auto& t=setup.tune;
    int field=19;
    for(int value:{t.bias,t.rearPressure,t.bump,t.rebound,t.bars,t.coast,t.aero,t.gearing})
        build.integer(field++,value);
    build.next();
    tx.commit();
}

void RecordBook::sign(DriverID driver,unsigned team) {
    Transaction tx(db_);
    auto account=stable(driver);
    if(!team || team>=sponsors.size() || account.license<sponsors[team].level)
        throw std::invalid_argument("Obtén la licencia del equipo primero");
    if(account.remaining) throw std::invalid_argument("Completa tu contrato actual");
    Query contract(db_,"INSERT OR REPLACE INTO contracts VALUES(?,?,3)");
    contract.integer(1,driver);
    contract.integer(2,team);
    contract.next();
    tx.commit();
}
void RecordBook::newSeason(DriverID driver,EventKind kind) {
    if(kind!=EventKind::regional && kind!=EventKind::world) throw std::invalid_argument("Campeonato desconocido");
    Transaction tx(db_);
    auto account=stable(driver);
    unsigned id=kind==EventKind::world;
    if(account.championships[id].rounds!=3) throw std::invalid_argument("Aún quedan pruebas");
    Query start(db_,"INSERT OR REPLACE INTO seasons VALUES(?,?,?)");
    start.integer(1,driver);
    start.integer(2,id);
    start.integer(3,account.championships[id].season+1);
    start.next();
    tx.commit();
}

// Called only inside the same transaction as a new lap. Pass/fail, the
// credit bonus and the record all survive or roll back together.
unsigned RecordBook::clockBonus(RecordKey key,const LapResult& lap) {
    auto event=lap.campaign;
    auto account=stable(key.driver,competitionWeek(lap.date));
    if(!account.eligible(event,key.car)) return 0;
    auto goal=objective(event);
    if(goal.car!=key.car || goal.circuit!=key.circuit || goal.weather!=key.weather || goal.grade(lap.times.lap)==Medal::none) return 0;
    auto id=key.driver;
    Query insert(db_,"INSERT OR IGNORE INTO objectives VALUES(?,?,?,?)");
    insert.integer(1,id);
    insert.integer(2,unsigned(event.kind));
    insert.integer(3,event.round);
    insert.real(4,lap.times.lap);
    insert.next();
    if(sqlite3_changes(db_)) return goal.bonus;
    Query improve(db_,"UPDATE objectives SET best=min(best,?) WHERE driver=? AND kind=? AND stage=?");
    improve.real(1,lap.times.lap);
    improve.integer(2,id);
    improve.integer(3,unsigned(event.kind));
    improve.integer(4,event.round);
    improve.next();
    return 0;
}

SportingReceipt RecordBook::raceBonus(RecordKey key,const RaceFinish& finish) {
    auto account=stable(key.driver);
    SportingReceipt extra;
    if(account.remaining) {
        const auto& contract=sponsors.at(account.team);
        extra.team=account.team;
        extra.remaining=account.remaining-1;
        if(finish.position<=contract.place && (finish.clean || !contract.clean)) extra.sponsorBonus=contract.bonus;
        Query use(db_,"UPDATE contracts SET remaining=remaining-1 WHERE driver=? AND remaining>0");
        use.integer(1,key.driver);
        use.next();
    }
    auto e=finish.campaign;
    if(!e.series() || !account.eligible(e,key.car)) return extra;
    auto spec=meeting(e);
    if(key.circuit!=spec.circuit || key.weather!=spec.weather || finish.laps!=spec.laps || finish.level!=spec.skill)
        return extra;
    unsigned id=e.kind==EventKind::world;
    auto& table=account.championships[id];
    if(e.round!=table.rounds || finish.order[finish.position-1]!=0) return extra;
    std::array<unsigned,6> points{};
    for(unsigned i=0;i<finish.order.size();++i) {
        unsigned pilot=finish.order[i];
        if(pilot>=points.size() || points[pilot]) return extra;
        points[pilot]=scoring[i];
    }
    table.post(points);
    Query commitRound(db_,"INSERT INTO standings VALUES(?,?,?,?,?,?,?,?,?,?)");
    commitRound.integer(1,key.driver);
    commitRound.integer(2,id);
    commitRound.integer(3,table.season);
    commitRound.integer(4,e.round);
    for(unsigned i=0;i<points.size();++i) commitRound.integer(i+5,points[i]);
    commitRound.next();
    extra.season=table.season;
    extra.points=points[0];
    extra.total=table.points[0];
    extra.rank=table.position();
    if(e.round==2)
        extra.seriesBonus=(id?2:1)*(extra.rank==1?1500:extra.rank<=3?750:300);
    return extra;
}
}
