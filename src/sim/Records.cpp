#include "Records.hpp"
#include "Storage.hpp"
#include "RunInputs.hpp"
#include <sqlite3.h>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace autodromo {
using namespace storage;
std::uint64_t newFinishId() {
    std::uint64_t id{};
    do {arc4random_buf(&id,sizeof(id));} while(!id);
    return id;
}

namespace {
bool validKey(RecordKey k) {
    return k.driver>0 && unsigned(k.car)<cars.size() && unsigned(k.circuit)<circuits.size() &&
           unsigned(k.weather)<=unsigned(Weather::storm);
}
// UI glyphs are precomposed Latin-1. The folded key makes name matching
// independent of locale and keeps file names independent of display names.
std::string folded(std::string_view value) {
    if(value.empty() || value.size()>RecordBook::nameLimit*2 ||
       value.front()==' ' || value.back()==' ') return {};
    std::string result;
    bool visible=false;
    unsigned count=0;
    for(std::size_t i=0;i<value.size();++i) {
        unsigned c=static_cast<unsigned char>(value[i]);
        if(c==0xc3 && i+1<value.size()) {
            auto b=static_cast<unsigned char>(value[++i]);
            if(b<0x80 || b>=0xc0) return {};
            c=b+64;
        } else if(c>=128) return {};
        if((c>='A' && c<='Z') || (c>=192 && c<=222 && c!=215)) c+=32;
        if((c>='a' && c<='z') || (c>='0' && c<='9') ||
           (c>=224 && c<=255 && c!=247)) visible=true;
        else if(c!=' ' && c!='.' && c!='-' && c!='_' && c!='\'') return {};
        if(c==' ' && result.back()==' ') return {};
        if(c>=192){result+=char(0xc3);c-=64;}
        result+=char(c);
        ++count;
    }
    if(!visible || count>RecordBook::nameLimit) return {};
    return result;
}
void setName(Query& q,std::string_view s) {
    auto key=folded(s);
    if(key.empty()) throw std::invalid_argument("Usa de 1 a 16 letras o números");
    q.text(1,s);
    q.text(2,key);
}
void ensureDriver(sqlite3* db) {
    if(sqlite3_changes(db)!=1) throw std::runtime_error("No se encontró el piloto");
}
void activate(sqlite3* db,DriverID id) {
    Query set(db,"UPDATE selection SET driver=? WHERE id=1");
    set.integer(1,id);
    set.next();
    ensureDriver(db);
}
bool sane(const LapTimes& t,Circuit circuit) {
    if(!(t.lap>0 && t.lap<=1200.)) return false;
    double sum=0;
    for(double s:t.sectors) {
        if(!(s>0 && s<t.lap)) return false;
        sum+=s;
    }
    if(std::abs(sum-t.lap)>.000001) return false;
    if(!circuitInfo(circuit).turns) return false;
    for(unsigned i=0;i<circuitInfo(circuit).turns;++i)
        if(!(t.corners[i]>0 && t.corners[i]<t.lap)) return false;
    return true;
}
}

