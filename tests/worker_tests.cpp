#include "sim/Simulation.hpp"
#include "Check.hpp"

using namespace std::chrono_literals;
using namespace autodromo;
int main() {
    Track track;
    Simulation simulation(track,false,-40,true);
    std::this_thread::sleep_for(40ms);
    CHECK(simulation.read().ticks==0);
    simulation.controls({1,0,0},false);
    std::this_thread::sleep_for(260ms);
    auto a=simulation.read();
    CHECK(a.steps>10 && a.pose.speed>.1f && a.physicsMs>0 && a.ticks==a.steps);
    simulation.controls({},true);
    auto frozen=simulation.read().ticks;
    simulation.controls({},true,false,GhostMode::best);
    CHECK(simulation.read().trial.mode==GhostMode::best);
    CHECK(!simulation.review(false,1,0));
    std::this_thread::sleep_for(25ms);
    auto b=simulation.read();
    CHECK(frozen==b.ticks);
    std::this_thread::sleep_for(60ms);
    CHECK(simulation.read().ticks==b.ticks);
    simulation.controls({},true,true);
    std::this_thread::sleep_for(30ms);
    CHECK(simulation.read().pose.speed==0);
    simulation.controls({},false);
    std::this_thread::sleep_for(90ms);
    auto c=simulation.read();
    CHECK(c.ticks>b.ticks && c.ticks<b.ticks+48);
}
