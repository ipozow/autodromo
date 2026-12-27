#include "Check.hpp"
#include "sim/LapRun.hpp"
#include <cstdio>
#include <fstream>
#include <future>
#include <latch>
#include <sqlite3.h>
#include <thread>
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
    CHECK(db.history(slot).total==0 && db.career(slot.driver)==Career{} && db.recentAwards(slot.driver).empty());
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
    CHECK(db.career(1)==Career{});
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
        faulty[0].event=newFinishId();
        faulty[1].times.sectors[1]=0;
        auto balance=before.career(slot.driver);
        expectFailure([&]{before.save(slot,faulty);});
        CHECK(before.history(slot).total==h.total && before.career(slot.driver)==balance);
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
        CHECK(first.best>0 && first.storage==RecordStatus::failed && first.reward==Reward{} && !first.reputationAfter);
        CHECK(db.history(key).total==0 && db.career(key.driver)==Career{} && db.recentAwards(key.driver).empty());
        drive.seek(3,0,true);
        drive.trial.flush();
        CHECK(db.history(key).total==0 && drive.trial.read().storage==RecordStatus::failed);
        sql("DROP TRIGGER lose_write");
        drive.trial.flush();
        drive.trial.flush();
        auto recovered=db.history(key);
        CHECK(recovered.total==2 && recovered.best==drive.trial.read().best);
        CHECK((db.career(key.driver)==Career{80,4,0,0,0,2}));
        auto paid=db.recentAwards(key.driver);
        CHECK(paid.size()==2 && paid[0].seconds==recovered.laps[0].times.lap && paid[1].seconds==first.best);
        CHECK(drive.trial.read().rewardLap==2 && drive.trial.read().reward==lapReward());
        CHECK(drive.trial.read().reputationAfter==4);
        CHECK(recovered.laps[1].times.lap==first.best);
        CHECK(drive.trial.read().storage==RecordStatus::saved);
        // A failed slower result also retries even when it has no new tape.
        sql("CREATE TRIGGER lose_slow BEFORE INSERT ON laps BEGIN SELECT RAISE(ABORT,'test lap interrupted'); END");
        drive.seek(4,0);
        drive.trial.flush();
        CHECK(drive.trial.read().storage==RecordStatus::failed && db.history(key).total==2);
        CHECK(!drive.trial.read().reputationAfter);
        sql("DROP TRIGGER lose_slow");
    }
    CHECK(sqlite3_close(handle)==SQLITE_OK);
    CHECK(db.history(key).total==3);
    CHECK((db.career(key.driver)==Career{120,6,0,0,0,3}));
    CHECK(db.recentAwards(key.driver).size()==3);
    CHECK(TimeTrial(track,true,folder,1,key.car).read().best==db.history(key).best);
}
void closeDuringSave(const fs::path& folder,const Track& track) {
    RecordBook db(folder);
    RecordKey key{1,Car::bruma,track.id()};
    auto other=db.create("Invitada").id;
    sqlite3* writer{};
    CHECK(sqlite3_open((folder/"Autodromo.sqlite3").c_str(),&writer)==SQLITE_OK);
    // The lap worker can still hold a brief schema read at COMMIT.
    // Only this lock fixture waits for it before releasing the writer.
    CHECK(sqlite3_busy_timeout(writer,1000)==SQLITE_OK);
    CHECK(sqlite3_exec(writer,"BEGIN IMMEDIATE",nullptr,nullptr,nullptr)==SQLITE_OK);
    std::latch closing(1);
    auto release=std::async(std::launch::async,[&] {
        closing.wait();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        CHECK(sqlite3_exec(writer,"COMMIT",nullptr,nullptr,nullptr)==SQLITE_OK);
    });
    double best{};
    {
        LapRun run(track,-43,true,folder,key.car,key.driver);
        run.seek(3,0);
        best=run.trial.read().best;
        CHECK(best>0 && !run.trial.read().reward.credits && !db.history(key).total);
        closing.count_down();
        // The first write can still be running and the second lap queued.
        // Normal shutdown must drain both without another simulation step.
    }
    release.get();
    CHECK(sqlite3_close(writer)==SQLITE_OK);
    CHECK((db.career(1)==Career{80,4,0,0,0,2}));
    CHECK(db.active().id==other && db.active().career==Career{});
    CHECK(db.history(key).total==2 && db.recentAwards(1).size()==2);
    CHECK(TimeTrial(track,true,folder,key.driver,key.car).read().best==best);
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
    auto winner=fast.trial.read();
    auto record=winner.best;
    // A locked store must leave driving available. On a later step
    // publish the real winner without reopening the slower session.
    sqlite3* lock{};
    CHECK(sqlite3_open((folder/"Autodromo.sqlite3").c_str(),&lock)==SQLITE_OK);
    CHECK(sqlite3_busy_timeout(lock,1000)==SQLITE_OK);
    CHECK(sqlite3_exec(lock,"BEGIN IMMEDIATE",nullptr,nullptr,nullptr)==SQLITE_OK);
    slow.seek(2,0);
    auto pending=slow.trial.read();
    CHECK(pending.justFinished && pending.storage==RecordStatus::saving && !pending.reward.credits);
    for(int i=0;i<60;++i) slow.step(slow.car.benchmarkInput());
    CHECK(slow.trial.read().elapsed>.24 && db.history(key).total==1);
    CHECK(sqlite3_exec(lock,"ROLLBACK",nullptr,nullptr,nullptr)==SQLITE_OK);
    CHECK(sqlite3_close(lock)==SQLITE_OK);
    for(int i=0;i<1000 && slow.trial.read().storage==RecordStatus::saving;++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        slow.step(slow.car.benchmarkInput());
    }
    auto live=slow.trial.read();
    CHECK(live.storage==RecordStatus::saved && live.reward==lapReward() && live.reputationAfter==4);
    CHECK(record>0 && live.last>record && !live.improved && live.justFinished && live.hasGhost);
    CHECK(live.best==record && live.reference==record && live.bestCorners==winner.bestCorners);
    CHECK(slow.trial.read(GhostMode::previous).reference==live.last);
    CHECK(blendTrial(pending,live,.5f).reference==record);
    auto visible=db.history(key);
    CHECK(visible.total==2 && visible.best==record && visible.laps.front().times.lap>record);
    CHECK(TimeTrial(track,true,folder,key.driver,key.car).read().best==record);

    // Keep the local previous lap and the externally loaded tape alive
    // through the next recording and its completed-lap comparison.
    slow.seek(3,0,true);
    slow.trial.flush();
    auto replay=slow.trial.review(GhostMode::best,true,1,.5);
    CHECK(replay && replay->timing.reference==record && !replay->timing.justFinished);
    CHECK(slow.trial.read(GhostMode::previous,true).reference==live.last);
    CHECK(db.history(key).total==3 && db.career(1).laps==3);
}
void slowerThanBoth(const fs::path& folder,const Track& track) {
    // This instance has a previous best and never submits a candidate
    // tape. Another session beats that best before this lap is saved.
    RecordBook db(folder);
    RecordKey key{1,Car::bruma,track.id()};
    auto open=[&]{return LapRun(track,-43,true,folder,key.car,key.driver);};
    auto drive=[](LapRun& run,float pace) {
        while(run.trial.lap()<2 && run.ticks<200*FixedClock::hz)
            run.step(run.car.benchmarkInput(pace));
        run.trial.flush();
        CHECK(run.trial.lap()==2 && run.trial.read().reward==lapReward());
        return run.trial.read();
    };
    double seed{};
    {
        auto previous=open();
        seed=drive(previous,.9f).best;
    }
    auto slower=open(),faster=open();
    CHECK(slower.trial.read().best==seed);
    auto winner=drive(faster,.99f);
    auto final=drive(slower,.82f);
    CHECK(winner.best<seed && seed<final.last && !final.improved);
    CHECK(final.hasGhost && final.best==winner.best && final.reference==winner.best);
    CHECK(db.history(key).total==3 && db.career(1).laps==3);
}
void tiedRecord(const fs::path& folder,const Track& track) {
    RecordBook db(folder);
    RecordKey key{1,Car::bruma,track.id()};
    Vehicle car(track,key.car);
    car.reset(-43);
    TimeTrial first(track,true,folder,1,key.car),second(track,true,folder,1,key.car);
    first.start(car.contact().road.distance);
    second.start(car.contact().road.distance);
    for(unsigned i=0;i<200*FixedClock::hz && first.lap()<2;++i) {
        car.step(car.benchmarkInput());
        first.advance(car);
        if(first.lap()==2) first.flush();
        // Identical timing and geometry, different tire temperature in
        // the second tape. The first recording must win the exact tie.
        auto a=car.previous(),b=car.state();
        a.wheels[0].tireC=b.wheels[0].tireC=130.f;
        second.advance(car.contact().road.distance,a,b);
    }
    second.flush();
    auto winner=first.read(),tied=second.read();
    CHECK(winner.justFinished && winner.improved && tied.justFinished && !tied.improved);
    CHECK(tied.last==winner.last && tied.best==winner.best);
    CHECK(tied.hasGhost && tied.ghost.wheels[0].tireC<100.f);
    CHECK(second.read(GhostMode::previous).ghost.wheels[0].tireC==130.f);
    CHECK(db.history(key).total==2 && db.career(1).laps==2);
}
void cancelledNotification(const fs::path& folder,const Track& track) {
    RecordBook db(folder);
    RecordKey key{1,Car::bruma,track.id()};
    LapRun run(track,-43,true,folder,key.car,key.driver);
    run.seek(1,0);
    CHECK(!run.trial.read().justFinished);
    run.seek(2,0);
    run.trial.flush();
    auto valid=run.trial.read();
    CHECK(valid.justFinished && valid.reward==lapReward() && valid.rewardLap==1);
    run.recover();
    CHECK(run.trial.read().invalid==TrialInvalid::recovery && !run.trial.read().justFinished);
    run.seek(3,0);
    auto resumed=run.trial.read();
    CHECK(resumed.phase==TrialPhase::timed && !resumed.justFinished && !resumed.reward.credits);
    CHECK(!resumed.reputationAfter && resumed.last==valid.last && resumed.hasGhost);
    CHECK(db.history(key).total==1 && db.career(1).laps==1);
    run.seek(4,0);
    run.trial.flush();
    auto next=run.trial.read();
    CHECK(next.justFinished && next.rewardLap==3 && next.reward==lapReward());
    CHECK(db.history(key).total==2 && db.career(1).laps==2);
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
    slowerThanBoth(base/"slow-save",bay);
    tiedRecord(base/"tied-record",bay);
    cancelledNotification(base/"cancelled",bay);
    closeDuringSave(base/"pending-on-exit",bay);
    corrupt(base,bay);
    fs::remove_all(base);
    std::puts("Profiles, names, two circuits, all cars, paid laps, sectors and ghost isolation passed");
}
