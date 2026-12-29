#include "Check.hpp"
#include "app/Drive.hpp"
#include "render/Device.hpp"
#include <thread>

using namespace autodromo;
using namespace std::chrono_literals;
namespace {
void submit(Drive& game,Controls pad={}) {
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    CHECK(!game.frame(nullptr,pad,0,0,0));
    CHECK(!game.change());
    auto& status=game.view().duel;
    if(!status.error.empty()) std::fprintf(stderr,"%s\n",status.error.c_str());
    CHECK(status.error.empty());
}
void tap(Drive& game,Key k) {
    game.key(k,true);
    game.key(k,false);
}
void selectLeague(Drive& game,unsigned row,int variant=0) {
    CHECK(game.garage());
    tap(game,Key::career);
    tap(game,Key::clutch);
    CHECK(game.garage()->hub.tab==HubTab::online);
    for(unsigned i=0;i<row;++i) tap(game,Key::down);
    CHECK(game.garage()->hub.row==row);
    if(variant) tap(game,variant>0?Key::right:Key::left);
    tap(game,Key::confirm);
}
template<class Predicate> void until(Predicate done) {
    auto start=Clock::now();
    while(!done()) {
        CHECK(Clock::now()<start+10s);
        std::this_thread::sleep_for(3ms);
    }
}
// The two windows draw sequentially on the same device. Under Metal
// validation an encode can block behind frames from a different process.
// Evaluate both cars at the same host time, not merely the same loop index.
struct Observation {
    float time;
    std::array<V2,2> position,velocity;
};
using TrackLog=std::vector<Observation>;
void observe(TrackLog& log,const Request& view,bool reverse) {
    CHECK(log.empty() || view.time>=log.back().time);
    if(!log.empty() && view.time==log.back().time) return;
    Observation tick{};
    tick.time=view.time;
    for(unsigned k=0;k<2;++k) {
        auto& pose=(k==unsigned(reverse))?view.pose:view.race.opponents[0];
        auto axis=direction(pose.heading);
        tick.position[k]=pose.position;
        tick.velocity[k]=axis*pose.speed+rightOf(axis)*pose.lateral;
    }
    log.push_back(tick);
}
V2 positionAt(const TrackLog& log,float time,unsigned car) {
    auto after=std::lower_bound(log.begin(),log.end(),time,[](auto& s,float t){return s.time<t;});
    CHECK(after!=log.end() && time>=log.front().time);
    if(after->time==time) return after->position[car];
    auto& a=*(after-1);
    auto& b=*after;
    float span=b.time-a.time,f=(time-a.time)/span,z=f*f*(3-2*f);
    return a.position[car]*(1-z)+b.position[car]*z+
           span*f*(1-f)*((1-f)*a.velocity[car]-f*b.velocity[car]);
}
void await(Drive& game) {
    until([&]{
        submit(game);
        return !game.garage()->hub.league.busy;
    });
}
}
int main(int argc,char** argv) {
    CHECK(argc==4);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    CHECK(gpu);
    Options opts;
    opts.resources=argv[1];
    opts.records=std::filesystem::path(argv[2])/"players";
    opts.server=argv[3];
    opts.serverExplicit=true;
    opts.view.muted=opts.offscreen=opts.startInGarage=opts.profiles=true;
    opts.view.car=Car::cala;
    opts.view.width=1024;
    opts.view.height=576;
    opts.circuit=Circuit::bahia;
    opts.samples=2;
    opts.startDistance=-2.f;
    RecordBook db(opts.records);
    auto one=db.active(),two=db.create("Río");
    opts.driver=one.id;
    opts.driverName=one.name;
    {
        Track track;
        LapRun session(track,-43,true,opts.records,opts.view.car,one.id);
        session.seek(2,1.);
        session.trial.flush();
    }
    Drive a(gpu.get(),opts);
    opts.driver=two.id;
    opts.driverName=two.name;
    Drive b(gpu.get(),opts);
    submit(a);
    submit(b);
    selectLeague(a,1); // publish
    await(a);
    CHECK(a.garage()->hub.league.board.rank==1);
    selectLeague(b,0); // fetch
    await(b);
    CHECK(b.garage()->hub.league.selected() && !b.garage()->hub.league.board.rank);
    auto click=[&](unsigned index) {
        auto& v=b.view();
        GarageLayout layout(*b.garage(),v.width,v.height);
        auto rect=layout.box(GarageAction::standing,index);
        CHECK(rect.w>0 && rect.h>0);
        b.press((rect.x+.5f*rect.w)*layout.scale/v.width,(rect.y+.5f*rect.h)*layout.scale/v.height);
    };
    click(0);
    CHECK(b.garage()->hub.row==2 && !b.garage()->hub.league.busy);
    tap(b,Key::confirm);
    await(b);
    CHECK(b.garage()->hub.league.guest==one.name);
    tap(b,Key::confirm);
    submit(b);
    CHECK(!b.garage() && b.view().trial.rival[0] && b.view().trial.reference>0);
    CHECK(b.view().trial.phase==TrialPhase::approach && !b.view().trial.hasGhost);
    until([&]{submit(b,{.throttle=1});return b.view().trial.hasGhost;});
    CHECK(b.view().trial.phase==TrialPhase::timed && !b.view().trial.best);
    tap(b,Key::garage);
    CHECK(b.garage() && b.garage()->hub.league.guest.empty());
    for(unsigned i=0;i<3;++i) tap(a,Key::down);
    CHECK(a.garage()->hub.row==4);
    tap(a,Key::confirm);
    until([&]{submit(a);return a.view().duel.joined;});
    selectLeague(b,6);
    await(b);
    CHECK(!b.garage()->hub.league.queue());
    click(0);
    CHECK(b.garage()->hub.league.queue() && !b.garage()->hub.league.busy);
    click(0);
    CHECK(!b.garage()->hub.league.queue());
    tap(b,Key::right);
    auto* opening=b.garage()->hub.league.queue();
    CHECK(opening && opening->waiting==1 && opening->compatible==1);
    CHECK(opening->category.car==Car::cala && opening->category.circuit==Circuit::bahia);
    tap(b,Key::confirm);
    CHECK(!a.garage() && !b.garage());
    CHECK(a.view().duel.active && b.view().duel.active);
    until([&]{
        submit(a);
        submit(b);
        return a.view().duel.rival==two.name && b.view().duel.rival==one.name;
    });
    CHECK(a.view().duel.opponentSkill==1200 && b.view().duel.skill==1200);
    CHECK(a.view().race.participants==2 && !a.view().race.onTrack(2));
    a.key(Key::up,true);
    unsigned frames=0;
    TrackLog first,second;
    observe(first,a.view(),false);
    observe(second,b.view(),true);
    auto start=Clock::now();
    until([&]{
        submit(a);
        submit(b,{.throttle=1});
        observe(first,a.view(),false);
        observe(second,b.view(),true);
        ++frames;
        return a.view().time>1.5f && b.view().time>1.5f;
    });
    std::printf("Dual renderer | %u pairs, %.2f pairs/s incl. poll, GPU %.2f + %.2f ms, %.1f + %.1f km/h\n",
                frames,frames*1e3/milliseconds(start),a.latest().gpuMs,b.latest().gpuMs,
                a.view().pose.kmh(),b.view().pose.kmh());
    CHECK(a.view().pose.kmh()>9 && b.view().pose.kmh()>9);
    CHECK(!a.view().trial.best && !b.view().trial.hasGhost);
    float last=std::min(first.back().time,second.back().time);
    float worst=0;
    for(unsigned k=0;k<2;++k) for(unsigned i=1;i<=20;++i) {
        float time=last*(float(i)/20);
        worst=std::max(worst,simd_distance(positionAt(first,time,k),positionAt(second,time,k)));
    }
    std::printf("Common timeline | %.3f s, %zu and %zu samples | max error %.3f m, final clock separation %.3f s\n",
                last,first.size(),second.size(),worst,std::abs(first.back().time-second.back().time));
    CHECK(worst<2);
    if(std::abs(first.back().time-second.back().time)<.08f)
        CHECK(simd_distance(a.view().race.opponents[0].position,b.view().pose.position)<2);
    a.key(Key::up,false);
    tap(a,Key::replay);
    CHECK(!a.broadcasting()); // Competitive live play must never pause the host.
    tap(a,Key::pause);
    submit(a);
    CHECK(a.view().duel.leaving && a.panel()==Panel::pause);
    tap(a,Key::pause);
    CHECK(!a.view().duel.leaving && !a.garage());
    tap(b,Key::pause);
    submit(b);
    tap(b,Key::confirm);
    CHECK(b.garage() && !b.garage()->canResume);
    until([&]{submit(a);return a.view().duel.finished;});
    CHECK(a.view().duel.opponentLeft && a.view().duel.outcome==1);
    CHECK(a.view().duel.hasReplay);
    auto finish=a.view().pose;
    tap(a,Key::replay);
    CHECK(a.panel()==Panel::replay && a.broadcasting() && !a.idle());
    tap(a,Key::handbrake);
    CHECK(a.idle());
    for(unsigned i=0;i<9;++i) {
        tap(a,Key::down);
        tap(a,Key::camera);
        a.scrub(float(i)/8.f);
        submit(a);
    }
    CHECK(simd_equal(a.view().pose.position,finish.position));
    tap(a,Key::replay);
    CHECK(a.view().duel.finished && a.panel()==Panel::pause && !a.broadcasting());
    a.press(.4f,.615f);
    CHECK(a.broadcasting());
    a.press(.68f,.94f);
    submit(a);
    tap(a,Key::pause);
    CHECK(!a.broadcasting() && !a.garage());
    tap(a,Key::confirm);
    CHECK(a.garage() && !a.garage()->canResume && !a.view().duel.active);
    selectLeague(a,4,1);
    until([&]{submit(a);return a.view().duel.joined;});
    auto code=a.view().duel.invitation;
    CHECK(a.view().duel.friendly && online::Access::valid(code));
    selectLeague(b,4,-1);
    CHECK(b.garage() && b.garage()->page==GaragePage::invitation);
    b.type(code.substr(0,4)+" "+code.substr(4));
    tap(b,Key::confirm);
    await(b);
    CHECK(b.garage()->hub.league.meeting && b.garage()->hub.league.meeting->car==opts.view.car);
    tap(b,Key::confirm);
    until([&]{
        submit(a);submit(b);
        return a.view().duel.rival==two.name && b.view().duel.rival==one.name;
    });
    CHECK(b.view().duel.friendly && b.view().duel.invitation==code);
    tap(b,Key::pause);
    tap(b,Key::confirm);
    until([&]{submit(a);return a.view().duel.finished;});
    CHECK(a.view().duel.friendly && a.view().duel.change==0 && a.view().duel.opponentLeft);
    tap(a,Key::confirm);
    selectLeague(b,0);
    await(b);
    CHECK(b.garage()->hub.league.board.rating==65 && b.garage()->hub.league.board.starts==1);
    CHECK(!a.view().duel.active && a.garage());
    tap(a,Key::confirm);
    submit(a);
    CHECK(!a.view().duel.active && !a.view().race.active());
    CHECK(a.finish() && b.finish());
}
