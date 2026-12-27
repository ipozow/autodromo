#include "Check.hpp"
#include "sim/LapRun.hpp"
#include <cstdio>
#include <sqlite3.h>
#include <unistd.h>

using namespace autodromo;
namespace fs=std::filesystem;

namespace {
void upgrade(const fs::path& root,const Track& track) {
    auto file=root/"Autodromo.sqlite3";
    sqlite3* handle{};
    CHECK(sqlite3_open(file.c_str(),&handle)==SQLITE_OK);
    // Exercise the original constraints, including dependent foreign keys.
    CHECK(sqlite3_exec(handle,R"SQL(
        CREATE TABLE drivers(id INTEGER PRIMARY KEY, name TEXT NOT NULL, folded TEXT UNIQUE NOT NULL,
                             car INTEGER DEFAULT 1, circuit INTEGER DEFAULT 1 CHECK(circuit IN (0,1)));
        CREATE TABLE selection(id INTEGER PRIMARY KEY,driver INTEGER REFERENCES drivers(id));
        CREATE TABLE laps(id INTEGER PRIMARY KEY, driver INTEGER REFERENCES drivers(id),car INTEGER,
                          circuit INTEGER CHECK(circuit IN (0,1)),elapsed REAL,s1 REAL,s2 REAL,s3 REAL,
                          corners BLOB,finished INTEGER,legacy INTEGER);
        CREATE TABLE ghosts(driver INTEGER,car INTEGER,circuit INTEGER,lap INTEGER UNIQUE REFERENCES laps(id),
                            geometry INTEGER,checksum INTEGER,tape BLOB,PRIMARY KEY(driver,car,circuit));
        INSERT INTO drivers VALUES(1,'Piloto 1','piloto 1',1,1),(7,'Inés','inés',2,0);
        INSERT INTO selection VALUES(1,7);
        INSERT INTO laps VALUES(19,7,2,0,93.5,31.5,30,32,zeroblob(256),250,0);
        INSERT INTO ghosts VALUES(7,2,0,19,108,320,x'4a47');
        PRAGMA user_version=1;
    )SQL",nullptr,nullptr,nullptr)==SQLITE_OK);
    CornerTimes old{};
    old.fill(7.25);
    sqlite3_stmt* stmt{};
    CHECK(sqlite3_prepare_v2(handle,"UPDATE laps SET corners=?",-1,&stmt,nullptr)==SQLITE_OK);
    CHECK(sqlite3_bind_blob(stmt,1,old.data(),sizeof(old),SQLITE_TRANSIENT)==SQLITE_OK);
    CHECK(sqlite3_step(stmt)==SQLITE_DONE);
    CHECK(sqlite3_finalize(stmt)==SQLITE_OK);
    CHECK(sqlite3_close(handle)==SQLITE_OK);
    {
        RecordBook db(root);
        CHECK(db.active().name=="Inés" && db.drivers().size()==2);
        RecordKey key{7,Car::filo,Circuit::bahia};
        CHECK(db.history(key).total==1 && db.history(key).laps[0].times.corners==old);
        CHECK(db.read(key,[](const LapTimes& t,TapeView tape){
            return t.lap==93.5 && tape.geometry==108 && tape.checksum==320 &&
                tape.keys.size()==2 && tape.keys.front()==std::byte{0x4a};
        }));
        db.choose({7,Car::filo,track.id()});
    }
    RecordBook db(root);
    CHECK(db.active().id==7 && db.active().circuit==Circuit::spa);
    CHECK(db.history({7,Car::filo,Circuit::spa}).total==0);
}

void geometry(const Track& track) {
    CHECK(track.length()==7004 && track.spa() && !track.mountain());
    CHECK(track.turns().size()==19 && track.turns().size()==circuitInfo(track.id()).turns);
    CHECK(track.stations().size()==4096);
    auto split=track.sectors();
    CHECK(split[0]==2243.5 && std::abs(split[1]-5112.7)<.01 && split[2]==7004);
    float low=1000,high=-1000,grade=0;
    double arc=0;
    for(auto& st:track.stations()) {
        low=std::min(low,st.height);high=std::max(high,st.height);
        grade=std::max(grade,std::abs(st.grade));
        arc+=simd_distance(st.world(),track.at(st.distance+track.spacing()).world());
        CHECK(std::isfinite(st.bank) && std::abs(st.bank)<.04);
        CHECK(st.leftWall>st.width+2.1 && st.rightWall>st.width+2.1);
        CHECK(track.canopy(st.point)>=0 && track.canopy(st.point)<=1);
        CHECK(std::abs(track.terrain(st.point)-st.height)<9);
        CHECK(std::abs(track.project(st.at(2),int(st.distance/track.spacing())).offset-2)<.025f);
    }
    std::printf("Spa | 3D length %.3f m | height %.3f m | peak grade %.2f%%\n",arc,high-low,grade*100);
    CHECK(std::abs(arc-7004)<.20 && grade>.125 && grade<.17 && high-low>100);
    CHECK(track.at(1060).height>track.at(900).height+12 && track.at(1000).grade>.10f);
    CHECK(track.at(230).curvature>.05f && track.at(6655).curvature<-.05f);
}
}

int main(int argc,char** argv) {
    CHECK(argc==2);
    Track track(Circuit::spa,argv[1]);
    geometry(track);
    auto root=fs::temp_directory_path()/("ad-spa-test-"+std::to_string(getpid()));
    CHECK(fs::create_directory(root));
    upgrade(root,track);
    double last=500;
    // The enum is a stable storage key. Order the performance checks by pace.
    for(auto model:{Car::cala,Car::bruma,Car::arco,Car::filo}) {
        LapRun drive(track,-43,true,root,model,7);
        float wide=0;
        for(unsigned tick=0;tick<FixedClock::hz*400 && drive.trial.lap()<2;++tick) {
            drive.step();
            auto& st=drive.car.contact();
            wide=std::max(wide,std::abs(st.offset));
            CHECK(std::isfinite(drive.car.state().speed) && drive.car.state().impact==0);
        }
        drive.trial.flush();
        auto r=drive.trial.read();
        std::printf("%s | lap %.3f s | max offset %.2f m\n",spec(model).name,r.last,wide);
        CHECK(r.lap==2 && r.last>0 && r.last<last && r.hasGhost && wide<6);
        last=r.last;
        for(int k=0;k<19;++k) CHECK(r.lastCorners[k]>0);
        RecordBook db(root);
        CHECK(db.history({7,model,Circuit::spa}).total==1);
        CHECK(db.history({1,model,Circuit::spa}).total==0);
        CHECK(TimeTrial(track,true,root,7,model).read().best==last);
    }
    CHECK(RecordBook(root).history({7,Car::filo,Circuit::bahia}).best==93.5);
    fs::remove_all(root);
}
