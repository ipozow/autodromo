#include "BakeOcclusion.hpp"
#include "world/Ambient.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>

using namespace autodromo;
int main(int argc,char** argv) {
    if(argc!=3 && !(argc==4 && std::string_view(argv[3])=="spa")) return 2;
    try {
        auto start=std::chrono::steady_clock::now();
        Track road(argc==4?Circuit::spa:Circuit::panorama,argv[1]);
        auto scene=buildScenery(road,argv[1]);
        auto shadow=bakeTrack(scene);
        saveAmbient(argv[2],scene.mesh,shadow);
        auto count=std::count_if(shadow.begin(),shadow.end(),[](auto s){return s!=0;});
        double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        std::printf("%s sky visibility | %zu vertices | %td occluded | %.2f s\n",road.name(),shadow.size(),count,seconds);
    } catch(const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
        return 1;
    }
}
