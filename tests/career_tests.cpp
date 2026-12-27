#include "Check.hpp"
#include "sim/Simulation.hpp"
#include <algorithm>
#include <bit>
#include <fstream>
#include <future>
#include <latch>
#include <sqlite3.h>
#include <unistd.h>

using namespace autodromo;
namespace fs=std::filesystem;
namespace {
void expectFailure(auto&& fn) {
    bool failed=false;
    try {fn();} catch(const std::exception&) {failed=true;}
    CHECK(failed);
}
void standings() {
    Career c;
    constexpr std::array thresholds{0,50,150,350,750,1500,3000};
    constexpr std::array names{"Debutante","Club","Regional","Nacional","Internacional","Élite","Leyenda"};
    for(unsigned i=0;i<thresholds.size();++i) {
        c.reputation=thresholds[i];
        CHECK(c.rank()==std::string_view(names[i]));
        CHECK(c.rankFloor()==unsigned(thresholds[i]));
        CHECK(c.nextRank()==unsigned(i+1<thresholds.size()?thresholds[i+1]:0));
        if(i) {
            --c.reputation;
            CHECK(c.rank()==std::string_view(names[i-1]));
        }
    }
    for(unsigned laps:{1,3,5}) for(unsigned level:{0,1,2}) {
        Reward previous{9999,9999};
        for(unsigned position=1;position<=fieldSize;++position) {
            RaceFinish result{1,position,laps,level,650};
            auto reward=raceReward(result);
            CHECK(reward.credits<previous.credits && reward.reputation<previous.reputation);
            CHECK(reward.credits>lapReward().credits*laps && reward.reputation>lapReward().reputation*laps);
            result.clean=true;
            auto clean=raceReward(result);
            CHECK(clean.credits==reward.credits && clean.reputation==reward.reputation+3*laps);
            previous=reward;
        }
    }
}

void classified(const fs::path& folder) {
    RecordBook db(folder);
    RecordKey player{1,Car::arco,Circuit::spa,Weather::storm,{true,true,false,true}};
    auto rival=db.create("Sol");
    db.choose(player);
    for(auto invalid:std::array{
            RaceFinish{0,1,3,0,660},RaceFinish{1,0,3,0,660},RaceFinish{1,7,3,0,660},
            RaceFinish{1,1,2,0,660},RaceFinish{1,1,3,3,660},RaceFinish{1,1,3,0,0},
            RaceFinish{1,1,3,0,-1},RaceFinish{1,1,3,0,NAN},RaceFinish{1,1,3,0,INFINITY}})
        CHECK(db.awardRace(player,invalid)==Reward{});
    RaceFinish win{newFinishId(),1,3,2,660,true};
    CHECK(win.id!=0 && db.awardRace({},win)==Reward{});
    // Inject a failure between the ledger insert and race details.
    sqlite3* raw{};
    CHECK(sqlite3_open((folder/"Autodromo.sqlite3").c_str(),&raw)==SQLITE_OK);
    CHECK(sqlite3_exec(raw,"CREATE TRIGGER interrupt BEFORE INSERT ON race_results "
          "BEGIN SELECT RAISE(ABORT,'interrupted result'); END",nullptr,nullptr,nullptr)==SQLITE_OK);
    expectFailure([&]{db.awardRace(player,win);});
    CHECK(sqlite3_exec(raw,"DROP TRIGGER interrupt",nullptr,nullptr,nullptr)==SQLITE_OK);
    CHECK(sqlite3_close(raw)==SQLITE_OK);
    CHECK(db.active().career==Career{} && db.recentAwards(1).empty());
    // Race two independent connections to publish the same finish.
    auto payout=[&] {return RecordBook(folder).awardRaceWithReceipt(player,win);};
    auto parallel=std::async(std::launch::async,payout);
    auto first=payout(),second=parallel.get();
    auto a=first.reward,b=second.reward;
    CHECK((a.credits+b.credits==2520 && a.reputation+b.reputation==135));
    CHECK((a==Reward{})!=(b==Reward{}));
    CHECK((a.credits?first:second).reputationAfter==135);
    CHECK(!(a.credits?second:first).reputationAfter);
    CHECK(RecordBook(folder).awardRace(player,win)==Reward{});
    CHECK(db.awardRace({rival.id},win)==Reward{});
    CHECK(db.career(rival.id)==Career{});
    for(unsigned place:{2,3,6}) {
        RaceFinish classifiedDriver{newFinishId(),place,1,0,220};
        CHECK(db.awardRace(player,classifiedDriver)==raceReward(classifiedDriver));
    }
    Career expected{3340,175,1,3,4,0};
    CHECK(db.active().career==expected);
    CHECK(db.drivers().front().driver.career==expected);
    db.rename(1,"Victoria");
    db.choose({rival.id});
    auto reopened=RecordBook(folder).active();
    CHECK(reopened.name=="Sol" && reopened.career==Career{});
    CHECK(RecordBook(folder).career(1)==expected);
    const auto awards=RecordBook(folder).recentAwards(1);
    CHECK(awards.size()==4 && db.recentAwards(rival.id).empty());
    constexpr std::array positions{6u,3u,2u,1u};
    constexpr std::array reputation{175,171,156,135};
    for(unsigned i=0;i<awards.size();++i) {
        const auto& row=awards[i];
        CHECK(row.kind==AwardKind::race && row.position==positions[i] && row.date>0 && row.details);
        CHECK(row.car==player.car && row.circuit==player.circuit && row.weather==player.weather);
        CHECK(row.laps==(i==3?win.laps:1) && row.level==(i==3?win.level:0));
        CHECK(row.clean==(i==3) && row.seconds==(i==3?win.seconds:220));
        CHECK(!row.assisted && !row.personalBest);
        CHECK(row.reputationAfter==reputation[i]);
        CHECK(row.reward==raceReward(i==3?win:RaceFinish{1,row.position,1,0,220}));
    }
    CHECK(!awards[0].promotion && !awards[1].promotion);
    CHECK(awards[2].promotion && awards[2].promotion==std::string_view("Regional"));
    CHECK(awards[3].promotion && awards[3].promotion==std::string_view("Club"));
}

LapResult crossing(double seconds,std::int64_t date,std::uint64_t event) {
    LapResult lap{{seconds,{30.,32.,seconds-62.}},date,event};
    lap.times.corners.fill(4.);
    return lap;
}
void recent(const fs::path& folder) {
    RecordBook db(folder);
    RecordKey player{1,Car::arco,Circuit::spa,Weather::rain,{true,false,true,true}};
    db.choose(player);
    std::array unscored{crossing(205,0,0),crossing(206,900,0)};
    CHECK(db.save(player,unscored)==Reward{} && db.history(player).total==0);
    std::array missingDate{crossing(205,100,100),crossing(206,0,101)};
    expectFailure([&]{db.save(player,missingDate);});
    CHECK(!db.history(player).total && db.recentAwards(1).empty());
    RaceFinish win{701,1,1,2,192};
    CHECK(db.awardRace(player,win)==raceReward(win));
    // An asynchronous batch retains its original owner even after a switch.
    // Sequence, clock time and random event IDs deliberately disagree.
    auto other=db.create("Daniel").id;
    std::array batch{crossing(201,900,36),crossing(201,900,14),crossing(199,800,907)};
    auto publish=[&] {return RecordBook(folder).saveWithReceipt(player,batch);};
    auto parallel=std::async(std::launch::async,publish);
    auto first=publish(),second=parallel.get();
    auto a=first.reward,b=second.reward;
    CHECK(a.credits+b.credits==120 && a.reputation+b.reputation==6);
    CHECK((a.credits?first:second).reputationAfter==48);
    CHECK(!(a.credits?second:first).reputationAfter);
    CHECK(db.active().id==other && db.active().career==Career{});
    CHECK(db.awardRace({other},{36,1,1,2,192})==Reward{}); // same event as a paid lap
    CHECK(db.awardRace({other},{77,1,1,2,192}).credits>0);
    auto promotion=crossing(197,600,0x8000000000000001ull);
    std::array next{crossing(201,900,77),promotion,promotion,crossing(205,700,5)};
    auto receipt=db.saveWithReceipt(player,next);
    CHECK((receipt.reward==Reward{80,4}) && receipt.reputationAfter==52);
    CHECK(db.save(player,next)==Reward{} && db.history(player).total==5);
    CHECK(db.recentAwards(other).size()==1);
    CHECK(db.recentAwards(0).empty() && db.recentAwards(100).empty() && db.recentAwards(1,0).empty());
    auto rows=RecordBook(folder).recentAwards(1);
    CHECK(rows.size()==5 && db.recentAwards(1,99).size()==6);
    auto page=db.recentAwards(1,2);
    CHECK(page.size()==2 && page[1].promotion && page[1].promotion==std::string_view("Club"));
    auto middle=db.awardPage(1,1,2);
    CHECK(middle.total==6 && middle.entries.size()==2 && middle.entries.front().promotion);
    CHECK(middle.entries.front().reputationAfter==50 && !middle.entries[1].promotion);
    auto last=db.awardPage(1,5,5);
    CHECK(last.total==6 && last.entries.size()==1 && last.entries.front().reputationAfter==42);
    CHECK(db.awardPage(1,6,5).total==6 && db.awardPage(1,6,5).entries.empty());
    constexpr std::array times{205,197,199,201,201};
    constexpr std::array dates{700,600,800,900,900};
    for(unsigned i=0;i<rows.size();++i) {
        const auto& row=rows[i];
        CHECK(row.kind==AwardKind::timeTrial && !row.position && row.reward==lapReward());
        CHECK(row.details && row.car==player.car && row.circuit==player.circuit);
        CHECK(row.weather==player.weather && row.laps==1 && !row.clean);
        CHECK(row.assisted && row.personalBest==(i==1));
        CHECK(row.date==dates[i] && row.seconds==times[i] && row.reputationAfter==52-2*i);
        CHECK(bool(row.promotion)==(i==1));
    }
    CHECK((db.career(1)==Career{1040,52,1,1,1,5}));
    // A tie keeps the first winner. A guide-only lap is eligible for
    // a separate manual record. Weather is part of the key as well.
    CHECK(db.save(player,std::array{crossing(197,901,18)})==lapReward());
    auto manual=player;
    manual.aids={.line=true};
    CHECK(db.save(manual,std::array{crossing(203,902,19)})==lapReward());
    manual.aids={};
    CHECK(db.save(manual,std::array{crossing(204,903,20)})==lapReward());
    manual.weather=Weather::dry;
    CHECK(db.save(manual,std::array{crossing(188,904,21)})==lapReward());
    auto refreshed=RecordBook(folder).awardPage(1,0,6);
    CHECK(refreshed.entries.size()==6 && refreshed.total==10);
    for(unsigned i=0;i<6;++i) {
        auto& row=refreshed.entries[i];
        CHECK(row.personalBest==(i==0 || i==2 || i==5));
        CHECK(row.assisted==(i>=3));
    }
    CHECK(db.awardPage(1,5,1).entries.at(0).personalBest);
    CHECK(db.save(player,std::array{crossing(196,905,22)})==lapReward());
    CHECK(!db.awardPage(1,6,1).entries.at(0).personalBest);
    CHECK(db.awardPage(1,0,1).entries.at(0).personalBest);
}

void gameplay(const fs::path& folder) {
    Track track;
    RecordBook db(folder);
    {
        // Automated frame captures seek through real laps before rendering.
        Simulation preview(track,true,-43,true,true,folder,2,0,false,Car::bruma,1);
        preview.flushRecords();
        auto lap=preview.read().trial;
        CHECK(lap.lap==2 && lap.last>0 && lap.reward==Reward{} && lap.storage==RecordStatus::memory);
        CHECK(!lap.reputationAfter);
    }
    SessionConfig rules{Discipline::race,1,0};
    {
        LapRun incomplete(track,-43,false,folder,Car::bruma,1,rules);
        for(int i=0;i<5*FixedClock::hz;++i) incomplete.step({1,0});
        CHECK(!incomplete.field().complete());
    }
    CHECK(db.career(1)==Career{} && !db.history({1,Car::bruma,track.id()}).total && db.recentAwards(1).empty());
    for(bool scripted:{true,false}) {
        LapRun session(track,-43,false,folder,Car::bruma,1,rules);
        // Supply identical controls through both paths. Only the player
        // controls path may award the result.
        while(!session.race->complete() && session.ticks<180*FixedClock::hz) {
            if(scripted) session.step();
            else session.step(session.race->scriptedInput());
        }
        auto field=session.field();
        CHECK(field.complete() && !field.entries[0].retired && field.entries[0].finish>0 && !field.saveFailed);
        if(scripted) CHECK(field.reward==Reward{} && !field.reputationAfter && db.career(1)==Career{} && db.recentAwards(1).empty());
        else {
            RaceFinish result{1,field.position,rules.laps,rules.level,field.entries[0].finish,field.clean};
            CHECK(field.reward==raceReward(result));
            for(int i=0;i<10;++i) session.step({});
            auto career=db.career(1);
            CHECK(career.races==1 && career.credits==field.reward.credits && career.reputation==field.reward.reputation);
            CHECK(field.reputationAfter==career.reputation);
            const auto awards=db.recentAwards(1);
            CHECK(awards.size()==1 && awards[0].position==field.position && awards[0].reward==field.reward);
            CHECK(awards[0].details && awards[0].seconds==field.entries[0].finish && awards[0].clean==field.clean);
        }
    }
}

void retryClassification(const fs::path& folder) {
    RecordBook db(folder);
    const auto other=db.create("Iris").id;
    Track track;
    SessionConfig rules{Discipline::race,1,0};
    sqlite3* raw{};
    CHECK(sqlite3_open((folder/"Autodromo.sqlite3").c_str(),&raw)==SQLITE_OK);
    auto sql=[&](const char* text){CHECK(sqlite3_exec(raw,text,nullptr,nullptr,nullptr)==SQLITE_OK);};
    auto finish=[&](LapRun& run) {
        while(run.ticks<140*FixedClock::hz && !run.race->complete())
            run.step(run.car.benchmarkInput());
        auto field=run.field();
        CHECK(field.complete() && field.position==1 && field.clean && !field.entries[0].retired);
        CHECK(field.saveFailed && field.reward==Reward{} && !field.reputationAfter);
        return field.seconds;
    };
    constexpr Career won{600,33,1,1,1,0};
    {
        LapRun a(track,-43,false,folder,Car::cala,1,rules);
        LapRun b(track,-43,false,folder,Car::cala,other,rules);
        sql("BEGIN IMMEDIATE");
        double left=finish(a),right=finish(b);
        a.retryAward();
        b.retryAward();
        CHECK(db.career(1)==Career{} && db.career(other)==Career{});
        sql("COMMIT");
        // Two waiting sessions race for the same write lock. A losing
        // writer must keep its own original event and profile for retry.
        std::latch ready(2);
        auto replay=[&](LapRun& run){ready.arrive_and_wait();run.retryAward();};
        auto parallel=std::async(std::launch::async,[&]{replay(a);});
        replay(b);
        parallel.get();
        for(auto run:{&a,&b}) {
            run->retryAward();
            run->retryAward();
            run->recover();
            run->step({});
            CHECK(!run->field().saveFailed && (run->field().reward==Reward{600,33}));
            CHECK(run->field().reputationAfter==won.reputation);
        }
        CHECK(db.career(1)==won && db.career(other)==won);
        CHECK(db.recentAwards(1).front().seconds==left && db.recentAwards(other).front().seconds==right);
    }
    CHECK(db.career(1)==won && db.career(other)==won);
    {
        // Failed result details roll back the ledger entry. Once storage
        // recovers, leaving the results is the final chance to save.
        sql("CREATE TRIGGER broken BEFORE INSERT ON race_results BEGIN SELECT RAISE(ABORT,'test result'); END");
        LapRun restart(track,-43,false,folder,Car::cala,1,rules);
        finish(restart);
        CHECK(db.career(1)==won);
        sql("DROP TRIGGER broken");
    }
    CHECK(sqlite3_close(raw)==SQLITE_OK);
    CHECK((db.career(1)==Career{1200,66,2,2,2,0}));
    CHECK(db.active().id==other && db.active().career==won);
    CHECK(db.recentAwards(1).size()==2 && db.history({1,Car::cala,track.id()}).total==0);
}

void promotion(const fs::path& folder) {
    Track track;
    RecordBook db(folder);
    RecordKey key{1,Car::bruma,track.id()};
    // Let both writes produce a balance, then fail the COMMIT itself.
    // No receipt can escape a rollback. The same IDs stay payable.
    RecordBook immediate(folder,RecordBook::LockWait::none);
    sqlite3* raw{};
    CHECK(sqlite3_open((folder/"Autodromo.sqlite3").c_str(),&raw)==SQLITE_OK);
    CHECK(sqlite3_exec(raw,"BEGIN; SELECT * FROM drivers",nullptr,nullptr,nullptr)==SQLITE_OK);
    RaceFinish win{11,1,1,2,105}; // 42 points
    std::array batch{crossing(92,120,12),crossing(91,123,13),crossing(90,150,14)};
    expectFailure([&]{immediate.awardRaceWithReceipt(key,win);});
    expectFailure([&]{immediate.saveWithReceipt(key,batch);});
    CHECK(sqlite3_exec(raw,"COMMIT",nullptr,nullptr,nullptr)==SQLITE_OK);
    CHECK(sqlite3_close(raw)==SQLITE_OK);
    CHECK(db.career(1)==Career{} && !db.history(key).total);

    // Two distinct payouts to the same account serialize in either order.
    // Each receipt must see exactly its own place in that sequence.
    std::latch ready(2);
    auto second=std::async(std::launch::async,[&] {
        ready.arrive_and_wait();
        return RecordBook(folder).awardRaceWithReceipt(key,win);
    });
    ready.arrive_and_wait();
    auto laps=db.saveWithReceipt(key,batch);
    auto race=second.get();
    CHECK((race.reputationAfter==42 && laps.reputationAfter==48) ||
          (race.reputationAfter==48 && laps.reputationAfter==6));
    CHECK(!db.awardRaceWithReceipt(key,win).reputationAfter && !db.saveWithReceipt(key,batch).reputationAfter);
    CHECK(db.career(1).reputation==48);

    // Use a distinct car for the live TT so its first valid lap also
    // publishes a new ghost. Hide the promotion in review and on reload.
    LapRun live(track,-43,true,folder,Car::cala,1);
    live.seek(2,0);
    live.trial.flush();
    auto lap=live.trial.read();
    CHECK(lap.rewardLap==1 && lap.reward==lapReward() && lap.reputationAfter==50);
    CHECK(db.recentAwards(1,1).front().promotion==std::string_view("Club"));
    CHECK(!live.trial.read(defaultGhost,true).reputationAfter);
    live.seek(2,25);
    auto clip=live.trial.review(defaultGhost,false,1,0);
    CHECK(clip && !clip->timing.reputationAfter && !clip->timing.reward.credits);
    CHECK(!TimeTrial(track,true,folder,1,Car::cala).read().reputationAfter);

    // A paid screen keeps its own snapshot if another writer advances.
    CHECK(db.awardRaceWithReceipt(key,{15,1,3,2,400,true}).reputationAfter==185);
    CHECK(live.trial.read().reputationAfter==50);
    live.recover();
    CHECK(!live.trial.read().reputationAfter);
}

// Assemble both earlier wire layouts independently of the production codec.
std::uint64_t hash(std::uint64_t h,const auto& object) {
    for(auto byte:std::as_bytes(std::span(&object,1))) h=(h^unsigned(byte))*1099511628211ull;
    return h;
}
struct OldHeader {
    char magic[8]{'A','D','G','H','0','0','0','3'};
    std::uint64_t geometry{};
    std::uint32_t circuit{},count{};
    LapTimes lap{};
};
void legacyWheels(const Pose& p) {
    for(const auto& b:p.brakes) CHECK(!b.measured() && !b.reduction() && !b.frictionNm());
    for(const auto& w:p.wheels) CHECK(w.tireC==22 && w.brakeC==22 && !w.deflation && !w.pickup);
    const auto& wheel=p.wheels.front();
    CHECK(wheel.load==16368 && wheel.slip==1 && wheel.surface==Surface::runoff);
}
// Independently build the flag words. A matching checksum is not enough
// to accept a partial marker, an inconsistent ABS state or a newer field
// in a legacy header.
void brakeFlags(const fs::path& folder,const Track& track,OldHeader header,
                std::span<const std::array<float,42>> original) {
    CHECK(fs::create_directory(folder));
    auto file=folder/"mount-panorama.ghost";
    auto read=[&](auto& keys) {
        auto sum=hash(14695981039346656037ull,header);
        for(auto& key:keys) sum=hash(sum,key);
        auto bytes=std::as_bytes(std::span(keys));
        std::ofstream out(file,std::ios::binary);
        out.write(reinterpret_cast<const char*>(&header),sizeof(header));
        out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
        out.write(reinterpret_cast<const char*>(&sum),sizeof(sum));
        out.close();
        CHECK(out.good());
        TimeTrial trial(track,true,folder);
        trial.start(track.length()-.125f);
        trial.advance(.125f,{},{});
        return trial.read();
    };
    constexpr unsigned tag=1u<<23;
    constexpr unsigned pads=tag|1|(26u<<1)|(1u<<6)|(45u<<11)|(47u<<17);
    constexpr unsigned valves=tag|7|(12u<<3)|(31u<<18);
    std::vector<std::array<float,42>> old(original.begin(),original.end());
    old.front()[37]=pads;
    CHECK(!read(old).hasGhost);
    header.magic[7]='4';
    std::vector<std::array<float,54>> next;
    for(auto& k:original) {
        auto& key=next.emplace_back();
        std::ranges::copy(k,key.begin());
        key[37]=pads;
        key[53]=valves;
    }
    CHECK(!read(next).hasGhost);
    header.magic[7]='5';
    std::vector<std::array<float,58>> keys;
    for(auto& k:next) {
        auto& key=keys.emplace_back();
        std::ranges::copy(k,key.begin());
        std::fill(key.begin()+54,key.end(),std::bit_cast<float>(66u|(44u<<10)));
    }
    auto current=read(keys);
    CHECK(current.hasGhost && current.ghost.torqueCut && current.ghost.tractionActive);
    CHECK(current.ghost.absActive && current.ghost.stabilityActive);
    auto& brakes=current.ghost.brakes;
    CHECK(brakes[0].frictionNm()==2600 && brakes[1].frictionNm()==100);
    CHECK(brakes[2].frictionNm()==4500 && brakes[3].frictionNm()==4700);
    CHECK(std::abs(brakes[0].reduction()-12.f/31)<.002f && !brakes[1].release);
    CHECK(!brakes[2].release && brakes[3].reduction()==1);
    for(float bad:{0.f,2.f,float(tag-1),float(tag*2),NAN}) {
        keys.front()[37]=bad;
        CHECK(!read(keys).hasGhost);
    }
    keys.front()[37]=pads;
    for(float bad:{1.f,float(tag+4),float(valves-4),float(tag*2),INFINITY}) {
        keys.front()[53]=bad;
        CHECK(!read(keys).hasGhost);
    }
    for(auto& key:keys) {key[37]=1;key[53]=5;}
    auto legacy=read(keys);
    CHECK(legacy.hasGhost && legacy.ghost.torqueCut && legacy.ghost.absActive);
    legacyWheels(legacy.ghost);
}
void rejectReservedBits(const fs::path& folder,const Track& track,const OldHeader& header,auto& keys,Car car) {
    // Even with a matching checksum, contact bit 21 is illegal before format 5.
    auto original=keys.front()[38];
    keys.front()[38]+=float(1u<<21);
    unsigned format=unsigned(header.magic[7]-'0');
    RecordKey owner{1,car,track.id()};
    auto checksum=hash(hash(hash(header.geometry,owner.driver),car),header.lap);
    auto fileHash=hash(14695981039346656037ull,header);
    for(const auto& k:keys) {
        checksum=hash(checksum,k);
        fileHash=hash(fileHash,k);
    }
    auto dir=folder/"invalid";
    RecordBook store(dir);
    auto data=std::as_bytes(std::span(keys));
    LapResult lap{header.lap,200,43};
    CHECK(store.save(owner,std::span(&lap,1),{header.lap.lap,header.geometry,checksum,data,format})==lapReward());
    auto view=TimeTrial(track,true,dir,1,car).read();
    CHECK(view.storage==RecordStatus::failed && !view.best);
    {
        std::ofstream file(dir/(car==Car::bruma?"mount-panorama.ghost":"mount-panorama.3.0.ghost"),std::ios::binary);
        file.write(reinterpret_cast<const char*>(&header),sizeof(header));
        file.write(reinterpret_cast<const char*>(data.data()),data.size());
        file.write(reinterpret_cast<const char*>(&fileHash),sizeof(fileHash));
        CHECK(file.good());
    }
    CHECK(!TimeTrial(track,true,dir,0,car).read().best);
    keys.front()[38]=original;
}
void previousRecording(const fs::path& folder,const Track& track,OldHeader header,
                       std::span<const std::array<float,42>> original) {
    CHECK(fs::create_directory(folder));
    RecordKey key{1,Car::arco,track.id(),Weather::rain,{true,true,false,true}};
    header.magic[7]='4';
    auto fileHash=hash(14695981039346656037ull,header);
    auto category=unsigned(key.weather)*2+1;
    auto checksum=hash(hash(hash(hash(header.geometry,key.driver),key.car),category),header.lap);
    std::vector<std::array<float,54>> keys;
    for(const auto& old:original) {
        auto& k=keys.emplace_back();
        std::ranges::copy(old,k.begin());
        k[32]=14700; k[33]=1;
        k[42]=.75f; k[43]=-120; k[44]=.125f; k[48]=.25f; k[51]=.5f; k[53]=5;
        fileHash=hash(fileHash,k);
        checksum=hash(checksum,k);
    }
    auto bytes=std::as_bytes(std::span(keys));
    {
        std::ofstream file(folder/"mount-panorama.3.1.assisted.ghost",std::ios::binary);
        file.write(reinterpret_cast<const char*>(&header),sizeof(header));
        file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
        file.write(reinterpret_cast<const char*>(&fileHash),sizeof(fileHash));
        CHECK(file.good());
    }
    LapResult lap{header.lap,210,31};
    RaceFinish win{77,1,3,2,501,true};
    std::int64_t date{};
    {
        RecordBook db(folder);
        db.choose(key);
        CHECK(db.awardRace(key,win)==raceReward(win));
        date=db.recentAwards(1).front().date;
        CHECK(db.save(key,std::span(&lap,1),{header.lap.lap,header.geometry,checksum,bytes,4})==lapReward());
    }
    // Reproduce the old format constraint and the absence of race details.
    sqlite3* raw{};
    CHECK(sqlite3_open((folder/"Autodromo.sqlite3").c_str(),&raw)==SQLITE_OK);
    CHECK(sqlite3_exec(raw,R"SQL(
        DROP TABLE race_results;
        ALTER TABLE ghosts RENAME TO source;
        CREATE TABLE ghosts(driver INTEGER,car INTEGER,circuit INTEGER,weather INTEGER,assisted INTEGER,
            lap INTEGER UNIQUE REFERENCES laps(id),geometry INTEGER,checksum INTEGER,tape BLOB,
            format INTEGER CHECK(format IN (3,4)),PRIMARY KEY(driver,car,circuit,weather,assisted));
        INSERT INTO ghosts SELECT * FROM source;
        DROP TABLE source;
        PRAGMA user_version=4;
    )SQL",nullptr,nullptr,nullptr)==SQLITE_OK);
    CHECK(sqlite3_close(raw)==SQLITE_OK);
    RecordBook db(folder);
    CHECK(db.read(key,[&](const LapTimes&,TapeView tape) {
        return tape.format==4 && tape.checksum==checksum && std::ranges::equal(tape.keys,bytes);
    }));
    for(auto driver:{0,1}) {
        TimeTrial restored(track,true,folder,driver,key.car,key.weather,key.aids);
        restored.start(track.length()-.125f);
        restored.advance(.125f,{},{});
        auto view=restored.read();
        auto& p=view.ghost;
        CHECK(view.hasGhost && !view.rewardLap && view.reference==header.lap.lap);
        CHECK(p.battery==.75f && p.powerKW==-120 && p.gear==1 && p.rpm==14700);
        CHECK(p.damage.front==.125f && p.damage.drive==.25f && p.damage.tires[2]==.5f);
        CHECK(p.tractionActive && !p.stabilityActive && p.absActive);
        legacyWheels(p);
    }
    rejectReservedBits(folder,track,header,keys,key.car);
    CHECK(db.awardRace(key,win)==Reward{});
    auto awards=db.recentAwards(1);
    CHECK(awards.size()==2 && awards[0].details && awards[0].seconds==header.lap.lap);
    CHECK(awards[0].car==key.car && awards[0].weather==key.weather && awards[0].circuit==key.circuit);
    CHECK(awards[1].position==1 && !awards[1].details && awards[1].seconds==0);
    CHECK(awards[1].date==date && awards[1].reward==raceReward(win));
}
void migration(const fs::path& folder,const Track& track) {
    CHECK(fs::create_directory(folder));
    std::uint64_t road=std::uint64_t(track.id());
    for(const auto& s:track.stations())
        road=hash(road,std::array{s.point.x,s.point.y,s.height,s.width,s.bank});
    auto split=track.sectors();
    road=hash(road,split);
    for(auto corner:track.turns()) road=hash(road,corner.apex);
    RecordKey key{7,Car::filo,track.id()};
    auto length=track.length();
    LapTimes times{length/60.,{split[0]/60.,(split[1]-split[0])/60.,(length-split[1])/60.}};
    times.corners.fill(2.);
    std::vector<std::array<float,42>> keys;
    for(unsigned i=0;;++i) {
        auto distance=std::min(i*.5f,length);
        auto station=track.at(distance);
        auto& k=keys.emplace_back();
        k[0]=distance/60.f;
        k[1]=k[2]=distance;
        k[3]=station.point.x; k[4]=station.height; k[5]=station.point.y;
        k[9]=60; k[32]=6000; k[33]=4;
        k[38]=float((1023u<<11)|(255u<<3)|unsigned(Surface::runoff));
        if(distance==length) break;
    }
    OldHeader header;
    header.geometry=road;
    header.circuit=unsigned(key.circuit);
    header.count=unsigned(keys.size());
    header.lap=times;
    previousRecording(folder/"previous",track,header,keys);
    brakeFlags(folder/"flags",track,header,keys);
    rejectReservedBits(folder,track,header,keys,Car::bruma);
    auto fileHash=hash(14695981039346656037ull,header);
    auto dbHash=hash(hash(hash(road,key.driver),key.car),times);
    for(const auto& k:keys) {
        fileHash=hash(fileHash,k);
        dbHash=hash(dbHash,k);
    }
    auto bytes=std::as_bytes(std::span(keys));
    auto legacy=folder/"mount-panorama.ghost";
    {
        std::ofstream file(legacy,std::ios::binary);
        file.write(reinterpret_cast<const char*>(&header),sizeof(header));
        file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
        file.write(reinterpret_cast<const char*>(&fileHash),sizeof(fileHash));
        CHECK(file.good());
    }
    sqlite3* raw{};
    CHECK(sqlite3_open((folder/"Autodromo.sqlite3").c_str(),&raw)==SQLITE_OK);
    auto sql=[&](const char* text) {CHECK(sqlite3_exec(raw,text,nullptr,nullptr,nullptr)==SQLITE_OK);};
    sql(R"SQL(
        PRAGMA foreign_keys=OFF;
        CREATE TABLE drivers(id INTEGER PRIMARY KEY,name TEXT,folded TEXT UNIQUE,
                             car INTEGER CHECK(car BETWEEN 0 AND 2),circuit INTEGER);
        CREATE TABLE selection(id INTEGER PRIMARY KEY,driver INTEGER REFERENCES drivers(id));
        CREATE TABLE laps(id INTEGER PRIMARY KEY,driver INTEGER REFERENCES drivers(id),car INTEGER,circuit INTEGER,
                          elapsed REAL,s1 REAL,s2 REAL,s3 REAL,corners BLOB,finished INTEGER,legacy INTEGER);
        CREATE TABLE ghosts(driver INTEGER,car INTEGER,circuit INTEGER,lap INTEGER UNIQUE REFERENCES laps(id),
                            geometry INTEGER,checksum INTEGER,tape BLOB,PRIMARY KEY(driver,car,circuit));
        INSERT INTO drivers VALUES(1,'Pablo','pablo',1,1),(7,'Inés','inés',2,1);
        INSERT INTO selection VALUES(1,99);
        PRAGMA user_version=2;
    )SQL");
    sqlite3_stmt* stmt{};
    auto query=[&](const char* text) {CHECK(sqlite3_prepare_v2(raw,text,-1,&stmt,nullptr)==SQLITE_OK);};
    query("INSERT INTO laps VALUES(19,7,2,1,?,?,?,?,?,100,0)");
    CHECK(sqlite3_bind_double(stmt,1,times.lap)==SQLITE_OK);
    for(int i=0;i<3;++i) CHECK(sqlite3_bind_double(stmt,i+2,times.sectors[i])==SQLITE_OK);
    CHECK(sqlite3_bind_blob(stmt,5,times.corners.data(),sizeof(times.corners),SQLITE_STATIC)==SQLITE_OK);
    CHECK(sqlite3_step(stmt)==SQLITE_DONE && sqlite3_finalize(stmt)==SQLITE_OK);
    query("INSERT INTO ghosts VALUES(7,2,1,19,?,?,?)");
    CHECK(sqlite3_bind_int64(stmt,1,std::bit_cast<std::int64_t>(road))==SQLITE_OK);
    CHECK(sqlite3_bind_int64(stmt,2,std::bit_cast<std::int64_t>(dbHash))==SQLITE_OK);
    CHECK(sqlite3_bind_blob64(stmt,3,bytes.data(),bytes.size(),SQLITE_STATIC)==SQLITE_OK);
    CHECK(sqlite3_step(stmt)==SQLITE_DONE && sqlite3_finalize(stmt)==SQLITE_OK);
    // This database has a dangling selection. A failed migration must roll
    // back the schema, old recordings and version together.
    expectFailure([&] {RecordBook attempt(folder);});
    query("PRAGMA user_version");
    CHECK(sqlite3_step(stmt)==SQLITE_ROW && sqlite3_column_int(stmt,0)==2);
    CHECK(sqlite3_finalize(stmt)==SQLITE_OK);
    sql("UPDATE selection SET driver=7");
    CHECK(sqlite3_close(raw)==SQLITE_OK);

    RecordBook db(folder);
    auto active=db.active();
    CHECK(active.id==7 && active.name=="Inés" && active.car==key.car && active.circuit==key.circuit);
    CHECK(active.weather==Weather::dry && active.aids==DrivingAids{} && active.career==Career{});
    auto previous=db.history(key);
    CHECK(db.drivers().size()==2 && previous.laps.front().date==100);
    CHECK(db.save(key,previous.laps)==Reward{} && db.history(key).total==1);
    key.aids.line=true;
    CHECK(db.read(key,[&](auto recorded,TapeView tape) {
        return recorded.lap==times.lap && tape.format==3 && tape.checksum==dbHash &&
               std::ranges::equal(tape.keys,bytes);
    }));
    TimeTrial restored(track,true,folder,key.driver,key.car,key.weather,key.aids);
    restored.start(length-.125f);
    restored.advance(.125f,{},{});
    auto ghost=restored.read();
    CHECK(ghost.hasGhost && ghost.reference==times.lap && ghost.ghost.gear==4);
    CHECK(ghost.ghost.battery==1 && ghost.ghost.damage==Damage{} && !ghost.rewardLap);
    legacyWheels(ghost.ghost);
    TimeTrial::importLegacy(track,folder,db);
    TimeTrial::importLegacy(track,folder,db);
    auto imported=db.history({1,Car::bruma,key.circuit});
    CHECK(imported.total==1 && imported.best==times.lap && !imported.laps[0].event);
    CHECK(db.save(key,imported.laps)==Reward{} && db.history(key).total==1);
    CHECK(TimeTrial(track,true,folder,1).read().best==times.lap && db.career(1)==Career{});
    CHECK(db.career(7)==Career{} && db.recentAwards(1).empty() && db.recentAwards(7).empty());

    for(unsigned mask=0;mask<16;++mask) {
        DrivingAids aids{bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8)};
        RecordKey saved{7,Car::arco,Circuit::spa,Weather(mask%3),aids};
        db.choose(saved);
        auto profile=RecordBook(folder).active();
        CHECK(profile.id==7 && profile.car==saved.car && profile.circuit==saved.circuit);
        CHECK(profile.aids==aids && profile.weather==saved.weather && profile.career==Career{});
        CHECK(db.drivers().back().laps==0);
        auto old=key;
        old.aids=aids;
        db.choose(old);
        bool manual=mask<2;
        CHECK(db.history(old).total==manual && db.drivers().back().laps==manual);
        CHECK(db.read(old,[](const LapTimes&,TapeView) {return true;})==manual);
    }
    expectFailure([&] {db.choose({1,Car::arco,Circuit::spa,Weather(9)});});
    CHECK(db.active().id==7 && db.history(key).total==1);
}

void ledgerUpgrade(const fs::path& folder) {
    RecordKey key{1,Car::arco,Circuit::spa,Weather::storm,{false,true,false,true}};
    RaceFinish win{508,1,1,2,230};
    auto lap=crossing(245,100,71);
    Career old{980,48,1,1,2,1};
    {
        RecordBook db(folder);
        db.choose(key);
        CHECK(db.awardRace(key,win)==raceReward(win));
        CHECK(db.awardRace(key,{5,6,1,0,238}).credits==100);
        CHECK(db.save(key,std::span(&lap,1))==lapReward());
        CHECK(db.career(1)==old);
    }
    // Restore the exact v3 ledger shape, which had no order or race dates.
    sqlite3* raw{};
    CHECK(sqlite3_open((folder/"Autodromo.sqlite3").c_str(),&raw)==SQLITE_OK);
    CHECK(sqlite3_exec(raw,R"SQL(
        DROP TABLE race_results;
        DROP VIEW career;
        DROP INDEX by_driver;
        ALTER TABLE awards RENAME TO source;
        CREATE TABLE awards(event INTEGER PRIMARY KEY CHECK(event<>0),
            driver INTEGER NOT NULL REFERENCES drivers(id),lap INTEGER UNIQUE REFERENCES laps(id),
            position INTEGER NOT NULL CHECK(position BETWEEN 0 AND 6),
            credits INTEGER NOT NULL CHECK(credits>0),reputation INTEGER NOT NULL CHECK(reputation>0),
            CHECK((position=0)=(lap IS NOT NULL)));
        INSERT INTO awards SELECT event,driver,lap,position,credits,reputation FROM source;
        DROP TABLE source;
        CREATE INDEX by_driver ON awards(driver);
        CREATE VIEW career AS SELECT driver,sum(credits) AS credits,sum(reputation) AS reputation,
            sum(position=1) AS wins,sum(position BETWEEN 1 AND 3) AS podiums,
            sum(position>0) AS races,count(lap) AS laps FROM awards GROUP BY driver;
        PRAGMA user_version=3;
    )SQL",nullptr,nullptr,nullptr)==SQLITE_OK);
    CHECK(sqlite3_close(raw)==SQLITE_OK);
    std::latch ready(2);
    auto open=[&]{ready.arrive_and_wait(); return RecordBook(folder).active();};
    auto parallel=std::async(std::launch::async,open);
    for(const auto& profile:{open(),parallel.get()}) {
        CHECK(profile.id==key.driver && profile.car==key.car && profile.circuit==key.circuit);
        CHECK(profile.aids==key.aids && profile.weather==key.weather && profile.career==old);
    }
    RecordBook db(folder);
    CHECK(db.awardRace(key,win)==Reward{} && db.save(key,std::span(&lap,1))==Reward{});
    CHECK(db.history(key).total==1 && db.history(key).laps.front().event==lap.event);
    CHECK(db.recentAwards(1).empty() && db.career(1)==old);
    auto next=crossing(244,101,2);
    auto receipt=db.saveWithReceipt(key,std::span(&next,1));
    CHECK(receipt.reward==lapReward() && receipt.reputationAfter==50);
    const auto rows=RecordBook(folder).recentAwards(1);
    CHECK(rows.size()==1 && rows[0].reputationAfter==50 && rows[0].date==101);
    CHECK(rows[0].promotion && rows[0].promotion==std::string_view("Club"));
    CHECK((db.career(1)==Career{1020,50,1,1,2,2}));
}
}

int main(int argc,char** argv) {
    CHECK(argc==2);
    auto root=fs::temp_directory_path()/("AutodromoCareer-"+std::to_string(getpid()));
    CHECK(fs::create_directory(root));
    standings();
    classified(root/"race");
    recent(root/"recent");
    gameplay(root/"live");
    retryClassification(root/"retry");
    promotion(root/"promotion");
    migration(root/"upgrade",Track(Circuit::panorama,argv[1]));
    ledgerUpgrade(root/"ledger");
    fs::remove_all(root);
    std::puts("Career tiers, reward history, promotions, concurrent retries, migrations and legacy ghosts passed");
}
