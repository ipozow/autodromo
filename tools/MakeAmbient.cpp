#include "BakeOcclusion.hpp"
#include "world/Ambient.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>

using namespace autodromo;
int main(int argc,char** argv) {
    if(argc!=3) return 2;
    try {
        auto start=std::chrono::steady_clock::now();
        Track road(Circuit::panorama,argv[1]);
        auto scene=buildScenery(road,argv[1]);
        auto shadow=bakeTrack(scene);
        saveAmbient(argv[2],scene.mesh,shadow);
        auto count=std::count_if(shadow.begin(),shadow.end(),[](auto s){return s!=0;});
        double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        std::printf("Bathurst sky visibility | %zu vertices | %td occluded | %.2f s\n",shadow.size(),count,seconds);
    } catch(const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
        return 1;
    }
}
