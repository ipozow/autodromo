#include "sim/ProvingGround.hpp"
#include <cstdio>
#include <cstdlib>
#include <exception>
using namespace autodromo;
int main() try {
    using Test=ProvingGround;
    std::puts("model,rollout_s,60mph_s,100mph_s,quarter_s,trap_mph,100kmh_s,100kmh_stop_m,"
              "70mph_stop_ft,100mph_stop_ft,g_cw,g_ccw,cw_error_m,ccw_error_m,brake1_m,brake5_m,brake6_m");
    for(auto car:cars) {
        Test rig(car);
        auto s=rig.sprint();
        auto road=rig.stop(100/3.6);
        auto a=rig.stops(70*Test::mph),b=rig.stops(100*Test::mph);
        auto best=[](auto stops) {
            std::ranges::sort(stops,{},&Test::Stop::metres);
            return stops[1].metres/Test::foot;
        };
        auto l=rig.corner(false),r=rig.corner(true);
        std::printf("%s,%.3f,%.3f,%.3f,%.3f,%.2f,%.3f,%.2f,%.2f,%.2f,%.4f,%.4f,%.4f,%.4f,%.2f,%.2f,%.2f\n",
            spec(car).id,s.rollout,s.to60-s.rollout,s.to100-s.rollout,s.quarter-s.rollout,s.trap/Test::mph,
            s.to100kmh,road.metres,best(a),best(b),r.g,l.g,r.error,l.error,a[0].metres,a[4].metres,a[5].metres);
        if(l.g<=0 || r.g<=0) return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
} catch(const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return EXIT_FAILURE;
}