bool RecordBook::validName(std::string_view s){return !folded(s).empty();}
RecordBook::RecordBook(const std::filesystem::path& folder,LockWait wait) {
    if(folder.empty()) throw std::invalid_argument("Falta la carpeta de tiempos");
    std::filesystem::create_directories(folder);
    try {
        auto path=folder/"Autodromo.sqlite3";
        if(sqlite3_open_v2(path.c_str(),&db_,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE,nullptr)!=SQLITE_OK)
            throw std::runtime_error("No se pudo abrir el archivo de tiempos");
        // While publishing a classification, let the simulation worker
        // schedule retries without blocking the results or pause controls.
        sqlite3_busy_timeout(db_,wait==LockWait::normal?2000:wait==LockWait::shutdown?60:0);
        sqlite3_limit(db_,SQLITE_LIMIT_LENGTH,32*1024*1024);
        run(db_,"PRAGMA foreign_keys=ON; PRAGMA synchronous=FULL;");
        auto schema=[&] {
            Query q(db_,"PRAGMA user_version");
            if(!q.next()) failed(db_);
            auto version=q.number(0);
            if(version<0 || version>11) throw std::runtime_error("Versión de tiempos incompatible");
            return version;
        };
        if(schema()==11) return;

        // Copy each recording once, retaining its ID, payload and checksum.
        // Early schemas stored only dry manual laps and format 3 recordings.
        run(db_,"PRAGMA foreign_keys=OFF");
        Transaction init(db_);
        auto version=schema(); // another connection may have migrated while we waited
        if(version<5) {
            run(db_,R"SQL(
                CREATE TABLE ghosts_v5(
                    driver INTEGER NOT NULL, car INTEGER NOT NULL, circuit INTEGER NOT NULL,
                    weather INTEGER NOT NULL DEFAULT 0 CHECK(weather BETWEEN 0 AND 2),
                    assisted INTEGER NOT NULL DEFAULT 0 CHECK(assisted IN (0,1)),
                    lap INTEGER UNIQUE NOT NULL REFERENCES laps(id), geometry INTEGER NOT NULL,
                    checksum INTEGER NOT NULL, tape BLOB NOT NULL,
                    format INTEGER NOT NULL DEFAULT 3 CHECK(format IN (3,4,5)),
                    PRIMARY KEY(driver,car,circuit,weather,assisted)
                );
            )SQL");
            if(version>0) {
                if(version<3) run(db_,R"SQL(
                    INSERT INTO ghosts_v5(driver,car,circuit,lap,geometry,checksum,tape)
                        SELECT driver,car,circuit,lap,geometry,checksum,tape FROM ghosts;
                )SQL");
                else run(db_,R"SQL(
                    INSERT INTO ghosts_v5
                        SELECT driver,car,circuit,weather,assisted,lap,geometry,checksum,tape,format FROM ghosts;
                )SQL");
                run(db_,"DROP TABLE ghosts");
            }
        }
        if(version<3) {
            run(db_,R"SQL(
                CREATE TABLE drivers_v3(
                    id INTEGER PRIMARY KEY, name TEXT NOT NULL, folded TEXT UNIQUE NOT NULL,
                    car INTEGER NOT NULL DEFAULT 1 CHECK(car BETWEEN 0 AND 3),
                    circuit INTEGER NOT NULL DEFAULT 1 CHECK(circuit BETWEEN 0 AND 2),
                    weather INTEGER NOT NULL DEFAULT 0 CHECK(weather BETWEEN 0 AND 2),
                    aids INTEGER NOT NULL DEFAULT 0 CHECK(aids BETWEEN 0 AND 15)
                );
                CREATE TABLE laps_v3(
                    id INTEGER PRIMARY KEY, driver INTEGER NOT NULL REFERENCES drivers(id),
                    car INTEGER NOT NULL CHECK(car BETWEEN 0 AND 3),
                    circuit INTEGER NOT NULL CHECK(circuit BETWEEN 0 AND 2),
                    weather INTEGER NOT NULL DEFAULT 0 CHECK(weather BETWEEN 0 AND 2),
                    assisted INTEGER NOT NULL DEFAULT 0 CHECK(assisted IN (0,1)),
                    elapsed REAL NOT NULL CHECK(elapsed>0 AND elapsed<=1200),
                    s1 REAL NOT NULL, s2 REAL NOT NULL, s3 REAL NOT NULL,
                    corners BLOB NOT NULL CHECK(length(corners)=256),
                    finished INTEGER NOT NULL, legacy INTEGER NOT NULL
                );
            )SQL");
            if(version>0) {
                run(db_,R"SQL(
                    INSERT INTO drivers_v3(id,name,folded,car,circuit)
                        SELECT id,name,folded,car,circuit FROM drivers;
                    INSERT INTO laps_v3(id,driver,car,circuit,elapsed,s1,s2,s3,corners,finished,legacy)
                        SELECT id,driver,car,circuit,elapsed,s1,s2,s3,corners,finished,legacy FROM laps;
                    DROP TABLE laps;
                    DROP TABLE drivers;
                )SQL");
            }
            run(db_,R"SQL(
                ALTER TABLE drivers_v3 RENAME TO drivers;
                ALTER TABLE laps_v3 RENAME TO laps;
                CREATE INDEX newest ON laps(driver,car,circuit,weather,assisted,id DESC);
                CREATE INDEX pace ON laps(driver,car,circuit,weather,assisted,elapsed);
                CREATE UNIQUE INDEX migrated ON laps(circuit) WHERE legacy=1;
                CREATE TABLE IF NOT EXISTS selection(
                    id INTEGER PRIMARY KEY CHECK(id=1), driver INTEGER NOT NULL REFERENCES drivers(id)
                );
                INSERT OR IGNORE INTO drivers(id,name,folded) VALUES(1,'Piloto 1','piloto 1');
                INSERT OR IGNORE INTO selection VALUES(1,1);
            )SQL");
        }
        if(version==3) {
            // The original ledger used random event IDs as rowids. Its
            // balances are exact, but its insertion order cannot be recovered.
            run(db_,R"SQL(
                DROP VIEW IF EXISTS career;
                DROP INDEX IF EXISTS by_driver;
                ALTER TABLE awards RENAME TO awards_v3;
            )SQL");
        }
        if(version<4) {
            run(db_,R"SQL(
                CREATE TABLE awards(
                    id INTEGER PRIMARY KEY,
                    event INTEGER UNIQUE NOT NULL CHECK(event<>0),
                    driver INTEGER NOT NULL REFERENCES drivers(id),
                    lap INTEGER UNIQUE REFERENCES laps(id),
                    position INTEGER NOT NULL CHECK(position BETWEEN 0 AND 6),
                    credits INTEGER NOT NULL CHECK(credits>0),
                    reputation INTEGER NOT NULL CHECK(reputation>0),
                    paid INTEGER DEFAULT (strftime('%s','now')),
                    CHECK((position=0)=(lap IS NOT NULL))
                );
                CREATE INDEX by_driver ON awards(driver,id DESC);
                CREATE VIEW career AS
                    SELECT driver,sum(credits) AS credits,sum(reputation) AS reputation,
                           sum(position=1) AS wins,sum(position BETWEEN 1 AND 3) AS podiums,
                           sum(position>0) AS races,count(lap) AS laps
                    FROM awards GROUP BY driver;
            )SQL");
            if(version==3) run(db_,R"SQL(
                INSERT INTO awards(event,driver,lap,position,credits,reputation,paid)
                    SELECT event,driver,lap,position,credits,reputation,NULL FROM awards_v3;
                DROP TABLE awards_v3;
            )SQL");
        }
        if(version<5) {
            run(db_,R"SQL(
                ALTER TABLE ghosts_v5 RENAME TO ghosts;
                CREATE TABLE race_results(
                    award INTEGER PRIMARY KEY REFERENCES awards(id),
                    car INTEGER NOT NULL CHECK(car BETWEEN 0 AND 3),
                    circuit INTEGER NOT NULL CHECK(circuit BETWEEN 0 AND 2),
                    weather INTEGER NOT NULL CHECK(weather BETWEEN 0 AND 2),
                    laps INTEGER NOT NULL CHECK(laps IN (1,3,5)),
                    level INTEGER NOT NULL CHECK(level BETWEEN 0 AND 2),
                    clean INTEGER NOT NULL CHECK(clean IN (0,1)),
                    elapsed REAL NOT NULL CHECK(elapsed>0)
                );
                PRAGMA user_version=5;
            )SQL");
            Query foreignKeys(db_,"PRAGMA foreign_key_check");
            if(foreignKeys.next()) throw std::runtime_error("Referencias de tiempos incompatibles");
        }
        if(version<6) migrateWorkshop();
        if(version<7) {
            // A restored timings archive can predate the garage tables.
            // Only extend builds if the restored schema needs the column.
            bool hasCompound=false;
            {
                Query fields(db_,"PRAGMA table_info(builds)");
                while(fields.next()) hasCompound|=fields.string(1)=="compound";
            }
            if(!hasCompound)
                run(db_,"ALTER TABLE builds ADD COLUMN compound INTEGER NOT NULL DEFAULT 0 CHECK(compound BETWEEN 0 AND 3)");
            run(db_,"PRAGMA user_version=7");
        }
        auto addBuildField=[&](const char* field) {
            // A restored timing archive can already have newer build fields.
            {
                Query fields(db_,"PRAGMA table_info(builds)");
                while(fields.next()) if(fields.string(1)==field) return;
            }
            auto sql=std::string("ALTER TABLE builds ADD COLUMN ")+field+" INTEGER NOT NULL DEFAULT 0";
            run(db_,sql.c_str());
        };
        if(version<8) {
            for(auto field:{"finish","accent","rims","calipers","badge"}) addBuildField(field);
            run(db_,"PRAGMA user_version=8");
        }
        if(version<9) run(db_,R"SQL(
            CREATE TABLE IF NOT EXISTS submissions(
                lap INTEGER PRIMARY KEY REFERENCES laps(id) ON DELETE CASCADE,
                generation INTEGER NOT NULL, week INTEGER NOT NULL, controls BLOB NOT NULL
            );
            PRAGMA user_version=9;
        )SQL");
        if(version<10) {
            for(auto field:{"brake_bias","rear_pressure","compression","rebound","bars","coast","aero_balance","gearing"})
                addBuildField(field);
            run(db_,"PRAGMA user_version=10");
        }
        // Expand the column constraint in the same transaction as the
        // other updates. The first four codes retain their old meaning.
        if(version<11) run(db_,R"SQL(
            ALTER TABLE builds RENAME COLUMN compound TO prior_compound;
            ALTER TABLE builds ADD COLUMN compound INTEGER NOT NULL DEFAULT 0 CHECK(compound BETWEEN 0 AND 4);
            UPDATE builds SET compound=prior_compound;
            ALTER TABLE builds DROP COLUMN prior_compound;
            PRAGMA user_version=11;
        )SQL");
        init.commit();
        run(db_,"PRAGMA foreign_keys=ON");
    } catch(...) {
        sqlite3_close(db_);
        throw;
    }
}
RecordBook::~RecordBook(){sqlite3_close(db_);}
DriverProfile RecordBook::active() const {
    Query q(db_,"SELECT d.id,d.name,d.car,d.circuit,d.weather,d.aids,c.credits,c.reputation,c.wins,c.podiums,c.races,c.laps "
                "FROM drivers d JOIN selection s ON d.id=s.driver LEFT JOIN career c ON c.driver=d.id WHERE s.id=1");
    if(!q.next()) throw std::runtime_error("No hay un piloto activo");
    return q.profile();
}
Career RecordBook::career(DriverID id) const {
    Query q(db_,"SELECT credits,reputation,wins,podiums,races,laps FROM career WHERE driver=?");
    q.integer(1,id);
    return q.next()?q.career():Career{};
}
AwardPage RecordBook::awardPage(DriverID driver,unsigned offset,unsigned limit) const {
    AwardPage out;
    if(driver<=0) return out;
    // Read the balance and the page in one snapshot. A writer may finish
    // another event while the garage is open on a different connection.
    Query q(db_,R"SQL(
        WITH page AS (
            SELECT * FROM awards WHERE driver=?1 AND paid IS NOT NULL
            ORDER BY id DESC LIMIT ?2 OFFSET ?3
        ), totals AS (
            SELECT count(paid) AS payments,
                   sum(CASE WHEN id<=(SELECT max(id) FROM page) THEN reputation ELSE 0 END) AS balance
            FROM awards WHERE driver=?1
        )
        SELECT a.position,a.credits,a.reputation,
               CASE WHEN a.position=0 THEN l.finished ELSE a.paid END,coalesce(l.elapsed,r.elapsed),
               totals.balance,
               coalesce(l.car,r.car),coalesce(l.circuit,r.circuit),coalesce(l.weather,r.weather),
               r.laps,r.level,r.clean,totals.payments,a.id,l.assisted,
               l.id=(SELECT b.id FROM laps b WHERE b.driver=l.driver AND b.circuit=l.circuit
                     AND b.car=l.car AND b.weather=l.weather AND b.assisted=l.assisted
                     ORDER BY b.elapsed,b.id LIMIT 1)
        FROM totals LEFT JOIN page a ON 1 LEFT JOIN laps l ON l.id=a.lap AND l.driver=a.driver
        LEFT JOIN race_results r ON r.award=a.id AND a.position>0
        ORDER BY a.id DESC
    )SQL");
    q.integer(1,driver);
    q.integer(2,limit);
    q.integer(3,offset);
    Career balance;
    while(q.next()) {
        if(out.entries.empty()) {
            out.total=unsigned(q.number(12));
            if(!q.number(13)) break;
            balance.reputation=q.number(5);
        }
        auto position=unsigned(q.number(0));
        auto after=balance;
        balance.reputation-=q.number(2);
        AwardEntry row{position?AwardKind::race:AwardKind::timeTrial,
                       {unsigned(q.number(1)),unsigned(q.number(2))},position,
                       q.number(3),q.seconds(4),after.reputation,
                       after.rankFloor()!=balance.rankFloor()?after.rank():nullptr};
        // Both tables require a positive duration. Older race payments
        // have no matching result, so leave those details unavailable.
        if(row.seconds>0) {
            row.details=true;
            row.car=Car(q.number(6));
            row.circuit=Circuit(q.number(7));
            row.weather=Weather(q.number(8));
            row.laps=position?unsigned(q.number(9)):1;
            row.level=unsigned(q.number(10));
            row.clean=q.number(11)!=0;
            row.assisted=!position && q.number(14)!=0;
            row.personalBest=!position && q.number(15)!=0;
        }
        out.entries.push_back(row);
    }
    return out;
}
std::vector<DriverCard> RecordBook::drivers() const {
    std::vector<DriverCard> list;
    // Compare each driver only against the class selected in their own garage.
    Query q(db_,"SELECT d.id,d.name,d.car,d.circuit,d.weather,d.aids,c.credits,c.reputation,c.wins,c.podiums,c.races,c.laps,"
                "min(l.elapsed),count(l.id) FROM drivers d LEFT JOIN career c ON c.driver=d.id "
                "LEFT JOIN laps l ON l.driver=d.id AND l.car=d.car AND l.circuit=d.circuit "
                "AND l.weather=d.weather AND l.assisted=((d.aids & ?)<>0) "
                "GROUP BY d.id ORDER BY d.id");
    q.integer(1,DrivingAids{false,true,true,true}.mask());
    while(q.next()) list.push_back({q.profile(),q.seconds(12),unsigned(q.number(13))});
    return list;
}
DriverProfile RecordBook::create(std::string_view name) {
    Transaction tx(db_);
    Query q(db_,"INSERT INTO drivers(name,folded) VALUES(?,?)");
    setName(q,name);
    q.next();
    auto id=sqlite3_last_insert_rowid(db_);
    activate(db_,id);
    tx.commit();
    return {id,std::string(name)};
}
DriverProfile RecordBook::selectDriver(DriverID id) {
    Transaction tx(db_);
    activate(db_,id);
    auto selected=active();
    tx.commit();
    return selected;
}
void RecordBook::rename(DriverID id,std::string_view name) {
    Query q(db_,"UPDATE drivers SET name=?,folded=? WHERE id=?");
    setName(q,name);
    q.integer(3,id);
    q.next();
    ensureDriver(db_);
}
void RecordBook::choose(RecordKey key) {
    Transaction tx(db_);
    Query q(db_,"UPDATE drivers SET car=?2,circuit=?3,weather=?4,aids=?5 WHERE id=?1");
    q.bind(key,true);
    q.next();
    ensureDriver(db_);
    activate(db_,key.driver);
    tx.commit();
}
History RecordBook::history(RecordKey key,unsigned offset,unsigned limit) const {
    History out;
    Query overview(db_,"SELECT min(elapsed),min(s1),min(s2),min(s3),count(*) FROM laps "
                       "WHERE driver=? AND car=? AND circuit=? AND weather=? AND assisted=?");
    overview.bind(key);
    if(!overview.next()) failed(db_);
    out.best=overview.seconds(0);
    out.fastestSectors={overview.seconds(1),overview.seconds(2),overview.seconds(3)};
    out.total=unsigned(overview.number(4));
    if(out.total) {
        Query runs(db_,"SELECT min(elapsed),min(CASE WHEN week=?7 THEN elapsed END) "
                       "FROM submissions s JOIN laps l ON l.id=s.lap WHERE driver=?1 AND car=?2 AND circuit=?3 "
                       "AND weather=?4 AND assisted=?5 AND generation=?6");
        runs.bind(key);
        runs.integer(6,RunInputs::generation);
        runs.integer(7,competitionWeek());
        if(runs.next()) {
            out.publishable=runs.seconds(0);
            out.thisWeek=runs.seconds(1);
        }
    }
    if(offset>=out.total || !limit) return out;
    Query q(db_,"SELECT elapsed,s1,s2,s3,corners,finished,a.event FROM laps l LEFT JOIN awards a ON l.id=a.lap AND l.driver=a.driver "
                "WHERE l.driver=? AND car=? AND circuit=? AND weather=? AND assisted=? ORDER BY l.id DESC LIMIT ? OFFSET ?");
    q.bind(key);
    q.integer(6,limit);
    q.integer(7,offset);
    while(q.next()) {
        auto lap=q.times();
        if(!sane(lap,key.circuit)) throw std::runtime_error("Tiempo local no válido");
        out.laps.push_back({lap,q.number(5),std::bit_cast<std::uint64_t>(q.number(6))});
    }
    return out;
}
std::vector<std::byte> RecordBook::submission(RecordKey key,bool weekly) const {
    Query q(db_,"SELECT controls FROM submissions s JOIN laps l ON l.id=s.lap "
                "WHERE driver=? AND car=? AND circuit=? AND weather=? AND assisted=? AND generation=? "
                "AND (?=0 OR week=?) ORDER BY elapsed ASC,id DESC LIMIT 1");
    q.bind(key);
    q.integer(6,RunInputs::generation);
    q.integer(7,weekly);
    q.integer(8,competitionWeek());
    if(!q.next()) return {};
    auto data=q.bytes(0);
    if(data.size()>RunInputs::maxSize) return {};
    return {data.begin(),data.end()};
}

