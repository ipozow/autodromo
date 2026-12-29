#include "Check.hpp"
#include "sim/Race.hpp"
#include "sim/TimeTrial.hpp"
#include <cstdio>
#include <numeric>

using namespace autodromo;

namespace {
void run(Event event,const std::filesystem::path& root,bool all) {
    auto goal=objective(event);
    Track track(goal.circuit,root);
    CHECK(goal.grade(0)==Medal::none && goal.grade(goal.target+.00051)==Medal::none);
    CHECK(goal.grade(goal.target+.00049)==Medal::bronze);
    CHECK(goal.grade(goal.silver())==Medal::silver && goal.grade(goal.gold)==Medal::gold);
    CHECK(goal.target>goal.silver() && goal.silver()>goal.gold);
    double quickest=10000,slowest=0;
    for(unsigned mask=0;mask<16;mask+=2) {
        if(!all && mask && mask!=10) continue;
        auto aids=DrivingAids::unpack(mask+1);
        TimeTrial trial(track,true,{},0,goal.car,goal.weather,aids,event);
        auto view=trial.read();
        if(!view.instructor || !(view.reference>0))
            std::fprintf(stderr,"Missing %s %u mask %u\n",event.title(),event.round,mask);
        CHECK(view.instructor && view.reference>0 && !view.best && !view.reward.credits);
        CHECK(!trial.read(GhostMode::previous).instructor && !trial.read(GhostMode::hidden).instructor);
        double time=view.reference;
        auto sum=std::accumulate(view.referenceTimes.begin(),view.referenceTimes.end(),0.);
        CHECK(std::abs(time-sum)<.00001);
        for(unsigned i=0;i<track.turns().size();++i) CHECK(view.bestCorners[i]>0);
        if(event.kind==EventKind::school) {
            CHECK(time<goal.target);
            // The first, slower instructor is replaced by a Sport driver
            // for returning pupils. Verify the gold target independently.
            TimeTrial advanced(track,true,{},0,goal.car,goal.weather,aids);
            bool start=true;
            Race::demonstrate(track,goal.car,goal.weather,aids,1,-43,FixedClock::hz*(goal.gold+12),
                              [&](const Vehicle& v) {
                CHECK(v.state().impact==0);
                if(start) advanced.start(v.contact().road.distance);
                else advanced.advance(v.contact().road.distance,v.previous(),v.state());
                start=false;
                return advanced.lap()<2;
            });
            auto completed=advanced.read(defaultGhost,true);
            CHECK(completed.completed);
            time=completed.elapsed;
        }
        CHECK(goal.grade(time)==Medal::gold);
        quickest=std::min(quickest,time);
        slowest=std::max(slowest,time);
    }
    std::printf("%s %02u | %-6s %s %s | %.3f..%.3f | gold %.3f | margin %.3f\n",
        event.title(),event.round,spec(goal.car).id,track.name(),weatherTitle(goal.weather),
        quickest,slowest,goal.gold,goal.gold-slowest);
}
}

int main(int argc,char** argv) {
    CHECK(argc==2 || (argc==3 && std::string_view(argv[2])=="--all"));
    for(unsigned i=0;i<lessons.size();++i) run({EventKind::school,i},argv[1],argc==3);
    for(unsigned i=0;i<challenges.size();++i) run({EventKind::challenge,i},argv[1],argc==3);
    std::array<bool,36> scheduled{};
    for(unsigned i=0;i<scheduled.size();++i) {
        Event e{EventKind::weekly,i};
        auto goal=objective(e);
        unsigned index=9*unsigned(goal.car)+3*unsigned(goal.circuit)+unsigned(goal.weather);
        CHECK(index<scheduled.size() && !scheduled[index]);
        scheduled[index]=true;
        auto repeat=objective({EventKind::weekly,i+36});
        CHECK(goal.car==repeat.car && goal.circuit==repeat.circuit && goal.weather==repeat.weather);
        run(e,argv[1],argc==3);
    }
}
