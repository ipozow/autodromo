#include "Check.hpp"
#include "sim/LapRun.hpp"
#include <cstdio>
#include <fstream>
#include <sqlite3.h>
#include <unistd.h>

namespace fs=std::filesystem;
using namespace autodromo;
namespace {
void expectFailure(auto&& operation) {
    bool rejected=false;
    try {operation();} catch(const std::exception&) {rejected=true;}
    CHECK(rejected);
}
void profiles(const fs::path& folder,const Track& track) {
    RecordBook db(folder);
    CHECK(db.active().id==1 && db.active().car==Car::bruma);
    for(auto name:{""," ../a","Al/ice","   ","-","Invalid\n","  X","x ","12345678901234567","R\xff"})
        expectFailure([&]{db.create(name);});
    CHECK(db.drivers().size()==1);
    db.rename(1,"Inés 07");
    expectFailure([&]{db.create("INÉS 07");});
    auto second=db.create("Nicolás");
    CHECK(second.id==2 && db.active().id==2);
    expectFailure([&]{db.rename(2,"inés 07");});
    CHECK(db.active().name=="Nicolás");
    expectFailure([&]{db.choose({273,Car::filo,Circuit::bahia});});
    db.choose({second.id,Car::filo,Circuit::bahia});
    CHECK(RecordBook(folder).active().circuit==Circuit::bahia && db.active().car==Car::filo);
    RecordKey slot{2,Car::filo,track.id()};
    {
        LapRun invalid(track,-43,true,folder,slot.car,slot.driver);
        invalid.seek(1,10);
        invalid.trial.recover(invalid.car.contact().road.distance);
        invalid.seek(2,3);
        CHECK(invalid.trial.read().last==0);
    }
    {
        LapRun free(track,-43,false,folder,slot.car,slot.driver);
        free.seek(0,120);
        CHECK(free.trial.read().phase==TrialPhase::practice);
    }
    CHECK(db.history(slot).total==0);
}
void migrate(const fs::path& folder,const Track& track,const char* original) {
    auto old=folder/"mount-panorama.ghost";
    if(original) fs::copy_file(original,old);
    else {
        LapRun legacy(track,-43,true,folder);
        legacy.seek(2,0);
    }
    auto size=fs::file_size(old);
    auto stamp=fs::last_write_time(old);
    RecordBook db(folder);
    auto prior=TimeTrial(track,true,folder).read().best;
    CHECK(prior>0);
    for(int i=0;i<2;++i) TimeTrial::importLegacy(track,folder,db);
    CHECK(db.imported(track.id()));
    auto results=db.history({1,Car::bruma,track.id()});
    CHECK(results.total==1 && results.best==prior && results.laps[0].times.lap==prior);
    CHECK(db.active().id==2 && db.history({2,Car::bruma,track.id()}).total==0);
    CHECK(db.history({1,Car::filo,track.id()}).total==0);
    CHECK(db.history({1,Car::bruma,Circuit::bahia}).total==0);
    CHECK(TimeTrial(track,true,folder,1,Car::bruma).read().best==prior);
    CHECK(fs::file_size(old)==size && fs::last_write_time(old)==stamp);
    std::puts("Legacy best imported once into first profile with the original time and ghost");
}
void sessions(const fs::path& folder,const Track& track,Car model,DriverID driver) {
    RecordKey slot{driver,model,track.id()};
    auto other=slot;
    other.driver=driver==1?2:1;
    RecordBook before(folder);
    auto was=before.history(slot),untouched=before.history(other);
    TrialView live;
    {
        LapRun run(track,-43,true,folder,model,driver);
        run.seek(3,0,true);
        run.trial.flush();
        live=run.trial.read();
        CHECK(live.storage==RecordStatus::saved && live.best>0);
        auto h=before.history(slot);
        CHECK(h.total==was.total+2 && h.laps[0].times.lap==live.last);
        CHECK(h.laps[0].times.corners==live.lastCorners && h.laps[0].times.sectors==live.lastTimes);
        CHECK(before.history(slot,1,1).laps.front().times.lap==h.laps[1].times.lap);
        CHECK(before.history(slot,h.total).laps.empty());
        CHECK(h.laps[0].date>0 && h.best==live.best);
        for(int i=0;i<3;++i) CHECK(h.fastestSectors[i]<=live.lastTimes[i]);
        // Transaction rollback must also roll back an earlier valid row.
        auto faulty=h.laps;
        faulty[1].times.sectors[1]=0;
        expectFailure([&]{before.save(slot,faulty);});
        CHECK(before.history(slot).total==h.total);
        CHECK(before.history(other).total==untouched.total);
    }
    RecordBook next(folder);
    auto summary=next.history(slot);
    CHECK(summary.total==was.total+2 && summary.best==live.best);
    LapRun restarted(track,-43,true,folder,model,driver);
    restarted.seek(1,2);
    auto best=restarted.trial.read();
    CHECK(best.mode==GhostMode::best && !restarted.trial.read(GhostMode::previous).hasGhost);
    CHECK(best.reference==live.best && best.last==0 && best.hasGhost);
    CHECK(best.bestCorners==live.bestCorners);
}
void personalBest(const fs::path& folder,const Track& track) {
    const RecordKey key{1,Car::bruma,track.id()};
    RecordBook db(folder);
    auto open=[&] {return LapRun(track,-43,true,folder,key.car,key.driver);};
    TrialView saved;
    {
        auto run=open();
        run.seek(1,0);
        CHECK(!run.trial.read().hasGhost);
        for(int i=0;i<96;++i) run.step({0,1});
        run.seek(2,0);
        saved=run.trial.read();
        CHECK(saved.improved && saved.hasGhost && saved.reference==saved.last);
    }
    // The same first two seconds make both the clock and the sampled
    // recording directly comparable across application restarts.
    TrialView original;
    {
        auto slower=open();
        slower.seek(1,2);
        original=slower.trial.read();
        CHECK(original.mode==GhostMode::best && original.hasGhost && original.last==0);
        CHECK(original.reference==saved.best && original.referenceTimes==saved.bestTimes);
        CHECK(original.bestCorners==saved.bestCorners);
        while(slower.trial.lap()<2 && slower.ticks<FixedClock::hz*200)
            slower.step(slower.car.benchmarkInput(.84f));
        CHECK(slower.trial.lap()==2);
        slower.seek(2,2);
        auto best=slower.trial.read();
        auto previous=slower.trial.read(GhostMode::previous);
        CHECK(!best.improved && best.last>best.best && best.reference==saved.best);
        CHECK(previous.reference==best.last && previous.hasGhost && best.hasGhost);
        CHECK(previous.ghostDistance>best.ghostDistance+2);
    }
    TrialView beaten;
    {
        auto faster=open();
        faster.seek(1,2);
        auto best=faster.trial.read();
        CHECK(best.reference==saved.best && best.hasGhost && best.referenceTimes==original.referenceTimes);
        CHECK(best.ghostDistance==original.ghostDistance && best.ghost.speed==original.ghost.speed);
        CHECK(best.ghost.position.x==original.ghost.position.x && best.ghost.position.y==original.ghost.position.y);
        faster.seek(2,0);
        beaten=faster.trial.read();
        CHECK(beaten.improved && beaten.best<saved.best && beaten.reference==beaten.last);
    }
    auto final=open();
    final.seek(1,2);
    auto best=final.trial.read();
    CHECK(best.reference==beaten.best && best.ghostDistance>original.ghostDistance+2);
    CHECK(db.history(key).total==3 && db.history(key).best==beaten.best);
}
void unavailable(const fs::path& folder,const Track& track) {
    // Inject a transaction failure after the lap insert. A half-written
    // result must never become visible, and a retry must not duplicate it.
    RecordBook db(folder);
    RecordKey key{1,Car::cala,track.id()};
    sqlite3* handle{};
    CHECK(sqlite3_open((folder/"Autodromo.sqlite3").c_str(),&handle)==SQLITE_OK);
    auto sql=[&](const char* statement) {
        CHECK(sqlite3_exec(handle,statement,nullptr,nullptr,nullptr)==SQLITE_OK);
    };
    sql("CREATE TRIGGER lose_write BEFORE INSERT ON ghosts BEGIN SELECT RAISE(ABORT,'test write interrupted'); END");
    {
        LapRun drive(track,-43,true,folder,key.car,key.driver);
        drive.seek(2,0);
        drive.trial.flush();
        auto first=drive.trial.read();
        CHECK(first.best>0 && first.storage==RecordStatus::failed);
        CHECK(db.history(key).total==0);
        drive.seek(3,0,true);
        drive.trial.flush();
        CHECK(db.history(key).total==0 && drive.trial.read().storage==RecordStatus::failed);
        sql("DROP TRIGGER lose_write");
        drive.trial.flush();
        drive.trial.flush();
        auto recovered=db.history(key);
        CHECK(recovered.total==2 && recovered.best==drive.trial.read().best);
        CHECK(recovered.laps[1].times.lap==first.best);
        CHECK(drive.trial.read().storage==RecordStatus::saved);
        // A failed slower result also retries even when it has no new tape.
        sql("CREATE TRIGGER lose_slow BEFORE INSERT ON laps BEGIN SELECT RAISE(ABORT,'test lap interrupted'); END");
        drive.seek(4,0);
        drive.trial.flush();
        CHECK(drive.trial.read().storage==RecordStatus::failed && db.history(key).total==2);
        sql("DROP TRIGGER lose_slow");
    }
    CHECK(sqlite3_close(handle)==SQLITE_OK);
    CHECK(db.history(key).total==3);
    CHECK(TimeTrial(track,true,folder,1,key.car).read().best==db.history(key).best);
}
void overlapping(const fs::path& folder,const Track& track) {
    // Both windows begin before either has a record. The second one must
    // append its slower lap without replacing the newer, faster ghost.
    RecordBook db(folder);
    RecordKey key{1,Car::bruma,track.id()};
    LapRun fast(track,-43,true,folder,key.car,key.driver);
    LapRun slow(track,-43,true,folder,key.car,key.driver);
    fast.seek(2,0);
    slow.seek(1,0);
    for(int i=0;i<180;++i) slow.step({0,1});
    fast.trial.flush();
    auto record=fast.trial.read().best;
    slow.seek(2,0);
    slow.trial.flush();
    CHECK(record>0 && slow.trial.read().last>record);
    auto visible=db.history(key);
    CHECK(visible.total==2 && visible.best==record && visible.laps.front().times.lap>record);
    CHECK(TimeTrial(track,true,folder,key.driver,key.car).read().best==record);
}
void corrupt(const fs::path& folder,const Track& track) {
    RecordBook db(folder);
    RecordKey key{2,Car::filo,track.id()};
    auto count=db.history(key).total;
    CHECK(count==2);
    sqlite3* handle{};
    CHECK(sqlite3_open((folder/"Autodromo.sqlite3").c_str(),&handle)==SQLITE_OK);
    CHECK(sqlite3_exec(handle,"UPDATE ghosts SET checksum=0 WHERE driver=2 AND car=2 AND circuit=0",
                       nullptr,nullptr,nullptr)==SQLITE_OK);
    CHECK(sqlite3_close(handle)==SQLITE_OK);
    auto after=TimeTrial(track,true,folder,2,Car::filo).read();
    CHECK(after.storage==RecordStatus::failed && !after.best && !after.hasGhost);
    CHECK(db.history(key).total==count);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    auto base=fs::temp_directory_path()/("Autodromo Profiles "+std::to_string(getpid()));
    CHECK(fs::create_directory(base));
    Track bay, mountain(Circuit::panorama,argv[1]);
    profiles(base,bay);
    migrate(base,mountain,argc==3?argv[2]:nullptr);
    for(auto c:cars) for(auto id:{1,2}) sessions(base,bay,c,id);
    sessions(base,mountain,Car::filo,2);
    {
        RecordBook db(base);
        CHECK(db.active().id==2);
        db.rename(2,"Isa");
        CHECK(db.active().name=="Isa" && db.history({2,Car::filo,Circuit::panorama}).total==2);
    }
    unavailable(base/"interrupted",bay);
    personalBest(base/"personal-best",bay);
    overlapping(base/"two-sessions",bay);
    corrupt(base,bay);
    fs::remove_all(base);
    std::puts("Profiles, names, two circuits, three cars, all valid times, sectors and ghost isolation passed");
}