namespace {
// Only keep the fastest publishable session per class plus this week's
// fastest if different. Do not evict a legacy personal best or its ghost.
// The lap, controls and reward commit as one transaction.
void rememberInputs(sqlite3* db,RecordKey key,const LapResult& added,std::int64_t id) {
    auto week=competitionWeek();
    auto recorded=competitionWeek(added.date);
    double fastest=added.times.lap,weekly=week==recorded?fastest:0.;
    std::int64_t overall=id,current=weekly?id:0;
    std::vector<std::int64_t> old;
    Query rows(db,"SELECT l.id,elapsed,week,generation FROM submissions s JOIN laps l ON l.id=s.lap "
                  "WHERE driver=? AND car=? AND circuit=? AND weather=? AND assisted=? ORDER BY l.id DESC");
    rows.bind(key);
    while(rows.next()) {
        auto lap=rows.number(0);
        old.push_back(lap);
        if(rows.number(3)!=RunInputs::generation) continue;
        double t=rows.seconds(1);
        if(t<fastest) {fastest=t;overall=lap;}
        if(rows.number(2)==week && (!weekly || t<weekly)) {weekly=t;current=lap;}
    }
    for(auto lap:old) if(lap!=overall && lap!=current) {
        Query remove(db,"DELETE FROM submissions WHERE lap=?");
        remove.integer(1,lap);
        remove.next();
    }
    if(id!=overall && id!=current) return;
    auto data=added.inputs->bytes();
    Query publish(db,"INSERT INTO submissions(lap,generation,week,controls) VALUES(?,?,?,?)");
    publish.integer(1,id);
    publish.integer(2,RunInputs::generation);
    publish.integer(3,recorded);
    publish.blob(4,data);
    publish.next();
}
}
bool RecordBook::imported(Circuit circuit) const {
    Query q(db_,"SELECT 1 FROM laps WHERE legacy=1 AND circuit=?");
    q.integer(1,unsigned(circuit));
    return q.next();
}
LapReceipt RecordBook::saveWithReceipt(RecordKey key,std::span<const LapResult> finishes,TapeView fastest,bool legacy) {
    if(finishes.empty()) return {};
    if(!validKey(key)) throw std::invalid_argument("Categoría de tiempos no válida");
    if(legacy && (key.driver!=1 || key.car!=Car::bruma || key.weather!=Weather::dry ||
                  key.aids.active() || finishes.size()!=1 || finishes.front().event))
        throw std::invalid_argument("Perfil de migración no válido");
    Transaction tx(db_);
    if(legacy && imported(key.circuit)) return {};

    // The event test runs under BEGIN IMMEDIATE. Retrying a committed batch
    // cannot append its laps or pay them again, even in a second process.
    // Read the opening balance with the first new lap, before its award.
    // Later rows in the same transaction need only add their amounts.
    Query q(db_,"INSERT INTO laps(driver,car,circuit,weather,assisted,elapsed,s1,s2,s3,corners,finished,legacy) "
                "SELECT ?,?,?,?,?,?,?,?,?,?,?,? WHERE NOT EXISTS(SELECT 1 FROM awards WHERE event=?) "
                "RETURNING CASE WHEN ?14 THEN (SELECT sum(reputation) FROM awards WHERE driver=?1) END");
    Query pay(db_,"INSERT INTO awards(event,driver,lap,position,credits,reputation) VALUES(?,?,?,0,?,?)");
    LapReceipt receipt;
    std::int64_t candidate=0;
    bool matched=false;
    for(const auto& finish:finishes) {
        const auto& times=finish.times;
        if(!sane(times,key.circuit)) throw std::runtime_error("Vuelta no recuperable");
        matched|=times.lap==fastest.seconds;
        // An archived lap may have no event ID. Resubmitting it must not
        // create another record, even if the caller selected a new profile.
        if(!legacy && !finish.event) continue;
        if(finish.event && finish.date<=0) throw std::invalid_argument("Falta la fecha de la vuelta");
        auto event=std::bit_cast<std::int64_t>(finish.event);
        q.bind(key);
        q.real(6,times.lap);
        for(int i=0;i<3;++i) q.real(i+7,times.sectors[i]);
        q.blob(10,std::as_bytes(std::span(times.corners)));
        q.integer(11,finish.date);
        q.integer(12,legacy);
        q.integer(13,event);
        q.integer(14,event && !receipt.reputationAfter);
        bool added=q.next();
        if(added && event && !receipt.reputationAfter) receipt.reputationAfter=q.number(0);
        q.reset();
        if(!added) continue;
        auto id=sqlite3_last_insert_rowid(db_);
        if(times.lap==fastest.seconds && !candidate) candidate=id;
        if(event) {
            if(finish.inputs && !legacy) rememberInputs(db_,key,finish,id);
            auto amount=lapReward();
            if(finish.campaign.againstClock()) amount.credits+=clockBonus(key,finish);
            pay.integer(1,event);
            pay.integer(2,key.driver);
            pay.integer(3,id);
            pay.integer(4,amount.credits);
            pay.integer(5,amount.reputation);
            pay.next();
            pay.reset();
            receipt.latest=amount;
            receipt.reward.credits+=amount.credits;
            receipt.reward.reputation+=amount.reputation;
            *receipt.reputationAfter+=amount.reputation;
        }
    }
    if(!fastest.keys.empty() && !matched) throw std::invalid_argument("Grabación sin tiempo asociado");
    {
        // A second session can improve this category even when the local
        // driver only submitted a slower time. Resolve ties by insertion ID.
        Query best(db_,"SELECT id,elapsed FROM laps WHERE driver=? AND car=? AND circuit=? AND weather=? AND assisted=? "
                       "ORDER BY elapsed,id LIMIT 1");
        best.bind(key);
        if(best.next()) {
            receipt.best=best.seconds(1);
            receipt.installed=!fastest.keys.empty() && best.number(0)==candidate;
        }
    }
    if(receipt.installed) {
        Query tape(db_,"INSERT OR REPLACE INTO ghosts(driver,car,circuit,weather,assisted,lap,geometry,checksum,tape,format) "
                       "VALUES(?,?,?,?,?,?,?,?,?,?)");
        tape.bind(key);
        tape.integer(6,candidate);
        tape.integer(7,std::bit_cast<std::int64_t>(fastest.geometry));
        tape.integer(8,std::bit_cast<std::int64_t>(fastest.checksum));
        tape.blob(9,fastest.keys);
        tape.integer(10,fastest.format);
        tape.next();
    }
    tx.commit();
    return receipt;
}
AwardReceipt RecordBook::awardRaceWithReceipt(RecordKey key,const RaceFinish& finish) {
    auto reward=raceReward(finish);
    if(!reward.credits || !validKey(key)) return {};
    // Publish the whole result or nothing. A duplicate cannot alter the
    // balance or replace the conditions of the original classification.
    Transaction tx(db_);
    auto sport=finish.sporting?raceBonus(key,finish):SportingReceipt{};
    reward.credits+=sport.bonus();
    Query q(db_,"INSERT INTO awards(event,driver,position,credits,reputation) VALUES(?,?,?,?,?) "
                "ON CONFLICT(event) DO NOTHING");
    q.integer(1,std::bit_cast<std::int64_t>(finish.id));
    q.integer(2,key.driver);
    q.integer(3,finish.position);
    q.integer(4,reward.credits);
    q.integer(5,reward.reputation);
    q.next();
    if(!sqlite3_changes(db_)) return {};
    // awards already contains this event. Read its driver's balance with
    // the detail write, before another transaction can change that sum.
    Query result(db_,"INSERT INTO race_results(award,car,circuit,weather,laps,level,clean,elapsed) "
                     "VALUES(?,?,?,?,?,?,?,?) RETURNING (SELECT sum(reputation) FROM awards WHERE driver=?9)");
    result.integer(1,sqlite3_last_insert_rowid(db_));
    result.integer(2,unsigned(key.car));
    result.integer(3,unsigned(key.circuit));
    result.integer(4,unsigned(key.weather));
    result.integer(5,finish.laps);
    result.integer(6,finish.level);
    result.integer(7,finish.clean);
    result.real(8,finish.seconds);
    result.integer(9,key.driver);
    if(!result.next()) throw std::runtime_error("Falta el resultado de carrera");
    auto balance=result.number(0);
    result.reset();
    tx.commit();
    return {reward,balance,sport};
}
bool RecordBook::read(RecordKey key,const std::function<bool(const LapTimes&,TapeView)>& accept) const {
    Query q(db_,"SELECT elapsed,s1,s2,s3,corners,g.geometry,g.checksum,g.tape,g.format FROM ghosts g "
                "JOIN laps l ON g.lap=l.id AND g.driver=l.driver AND g.circuit=l.circuit AND g.car=l.car "
                "AND g.weather=l.weather AND g.assisted=l.assisted "
                "WHERE g.driver=? AND g.car=? AND g.circuit=? AND g.weather=? AND g.assisted=?");
    q.bind(key);
    if(!q.next()) return false;
    auto times=q.times();
    if(!sane(times,key.circuit)) return false;
    return accept(times,{times.lap,std::bit_cast<std::uint64_t>(q.number(5)),
                        std::bit_cast<std::uint64_t>(q.number(6)),q.bytes(7),unsigned(q.number(8))});
}
}
