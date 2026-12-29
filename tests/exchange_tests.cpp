#include "Check.hpp"
#include "sim/LapRun.hpp"
#include "sim/RunInputs.hpp"
#include <cstring>
#include <fstream>
#include <unistd.h>

using namespace autodromo;
namespace fs=std::filesystem;

namespace {
void compression() {
    RecordKey key{1,Car::cala,Circuit::bahia,Weather::rain,{true,true,false,true}};
    RunInputs run(key,Transmission::clutch);
    Controls c{.throttle=.6f,.brake=.12f,.steer=-.98f,.reverse=true,.handbrake=true,.centering=.02f,
               .shift=-1,.clutch=.97f,.rack=true,.slot=6};
    for(int i=0;i<65537;++i) run.append(c);
    auto first=run.snapshot();
    auto sealed=first->bytes();
    CHECK(sealed.size()==36+24*2); // a 16-bit repeat must split here
    run.recover();
    run.append(c);
    run.append(c);
    auto proof=run.snapshot()->bytes();
    CHECK(first->bytes()==sealed && proof.size()==36+4*24);
    unsigned count=0;
    auto begin=[&](DrivingAids aids,Transmission box){CHECK(aids==key.aids && box==Transmission::clutch);};
    auto step=[&](Controls f,bool reset,bool final) {
        CHECK(f.throttle==c.throttle && f.brake==c.brake && f.steer==c.steer);
        CHECK(f.reverse && f.handbrake && f.rack && f.clutch==c.clutch && f.centering==c.centering);
        CHECK(f.slot==c.slot && f.shift==c.shift && !f.pitAssist);
        ++count;
        CHECK(reset==(count==65538) && final==(count==65539));
        return true;
    };
    CHECK(RunInputs::replay(proof,key,begin,step));
    CHECK(count==65539);
    for(auto n:{0u,24u,48u,72u}) {
        auto invalid=proof;
        std::memset(invalid.data()+36+n+22,0,2);
        CHECK(!RunInputs::replay(invalid,key,begin,step));
    }
    run.append({.pitAssist=true});
    CHECK(!run.snapshot() && first->bytes()==sealed);
    RunInputs limited(key,Transmission::automatic);
    for(unsigned i=0;i<RunInputs::limit;++i) limited.append({});
    CHECK(limited.snapshot());
    limited.append({});
    CHECK(!limited.snapshot());
}
void retention(const fs::path& folder) {
    RecordBook db(folder);
    auto driver=db.create("Azul");
    RecordKey key{driver.id,Car::bruma,Circuit::bahia,Weather::dry};
    auto now=std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::system_clock::now().time_since_epoch()).count();
    auto entry=[&](int elapsed,bool old,bool tracked) {
        LapResult result{{double(elapsed),{20.,20.,elapsed-40.}},now-(old?7*86400:0),newFinishId()};
        result.times.corners.fill(4.);
        if(tracked) {
            RunInputs inputs(key,Transmission::automatic);
            inputs.append({.throttle=elapsed/100.f});
            result.inputs=inputs.snapshot();
        }
        auto before=db.career(driver.id);
        db.save(key,std::span(&result,1));
        db.save(key,std::span(&result,1));
        CHECK(db.career(driver.id).credits==before.credits+lapReward().credits);
        return result.inputs;
    };
    entry(55,true,false);
    CHECK(db.history(key).best==55 && db.submission(key,false).empty());
    auto old=entry(65,true,true);
    CHECK(db.submission(key,false)==old->bytes() && db.submission(key,true).empty());
    auto recent=entry(74,false,true);
    entry(77,false,true);
    entry(68,true,true);
    CHECK(db.history(key).thisWeek==74 && db.history(key).publishable==65);
    CHECK(db.submission(key,true)==recent->bytes() && db.submission(key,false)==old->bytes());
    auto faster=entry(60,false,true);
    CHECK(db.history(key).best==55 && db.history(key).publishable==60);
    CHECK(db.submission(key,false)==faster->bytes() && db.submission(key,true)==faster->bytes());
}
void continued(const fs::path& folder) {
    RecordBook db(folder);
    auto driver=db.create("Verde");
    Track road;
    SessionConfig config;
    config.aids={true,true,false,true};
    RecordKey key{driver.id,Car::bruma,road.id(),Weather::dry,config.aids};
    LapRun live(road,-43,true,folder,key.car,driver.id,config);
    for(unsigned i=0;i<36;++i) live.step({.brake=.5f});
    live.recover();
    live.seek(1,5.);
    live.recover();
    live.seek(3,0.);
    live.trial.flush();
    CHECK(db.history(key).total==1);
    auto tape=db.submission(key,false);
    CHECK(!tape.empty());
    key.aids={false,false,true,false}; // category depends on interventions, not a particular combination
    auto replay=TimeTrial::verify(road,key,tape);
    CHECK(!replay.empty() && replay==TimeTrial::share(road,db,key));
    auto wrong=tape;
    wrong.insert(wrong.end(),tape.end()-24,tape.end());
    std::uint32_t ticks;
    std::memcpy(&ticks,wrong.data()+32,4);
    std::uint16_t repeat;
    std::memcpy(&repeat,wrong.data()+wrong.size()-2,2);
    ticks+=repeat;
    std::memcpy(wrong.data()+32,&ticks,4);
    CHECK(TimeTrial::verify(road,key,wrong).empty());
    live.seek(4,0.);
    live.trial.flush();
    CHECK(db.history(key).total==2);
    CHECK(TimeTrial::verify(road,key,db.submission(key,false))==TimeTrial::share(road,db,key));
}
void roundTrip(const Track& track,const fs::path& folder,Car car,Weather weather,const char* fixture=nullptr) {
    RecordBook db(folder);
    auto owner=db.active();
    SessionConfig s;
    s.weather=weather;
    auto id=owner.id;
    RecordKey key{id,car,track.id(),weather};
    double pb;
    {
        LapRun lap(track,-43,true,folder,car,id,s);
        lap.seek(2,1.);
        lap.trial.flush();
        auto timing=lap.trial.read();
        CHECK(timing.storage==RecordStatus::saved && timing.best>0);
        pb=timing.best;
    }
    auto before=db.career(id);
    auto blob=TimeTrial::share(track,db,key);
    auto signals=db.submission(key,false);
    auto h=db.history(key);
    CHECK(h.online(false)==pb && h.online(true)==pb);
    CHECK(!signals.empty() && signals==db.submission(key,true));
    auto certified=TimeTrial::verify(track,key,signals);
    CHECK(certified==blob);
    CHECK(TimeTrial::verify(track,key,blob).empty());
    CHECK(TimeTrial::verify(track,key,{}).empty());
    CHECK(TimeTrial::verify(track,key,std::span(signals).first(signals.size()-1)).empty());
    for(auto offset:{0u,8u,12u,16u,20u,24u,28u,32u,36u,40u,44u,48u,52u,56u}) {
        auto fault=signals;
        std::memset(fault.data()+offset,255,4);
        CHECK(TimeTrial::verify(track,key,fault).empty());
    }
    auto changedControls=signals;
    for(std::size_t i=36;i<signals.size();i+=24)
        std::memset(changedControls.data()+i,0,3*sizeof(float));
    CHECK(TimeTrial::verify(track,key,changedControls).empty());
    std::printf("Verified from %zu bytes of controls. ",signals.size());
    std::printf("Shared %s / %s %.3f s / %zu bytes\n",track.name(),spec(car).title,pb,blob.size());
    CHECK(TimeTrial::inspect(blob,track,key)==pb);
    if(fixture) {
        std::ofstream stream(fixture,std::ios::binary);
        CHECK(stream.write(reinterpret_cast<const char*>(blob.data()),blob.size()));
        std::ofstream request(std::string(fixture)+".inputs",std::ios::binary);
        CHECK(request.write(reinterpret_cast<const char*>(signals.data()),signals.size()));
    }
    auto changed=key;
    changed.weather=weather==Weather::dry?Weather::storm:Weather::dry;
    CHECK(!TimeTrial::inspect(blob,track,changed));
    CHECK(TimeTrial::verify(track,changed,signals).empty());
    changed=key;
    changed.aids.abs=true;
    CHECK(!TimeTrial::inspect(blob,track,changed));
    CHECK(TimeTrial::verify(track,changed,signals).empty());
    changed=key;
    changed.car=cycleCar(car,1);
    CHECK(!TimeTrial::inspect(blob,track,changed));
    CHECK(TimeTrial::verify(track,changed,signals).empty());
    auto ghost=std::make_shared<SharedLap>();
    ghost->name="M. Díaz";
    ghost->file=blob;
    {
        LapRun guest(track,-43,true,{},car,0,s,ghost.get());
        guest.seek(1,3.);
        auto live=guest.trial.read();
        CHECK(!live.best && live.reference==pb && live.hasGhost);
        CHECK(std::string_view(live.rival.data())==ghost->name);
        CHECK(!guest.trial.read(GhostMode::previous).reference);
        CHECK(!guest.trial.read(GhostMode::hidden).hasGhost);
        guest.seek(2,0);
        auto review=guest.trial.review(GhostMode::best,true,1,1.,true);
        CHECK(review && review->clip.advice.compared && review->timing.hasGhost);
    }
    CHECK(db.history(key).total==1 && db.career(id).credits==before.credits);
    blob[blob.size()/2]^=std::byte{8};
    CHECK(!TimeTrial::inspect(blob,track,key));
    blob.pop_back();
    CHECK(!TimeTrial::inspect(blob,track,key));
    CHECK(!TimeTrial::inspect({},track,key));
}
}
int main(int argc,char** argv) {
    // Supply real save files to the offline telemetry report.
    // Never touch a pre-existing record book. Its test harness owns the new directory.
    if(argc==4 && std::string_view(argv[2])=="--records") {
        fs::path folder=argv[3];
        CHECK(fs::create_directory(folder));
        roundTrip(Track{},folder,Car::cala,Weather::dry);
        roundTrip(Track(Circuit::spa,argv[1]),folder,Car::filo,Weather::dry);
        roundTrip(Track(Circuit::panorama,argv[1]),folder,Car::arco,Weather::rain);
        roundTrip(Track{},folder,Car::bruma,Weather::storm);
        return 0;
    }
    CHECK(argc==2 || argc==3);
    auto folder=fs::temp_directory_path()/("autodromo-exchange-"+std::to_string(getpid()));
    CHECK(fs::create_directory(folder));
    roundTrip(Track{},folder,Car::cala,Weather::dry,argc==3?argv[2]:nullptr);
    if(argc==2) {
        roundTrip(Track(Circuit::spa,argv[1]),folder,Car::filo,Weather::dry);
        roundTrip(Track(Circuit::panorama,argv[1]),folder,Car::arco,Weather::rain);
        roundTrip(Track{},folder,Car::bruma,Weather::storm);
        compression();
        retention(folder);
        continued(folder);
    }
    fs::remove_all(folder);
}
