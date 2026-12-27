#include "sim/Simulation.hpp"
#include "Check.hpp"
#include <chrono>

using namespace std::chrono_literals;
using namespace autodromo;
int main() {
    Track track;
    {
        // Submit both edges before the first physics step. A presentation
        // callback must never be necessary to deliver a direction change.
        auto keys=std::make_shared<DrivingKeyboard>();
        Simulation input(track,false,-40,true,true,{},0,0,false,Car::filo,0,{},keys);
        auto waitFor=[&](auto condition) {
            auto stop=std::chrono::steady_clock::now()+2s;
            while(!condition(input.read().pose)) {
                CHECK(std::chrono::steady_clock::now()<stop);
                std::this_thread::sleep_for(1ms);
            }
        };
        keys->change(DriveKey::right,true);
        keys->change(DriveKey::right,false);
        input.controls({},false);
        waitFor([](const Pose& p){return p.steer>.001f;});
        waitFor([](const Pose& p){return p.steer<.001f;});
        keys->change(DriveKey::a,true);
        waitFor([](const Pose& p){return p.steer<-.03f;});
        keys->change(DriveKey::right,true);
        waitFor([](const Pose& p){return p.steer>.03f;});
        input.controls({},true);
        input.controls({},false);
        waitFor([](const Pose& p){return p.steer==0;});
        // No render submission during the hold, release or return. A late
        // duplicate release must not disturb a different key still down.
        for(auto key:{DriveKey::left,DriveKey::d,DriveKey::right,DriveKey::a}) {
            int sign=key==DriveKey::left || key==DriveKey::a?-1:1;
            keys->change(key,true);
            waitFor([&](const Pose& p){return sign*p.steer>.04f;});
            keys->change(key,false);
            auto from=input.read().ticks;
            auto stop=std::chrono::steady_clock::now()+2s;
            Snapshot state;
            do {
                std::this_thread::sleep_for(1ms);
                state=input.read();
                CHECK(std::chrono::steady_clock::now()<stop);
                CHECK(sign*state.pose.steer>=0);
            } while(state.ticks<from+SteeringInput::centerTicks+2);
            CHECK(state.pose.steer==0);
        }
    }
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
    auto reset=simulation.read();
    CHECK(reset.pose.speed==0 && reset.ticks==b.ticks);

    // A timer can wake substantially later under contention. Compare the
    // resumed physics clock to actual active time. One tick accounts for
    // the fractional step carried into the pause for interpolation.
    auto resumed=std::chrono::steady_clock::now();
    simulation.controls({},false);
    std::this_thread::sleep_for(90ms);
    auto c=simulation.read();
    auto running=std::chrono::duration<double>(std::chrono::steady_clock::now()-resumed);
    CHECK(c.ticks>reset.ticks && c.ticks-reset.ticks<=running.count()*FixedClock::hz+1);
}
