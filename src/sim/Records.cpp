#include "Records.hpp"
#include <sqlite3.h>
#include <bit>
#include <cstring>
#include <stdexcept>

namespace autodromo {
namespace {
[[noreturn]] void failed(sqlite3* db) {
    if(sqlite3_extended_errcode(db)==SQLITE_CONSTRAINT_UNIQUE)
        throw std::invalid_argument("Ese nombre ya está en uso");
    throw std::runtime_error(sqlite3_errmsg(db));
}
void run(sqlite3* db,const char* sql) {
    if(sqlite3_exec(db,sql,nullptr,nullptr,nullptr)!=SQLITE_OK) failed(db);
}
class Transaction {
    sqlite3* db;
public:
    explicit Transaction(sqlite3* d):db(d) {run(db,"BEGIN IMMEDIATE");}
    ~Transaction(){if(db)sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);}
    void commit(){run(db,"COMMIT");db=nullptr;}
};
class Query {
    sqlite3* db;
    sqlite3_stmt* stmt{};
    void check(int result) const {if(result!=SQLITE_OK) failed(db);}
public:
    Query(sqlite3* d,const char* sql):db(d) {
        check(sqlite3_prepare_v2(db,sql,-1,&stmt,nullptr));
    }
    ~Query(){sqlite3_finalize(stmt);}
    Query(const Query&)=delete;
    Query& operator=(const Query&)=delete;
    void integer(int n,std::int64_t v){check(sqlite3_bind_int64(stmt,n,v));}
    void real(int n,double v){check(sqlite3_bind_double(stmt,n,v));}
    void text(int n,std::string_view s){check(sqlite3_bind_text(stmt,n,s.data(),int(s.size()),SQLITE_TRANSIENT));}
    void blob(int n,std::span<const std::byte> b){
        check(sqlite3_bind_blob64(stmt,n,b.data(),b.size(),SQLITE_STATIC));
    }
    void bind(RecordKey k) {
        integer(1,k.driver);
        integer(2,unsigned(k.car));
        integer(3,unsigned(k.circuit));
    }
    bool next(){
        auto result=sqlite3_step(stmt);
        if(result==SQLITE_ROW) return true;
        if(result!=SQLITE_DONE) failed(db);
        return false;
    }
    void reset(){check(sqlite3_reset(stmt));}
    std::int64_t number(int col) const {return sqlite3_column_int64(stmt,col);}
    double seconds(int col) const {return sqlite3_column_double(stmt,col);}
    std::string string(int col) const {
        auto* p=sqlite3_column_text(stmt,col);
        return p?std::string(reinterpret_cast<const char*>(p),sqlite3_column_bytes(stmt,col)):std::string{};
    }
    std::span<const std::byte> bytes(int col) const {
        auto* p=static_cast<const std::byte*>(sqlite3_column_blob(stmt,col));
        return {p,p?std::size_t(sqlite3_column_bytes(stmt,col)):0};
    }
    DriverProfile profile() const {
        auto name=string(1);
        if(number(0)<=0 || !RecordBook::validName(name) || number(2)<0 ||
           number(2)>=int(cars.size()) || number(3)<0 || number(3)>=int(circuits.size()))
            throw std::runtime_error("Perfil local no válido");
        return {number(0),std::move(name),Car(number(2)),Circuit(number(3))};
    }
    LapTimes times() const {
        LapTimes result{seconds(0),{seconds(1),seconds(2),seconds(3)}};
        auto data=bytes(4);
        if(data.size()!=sizeof(result.corners)) throw std::runtime_error("Parciales no válidos");
        std::memcpy(&result.corners,data.data(),data.size());
        return result;
    }
};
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
RecordBook::RecordBook(const std::filesystem::path& folder) {
    if(folder.empty()) throw std::invalid_argument("Falta la carpeta de tiempos");
    std::filesystem::create_directories(folder);
    try {
        auto path=folder/"Autodromo.sqlite3";
        if(sqlite3_open_v2(path.c_str(),&db_,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE,nullptr)!=SQLITE_OK)
            throw std::runtime_error("No se pudo abrir el archivo de tiempos");
        sqlite3_busy_timeout(db_,2000);
        sqlite3_limit(db_,SQLITE_LIMIT_LENGTH,32*1024*1024);
        run(db_,"PRAGMA foreign_keys=ON; PRAGMA synchronous=FULL;");
        std::int64_t version=0;
        {
            Query q(db_,"PRAGMA user_version");
            if(!q.next()) failed(db_);
            version=q.number(0);
        }
        if(version==2) return;
        if(version!=0 && version!=1) throw std::runtime_error("Versión de tiempos incompatible");
        // Add a circuit by rebuilding the two tables with a wider CHECK.
        // Keep ghost blobs in place. Validate every reference before commit.
        run(db_,"PRAGMA foreign_keys=OFF");
        Transaction init(db_);
        {
            Query current(db_,"PRAGMA user_version");
            if(!current.next()) failed(db_);
            version=current.number(0); // Another launch may have migrated while we waited.
        }
        if(version==1) {
            run(db_,R"SQL(
                CREATE TABLE drivers_v2(
                    id INTEGER PRIMARY KEY, name TEXT NOT NULL, folded TEXT UNIQUE NOT NULL,
                    car INTEGER NOT NULL DEFAULT 1 CHECK(car BETWEEN 0 AND 2),
                    circuit INTEGER NOT NULL DEFAULT 1 CHECK(circuit BETWEEN 0 AND 2)
                );
                INSERT INTO drivers_v2 SELECT id,name,folded,car,circuit FROM drivers;
                DROP TABLE drivers;
                ALTER TABLE drivers_v2 RENAME TO drivers;
                CREATE TABLE laps_v2(
                    id INTEGER PRIMARY KEY, driver INTEGER NOT NULL REFERENCES drivers(id),
                    car INTEGER NOT NULL CHECK(car BETWEEN 0 AND 2), circuit INTEGER NOT NULL CHECK(circuit BETWEEN 0 AND 2),
                    elapsed REAL NOT NULL CHECK(elapsed>0 AND elapsed<=1200),
                    s1 REAL NOT NULL, s2 REAL NOT NULL, s3 REAL NOT NULL,
                    corners BLOB NOT NULL CHECK(length(corners)=256),
                    finished INTEGER NOT NULL, legacy INTEGER NOT NULL
                );
                INSERT INTO laps_v2 SELECT id,driver,car,circuit,elapsed,s1,s2,s3,corners,finished,legacy FROM laps;
                DROP TABLE laps;
                ALTER TABLE laps_v2 RENAME TO laps;
            )SQL");
        } else if(version!=0 && version!=2) throw std::runtime_error("Versión de tiempos incompatible");
        run(db_,R"SQL(
            CREATE TABLE IF NOT EXISTS drivers(
                id INTEGER PRIMARY KEY, name TEXT NOT NULL, folded TEXT UNIQUE NOT NULL,
                car INTEGER NOT NULL DEFAULT 1 CHECK(car BETWEEN 0 AND 2),
                circuit INTEGER NOT NULL DEFAULT 1 CHECK(circuit BETWEEN 0 AND 2)
            );
            CREATE TABLE IF NOT EXISTS selection(
                id INTEGER PRIMARY KEY CHECK(id=1), driver INTEGER NOT NULL REFERENCES drivers(id)
            );
            CREATE TABLE IF NOT EXISTS laps(
                id INTEGER PRIMARY KEY, driver INTEGER NOT NULL REFERENCES drivers(id),
                car INTEGER NOT NULL CHECK(car BETWEEN 0 AND 2), circuit INTEGER NOT NULL CHECK(circuit BETWEEN 0 AND 2),
                elapsed REAL NOT NULL CHECK(elapsed>0 AND elapsed<=1200),
                s1 REAL NOT NULL, s2 REAL NOT NULL, s3 REAL NOT NULL,
                corners BLOB NOT NULL CHECK(length(corners)=256),
                finished INTEGER NOT NULL, legacy INTEGER NOT NULL
            );
            CREATE INDEX IF NOT EXISTS newest ON laps(driver,car,circuit,id DESC);
            CREATE INDEX IF NOT EXISTS pace ON laps(driver,car,circuit,elapsed);
            CREATE UNIQUE INDEX IF NOT EXISTS migrated ON laps(circuit) WHERE legacy=1;
            CREATE TABLE IF NOT EXISTS ghosts(
                driver INTEGER NOT NULL, car INTEGER NOT NULL, circuit INTEGER NOT NULL,
                lap INTEGER UNIQUE NOT NULL REFERENCES laps(id), geometry INTEGER NOT NULL,
                checksum INTEGER NOT NULL, tape BLOB NOT NULL, PRIMARY KEY(driver,car,circuit)
            );
            INSERT OR IGNORE INTO drivers(id,name,folded) VALUES(1,'Piloto 1','piloto 1');
            INSERT OR IGNORE INTO selection VALUES(1,1);
            PRAGMA user_version=2;
        )SQL");
        Query foreignKeys(db_,"PRAGMA foreign_key_check");
        if(foreignKeys.next()) throw std::runtime_error("Referencias de tiempos incompatibles");
        init.commit();
        run(db_,"PRAGMA foreign_keys=ON");
    } catch(...) {
        sqlite3_close(db_);
        throw;
    }
}
RecordBook::~RecordBook(){sqlite3_close(db_);}
DriverProfile RecordBook::active() const {
    Query q(db_,"SELECT d.id,name,car,circuit FROM drivers d JOIN selection s ON d.id=s.driver WHERE s.id=1");
    if(!q.next()) throw std::runtime_error("No hay un piloto activo");
    return q.profile();
}
std::vector<DriverCard> RecordBook::drivers() const {
    std::vector<DriverCard> list;
    // Compare each driver only against their own last car and circuit.
    Query q(db_,"SELECT d.id,d.name,d.car,d.circuit,min(l.elapsed),count(l.id) FROM drivers d "
                "LEFT JOIN laps l ON l.driver=d.id AND l.car=d.car AND l.circuit=d.circuit "
                "GROUP BY d.id ORDER BY d.id");
    while(q.next()) list.push_back({q.profile(),q.seconds(4),unsigned(q.number(5))});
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
void RecordBook::rename(DriverID id,std::string_view name) {
    Query q(db_,"UPDATE drivers SET name=?,folded=? WHERE id=?");
    setName(q,name);
    q.integer(3,id);
    q.next();
    ensureDriver(db_);
}
void RecordBook::choose(RecordKey key) {
    Transaction tx(db_);
    Query q(db_,"UPDATE drivers SET car=?2,circuit=?3 WHERE id=?1");
    q.bind(key);
    q.next();
    ensureDriver(db_);
    activate(db_,key.driver);
    tx.commit();
}
History RecordBook::history(RecordKey key,unsigned offset,unsigned limit) const {
    History out;
    Query overview(db_,"SELECT min(elapsed),min(s1),min(s2),min(s3),count(*) FROM laps WHERE driver=? AND car=? AND circuit=?");
    overview.bind(key);
    if(!overview.next()) failed(db_);
    out.best=overview.seconds(0);
    out.fastestSectors={overview.seconds(1),overview.seconds(2),overview.seconds(3)};
    out.total=unsigned(overview.number(4));
    if(offset>=out.total || !limit) return out;
    Query q(db_,"SELECT elapsed,s1,s2,s3,corners,finished FROM laps WHERE driver=? AND car=? AND circuit=? "
                "ORDER BY id DESC LIMIT ? OFFSET ?");
    q.bind(key);
    q.integer(4,limit);
    q.integer(5,offset);
    while(q.next()) {
        auto lap=q.times();
        if(!sane(lap,key.circuit)) throw std::runtime_error("Tiempo local no válido");
        out.laps.push_back({lap,q.number(5)});
    }
    return out;
}
bool RecordBook::imported(Circuit circuit) const {
    Query q(db_,"SELECT 1 FROM laps WHERE legacy=1 AND circuit=?");
    q.integer(1,unsigned(circuit));
    return q.next();
}
void RecordBook::save(RecordKey key,std::span<const LapResult> finishes,TapeView fastest,bool legacy) {
    if(finishes.empty()) return;
    if(legacy && (key.driver!=1 || key.car!=Car::bruma || finishes.size()!=1))
        throw std::invalid_argument("Perfil de migración no válido");
    Transaction tx(db_);
    if(legacy && imported(key.circuit)) return;
    Query q(db_,"INSERT INTO laps(driver,car,circuit,elapsed,s1,s2,s3,corners,finished,legacy)"
                " VALUES(?,?,?,?,?,?,?,?,?,?)");
    std::int64_t candidate=0;
    for(const auto& finish:finishes) {
        const auto& times=finish.times;
        if(!sane(times,key.circuit)) throw std::runtime_error("Vuelta no recuperable");
        q.bind(key);
        q.real(4,times.lap);
        for(int i=0;i<3;++i) q.real(i+5,times.sectors[i]);
        q.blob(8,std::as_bytes(std::span(times.corners)));
        q.integer(9,finish.date);
        q.integer(10,legacy);
        q.next();
        if(times.lap==fastest.seconds && !candidate) candidate=sqlite3_last_insert_rowid(db_);
        q.reset();
    }
    if(!fastest.keys.empty()) {
        if(!candidate) throw std::invalid_argument("Grabación sin tiempo asociado");
        // Compare inside the write transaction as a second instance may
        // have set a better time since this session began.
        Query best(db_,"SELECT id FROM laps WHERE driver=? AND car=? AND circuit=? ORDER BY elapsed,id LIMIT 1");
        best.bind(key);
        if(best.next() && best.number(0)==candidate) {
            Query tape(db_,"INSERT OR REPLACE INTO ghosts(driver,car,circuit,lap,geometry,checksum,tape) VALUES(?,?,?,?,?,?,?)");
            tape.bind(key);
            tape.integer(4,candidate);
            tape.integer(5,std::bit_cast<std::int64_t>(fastest.geometry));
            tape.integer(6,std::bit_cast<std::int64_t>(fastest.checksum));
            tape.blob(7,fastest.keys);
            tape.next();
        }
    }
    tx.commit();
}
bool RecordBook::read(RecordKey key,const std::function<bool(const LapTimes&,TapeView)>& accept) const {
    Query q(db_,"SELECT elapsed,s1,s2,s3,corners,g.geometry,g.checksum,g.tape FROM ghosts g "
                "JOIN laps l ON g.lap=l.id AND g.driver=l.driver AND g.circuit=l.circuit AND g.car=l.car "
                "WHERE g.driver=? AND g.car=? AND g.circuit=?");
    q.bind(key);
    if(!q.next()) return false;
    auto times=q.times();
    if(!sane(times,key.circuit)) return false;
    return accept(times,{times.lap,std::bit_cast<std::uint64_t>(q.number(5)),
                        std::bit_cast<std::uint64_t>(q.number(6)),q.bytes(7)});
}
}
