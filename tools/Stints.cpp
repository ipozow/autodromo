#include "sim/Race.hpp"
#include <array>
#include <cstdio>
#include <string_view>

using namespace autodromo;
namespace {
struct StintCase {unsigned laps,level;PitPlan strategy;bool mismatch;};
constexpr std::array tests{StintCase{3,1,PitPlan::early,false},StintCase{5,2,PitPlan::late,true}};
constexpr const char* climates[]{"dry","rain","storm","front"};

// Drive all six cars at 240 Hz. Record incidents per pair, so that
// rubbing doors elsewhere on the circuit during a stop cannot be
// mistaken for an unsafe release from the service area.
bool race(const Track& track,Car car,StintCase test,unsigned weather) {
    Vehicle player(track,car);
    SessionConfig config{Discipline::race,test.laps,test.level};
    config.weekend={false,true,true,true,weather==3,test.strategy};
    config.weather=Weather(weather%3);
    if(test.mismatch) {
        config.setup.compound=weather?Compound::soft:Compound::rain;
        config.weekend.tires=config.setup.compound;
    }
    Race race(track,player,config);
    RaceView prev=race.read();
    unsigned visits=0,stops=0,pitIncidents=0,retirements=0;
    float limit=0,offset=0,motion=0,wear=0;
    for(unsigned tick=0;tick<1800*FixedClock::hz && !race.complete();++tick) {
        race.step(race.scriptedInput());
        auto r=race.read();
        wear=std::max(wear,player.state().worstWear());
        for(unsigned id=0;id<fieldSize;++id) {
            auto& a=prev.entries[id];
            auto& b=r.entries[id];
            if(!b.assisted() && !a.assisted()) continue;
            pitIncidents+=b.incidents-a.incidents;
            auto& v=race.participant(id);
            float s=std::remainder(b.station,track.length());
            if(s>=PitLane::limit && s<PitLane::blend)
                limit=std::max(limit,v.state().kmh());
            if(b.inPit) {
                if(!a.inPit) ++visits;
                offset=std::max(offset,std::abs(v.contact().offset-PitLane(track).center(v.contact().road)));
                motion=std::max(motion,v.state().groundSpeed());
            }
        }
        prev=r;
    }
    bool passed=race.complete() && prev.entries[0].finish>0 && !pitIncidents &&
                limit<=60 && motion<.01f && offset<.45f && !race.recoveries();
    for(auto& e:prev.entries) {
        retirements+=e.retired;
        stops+=e.stops;
        passed&=e.stops && !e.retired && !e.missedStop;
    }
    std::printf("%s,%s,%s,%u,%u,%.3f,%u,%u,%u,%u,%u,%u,%.2f,%.4f,%.4f,%.5f,%s\n",
                track.name(),spec(car).id,climates[weather],test.laps,test.level,
                prev.entries[0].finish,visits,stops,race.contacts(),pitIncidents,race.recoveries(),
                retirements,limit,motion,offset,wear,passed?"PASS":"FAIL");
    std::fflush(stdout);
    return passed;
}
}
int main(int argc,char** argv) {
    if(argc<2 || argc>3 || (argc==3 && std::string_view(argv[2])!="--quick")) {
        std::fprintf(stderr,"Usage: stint_sweep assets [--quick]\n");
        return 2;
    }
    bool passed=true;
    std::puts("track,car,weather,laps,level,finish_s,pit_visits,services,contacts,assisted_contacts,recoveries,"
              "retirements,peak_pit_kmh,parked_m_s,offset_m,worst_wear,result");
    for(auto circuit:circuits) {
        Track track(circuit,argv[1]);
        for(auto car:cars) {
            if(argc==3) passed&=race(track,car,tests[1],3);
            else for(auto test:tests)
                for(unsigned condition=0;condition<4;++condition)
                    passed&=race(track,car,test,condition);
        }
    }
    return passed?0:1;
}
