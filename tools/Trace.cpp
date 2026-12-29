#include "sim/LapRun.hpp"
#include <cstdio>
#include <string_view>

using namespace autodromo;
namespace {
struct Trial {
    const char* name;
    Setup setup{};
    unsigned level{2};
};
constexpr std::array cases{
    Trial{"stock"},Trial{"sport",{},1},Trial{"beginner",{},0},
    Trial{"hard",{.compound=Compound::endurance}},
    Trial{"soft",{.compound=Compound::soft}},
    Trial{"rain",{.compound=Compound::rain}},
    Trial{"tire_kit",{.upgrades=tireKit}},
    Trial{"wing_max",{.wing=2}},Trial{"wing_min",{.wing=-2}},
    Trial{"165kpa",{.pressure=165}},Trial{"245kpa",{.pressure=245}},
    Trial{"7litres",{.fuel=7}},
    Trial{"long",{.tune={.gearing=-4}}},Trial{"short",{.tune={.gearing=4}}},
    Trial{"front",{.tune={.bias=3,.bars=2,.aero=4}}},Trial{"rear",{.tune={.bias=-3,.bars=-2,.aero=-4}}},
    Trial{"qualifying",{.springs=1,.wing=2,.pressure=195,.fuel=7,.upgrades=7,.compound=Compound::soft,
                        .tune={1,-1,1,1,-1,-1,1,2}}},
    Trial{"tuned",{.springs=1,.wing=1,.pressure=195,.fuel=8,.upgrades=7}}
};
// Export one unmodified flying lap from the actual race driver. Sampling
// is at 30 Hz with the first and last samples on the control line.
int trace(const Track& track,Car model,const Trial& test,bool summary) {
    SessionConfig config{Discipline::race,1,test.level};
    config.weekend.qualifying=true;
    config.setup=test.setup;
    LapRun run(track,-43,false,{},model,0,config);
    if(!summary) std::puts("time_s,distance_m,speed_kmh,throttle,brake,gear,rpm,fuel_l,wear,kpa_fl,kpa_fr,kpa_rl,kpa_rr,"
              "longitudinal_g,lateral_g,rack_rad,yaw_rad_s,offset_m,tread_fl_c,tread_fr_c,tread_rl_c,tread_rr_c");
    bool started=false;
    auto gates=track.sectors();
    double previousClock=0;
    float previousStation=0;
    unsigned sector=0;
    std::array<double,3> crossings{};
    float peak=0,maxG=0;
    double usedFuel=0;
    for(unsigned i=0;i<420*FixedClock::hz;++i) {
        run.step();
        auto r=run.field();
        if(r.formation) continue;
        if(!r.qualifying() || r.entries[0].invalidTime) return 1;
        const auto& p=run.car.state();
        if(summary) {
            auto position=r.entries[0].progress;
            if(!started) usedFuel=p.fuelL;
            started=true;
            if(sector<2 && position>=gates[sector]) {
                double t=(gates[sector]-previousStation)/double(position-previousStation);
                crossings[sector++]=std::lerp(previousClock,r.seconds,t);
            }
            previousStation=position;
            previousClock=r.seconds;
            maxG=std::max(maxG,std::abs(p.lateralG));
            peak=std::max(peak,p.kmh());
            if(!r.qualifyingDone) continue;
            if(sector!=2) return 1;
            double s1=crossings[0],s2=crossings[1]-s1;
            std::printf("%s,%s,%u,%.6f,%.6f,%.6f,%.6f,%.3f,%.4f,%.5f,%.6f\n",
                        test.name,spec(model).id,test.level,s1,s2,r.seconds-s1-s2,r.seconds,peak,
                        maxG,usedFuel-p.fuelL,p.worstWear());
            return 0;
        }
        if(started && i%(FixedClock::hz/30) && !r.qualifyingDone) continue;
        std::printf("%.6f,%.4f,%.4f,%.5f,%.5f,%d,%.2f,%.6f,%.7f,%.2f,%.2f,%.2f,%.2f,"
                    "%.5f,%.5f,%.6f,%.6f,%.4f,%.2f,%.2f,%.2f,%.2f\n",
            started?r.seconds:0.,started?std::min(track.length(),r.entries[0].progress):0.,
            p.kmh(),p.throttle,p.brake,p.gear,p.rpm,p.fuelL,p.worstWear(),
            p.wheels[0].kPa,p.wheels[1].kPa,p.wheels[2].kPa,p.wheels[3].kPa,
            p.longitudinalG,p.lateralG,p.steer,p.yawRate,run.car.contact().offset,
            p.wheels[0].tireC,p.wheels[1].tireC,p.wheels[2].tireC,p.wheels[3].tireC);
        started=true;
        if(r.qualifyingDone) return 0;
    }
    return 1;
}
}
int main(int argc,char** argv) {
    auto venue=Circuit::spa;
    if(argc>=4 && std::string_view(argv[argc-1])=="--bathurst") {
        venue=Circuit::panorama;
        --argc;
    }
    if(argc!=3 && argc!=4) {
        std::fprintf(stderr,"Usage: lap_trace assets cala|bruma|filo|arco [--matrix|case] [--bathurst]\n");
        return 2;
    }
    auto car=std::find_if(cars.begin(),cars.end(),[&](Car c){return std::string_view(argv[2])==spec(c).id;});
    if(car==cars.end()) return 2;
    Track track(venue,argv[1]);
    auto selected=argc==4?std::string_view(argv[3]):"stock";
    if(selected=="--matrix") {
        std::puts("case,car,level,s1_s,s2_s,s3_s,lap_s,peak_kmh,peak_lateral_g,fuel_used_l,worst_wear");
        for(auto& test:cases) if(trace(track,*car,test,true)) {
            std::fprintf(stderr,"Invalid lap for %s\n",test.name);
            return 1;
        }
        return 0;
    }
    for(auto& test:cases) if(test.name==selected) return trace(track,*car,test,false);
    std::fprintf(stderr,"Unknown trace case\n");
    return 2;
}
