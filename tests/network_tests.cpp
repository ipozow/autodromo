#include "Check.hpp"
#include "online/Client.hpp"
#include "sim/LapRun.hpp"
#include <algorithm>
#include <string_view>
#include <thread>

using namespace autodromo;
using namespace autodromo::online;
using namespace std::chrono_literals;
namespace fs=std::filesystem;

namespace {
template<class Test> void until(Test predicate) {
    auto deadline=std::chrono::steady_clock::now()+8s;
    while(!predicate()) {
        CHECK(std::chrono::steady_clock::now()<deadline);
        std::this_thread::sleep_for(8ms);
    }
}
Live check(DuelClient& client) {
    auto view=client.read();
    if(!view.error.empty()) std::fprintf(stderr,"%s\n",view.error.c_str());
    CHECK(view.error.empty());
    return view;
}

// Only the displayed state and the circuit are available here. Exercise
// the same interpolation, input transport and timing as a human driver.
Command pilot(const Track& road,const Live& frame) {
    const auto& d=frame.race.drivers[frame.seat];
    if(d.complete()) return {};
    const Pose& p=d.pose;
    float u=std::max(0.f,p.speed);
    float target=43.f;
    for(int i=0;i<=120;i+=4) {
        float k=std::max(.0001f,std::abs(road.at(d.metres+i).curvature));
        target=std::min(target,std::sqrt(5.1f/k+8.f*std::max(0,i-18)));
    }
    target*=frame.seat?.87f:.96f;
    float line=frame.seat?1.6f:-1.6f;
    auto aim=road.at(d.metres+7.f+u*.75f).at(line)-p.position;
    float k=2*simd_dot(aim,rightOf(direction(p.heading)))/std::max(1.f,simd_length_squared(aim));
    float angle=std::atan((Vehicle::front+Vehicle::rear)*k)+.1f*(k*u-p.yawRate);
    float steer=std::clamp(angle/Vehicle::steeringLock(p,angle),-1.f,1.f);
    return {{saturate((target-u)*.5f),saturate((u-target)*.4f),steer}};
}

void classified(const Track& road,const Account& first,const Account& second,bool shared) {
    DuelClient a(first);
    until([&]{return check(a).joined;});
    DuelClient b(second);
    until([&]{return check(a).opponent==second.name && check(b).opponent==first.name;});
    auto limit=std::chrono::steady_clock::now()+125s;
    Live left,right;
    float peak=0;
    for(;;) {
        unsigned previous=left.race.tick,opponent=right.race.tick;
        left=check(a);
        right=check(b);
        peak=std::max({peak,left.pingMs,right.pingMs});
        CHECK(left.race.tick>=previous && right.race.tick>=opponent);
        if(left.race.complete && right.race.complete) break;
        CHECK(std::chrono::steady_clock::now()<limit);
        if(!left.race.complete) a.send(pilot(road,left));
        if(!right.race.complete) b.send(pilot(road,right));
        std::this_thread::sleep_for(10ms);
    }
    std::fprintf(stderr,"Peak observed round trip %.2f ms\n",peak);
    CHECK(left.seat==0 && right.seat==1);
    CHECK(left.eligible && right.eligible && left.race.winner==0 && right.race.winner==0);
    CHECK(left.change==16 && right.change==-16);
    CHECK(left.race.tick==right.race.tick);
    for(const auto& live:{left,right}) {
        const auto& d=live.race.drivers[live.seat];
        const auto with=request(live.seat?second:first,{}).get().board;
        std::fprintf(stderr,"Driver %u, %.3f s, penalty %.1f, %.1f m, Elo %u (%+d), sport %u (%+d)\n",
                     live.seat,d.finish,d.penalty,d.metres,with.skill,live.change,with.rating,d.conduct);
        CHECK(!d.forfeit && !d.retired && d.finish>0 && d.finish==left.race.drivers[live.seat].finish);
        CHECK(d.penalty==0 && d.conduct==4 && with.rating==79 && with.rating==live.rating);
        CHECK(with.starts==1 && with.rated==1 && with.wins==1-live.seat);
        // The other pairs finish independently. At this instant each
        // completed duel contributes one winner and one runner-up.
        CHECK(with.competitors>=2 && with.competitors<=16 && !(with.competitors%2));
        if(!shared) CHECK(with.competitors==2);
        CHECK(with.skillRank==1+live.seat*(with.competitors/2));
        CHECK(with.skill==live.skill && int(with.skill)==1200+live.change);
        CHECK(with.league.size()==with.competitors);
        unsigned mine=0;
        for(const auto& entry:with.league) if(entry.mine) {
            CHECK(entry.place==with.skillRank && entry.skill==with.skill && entry.rating==with.rating);
            ++mine;
        }
        CHECK(mine==1);
    }
}
}
int main(int argc,char** argv) {
    bool shared=argc==5 && std::string_view(argv[4])=="--shared";
    bool finishTest=shared || (argc==5 && std::string_view(argv[4])=="--finish");
    CHECK(argc==4 || finishTest);
    CHECK(!finishTest || std::string_view(argv[3]).starts_with("http://127.0.0.1:"));
    CHECK(validOrigin(argv[3]));
    CHECK(validOrigin("https://race.example"));
    CHECK(!validOrigin("https://name@race.example"));
    CHECK(!validOrigin("http://example.org"));
    CHECK(!validOrigin("https://race.example/join"));
    CHECK(!validOrigin("http://127.0.0.1:99999"));
    auto folder=fs::path(argv[2])/"pilots";
    fs::create_directory(folder);
    RecordBook db(folder);
    auto a=db.active(),b=db.create("M. Díaz");
    Account first{argv[3],folder,argv[1],{a.id,Car::cala,Circuit::bahia},a.name};
    Account second{argv[3],folder,argv[1],{b.id,Car::cala,Circuit::bahia},b.name};
    Track road;
    if(finishTest) {
        classified(road,first,second,shared);
        return 0;
    }
    {
        LapRun drive(road,-43,true,folder,Car::cala,b.id);
        drive.seek(2,1.);
        drive.trial.flush();
    }
    auto sent=request(second,{.action=Action::publish}).get();
    CHECK(sent.board.total==1 && sent.board.rank==1 && sent.board.items[0].name==b.name);
    auto board=request(first,{.weekly=true}).get().board;
    CHECK(board.total==1 && !board.rank && board.rating==75);
    CHECK(!board.competitors && !board.rated && !board.skillRank && board.skill==1200);
    auto guest=request(first,{.action=Action::challenge,.rival=board.items[0]}).get().guest;
    CHECK(guest && guest->name==b.name && !db.history(first.key).total);
    auto saved=request(first,{.action=Action::cached}).get().guest;
    CHECK(saved && saved->name==b.name && saved->file==guest->file);
    DuelClient local(first);
    until([&]{return check(local).joined;});
    CHECK(check(local).opponent.empty());
    {
        DuelClient remote(second);
        until([&]{return check(local).opponent==b.name && check(remote).opponent==a.name;});
        CHECK(check(remote).countdown>0);
        Command pedal{},key{};
        pedal.controls.throttle=1;
        key.keys.throttle=true;
        unsigned last=0;
        until([&]{
            remote.send(pedal);
            local.send(key);
            auto view=check(local);
            CHECK(view.race.tick>=last);
            last=view.race.tick;
            return view.race.tick>FixedClock::hz;
        });
        auto s=check(local);
        CHECK(!s.race.complete && s.seat!=check(remote).seat);
        CHECK(s.race.drivers[0].metres>-17 && s.race.drivers[1].metres>-17);
        std::printf("Live duel, tick %u, %.2f / %.2f m, last reply %.2f ms\n",
                    s.race.tick,s.race.drivers[0].metres,s.race.drivers[1].metres,s.pingMs);
    }
    until([&]{return check(local).race.complete;});
    auto finish=check(local);
    CHECK(finish.race.winner==int(finish.seat));
    CHECK(finish.race.drivers[1-finish.seat].forfeit);
    auto stats=request(first,{}).get().board,other=request(second,{}).get().board;
    CHECK(stats.wins==1 && stats.starts==1 && stats.rating==75 && other.rating==65);
    CHECK(!db.history(first.key).total);
    // The invitation carries no credentials or session handle. A guest
    // can inspect a different circuit and car before joining it.
    first.key={a.id,Car::arco,Circuit::spa,Weather::storm,{false,true,true,true}};
    DuelClient host(first,{Match::host,{}});
    until([&]{return check(host).joined;});
    auto code=check(host).invitation;
    CHECK(Access::valid(code));
    auto card=request(second,{.action=Action::invitation,.invitation=code}).get();
    CHECK(card.meeting && *card.meeting==Category::from(first.key));
    CHECK(request(second,{}).get().board.openings.empty());
    {
        second.key=first.key;
        second.key.driver=b.id;
        DuelClient visitor(second,{Match::visit,code});
        until([&]{return check(visitor).joined && check(host).opponent==b.name;});
        CHECK(check(visitor).opponent==a.name && check(visitor).invitation==code);
    }
    until([&]{return check(host).race.complete;});
    CHECK(check(host).change==0 && !check(host).eligible);
    auto after=request(second,{}).get().board;
    CHECK(after.rating==other.rating && after.starts==other.starts && after.skill==other.skill);
    CHECK(request(first,{}).get().board.wins==stats.wins);
}
