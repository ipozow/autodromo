#include "Check.hpp"
#include "online/Duel.hpp"
#include "online/DuelTimeline.hpp"
#include <limits>

using namespace autodromo;
using namespace autodromo::online;
namespace {
bool unpack(const Packet& wire,Snapshot& received) {
    return decode(std::as_bytes(std::span(wire)),received);
}
void check(const Snapshot& s) {
    auto packet=encode(s);
    Snapshot received{};
    if(!unpack(packet,received)) {
        std::fprintf(stderr,"Failed to deserialize at tick %u\n",s.tick);
        CHECK(false);
    }
    CHECK(received.tick==s.tick && received.complete==s.complete && received.winner==s.winner);
    CHECK(encode(received)==packet);
    CHECK(received.drivers[0].pose.wheels[3].kPa==s.drivers[0].pose.wheels[3].kPa);
}
Snapshot rolling(unsigned tick) {
    Snapshot result{};
    result.tick=tick;
    float t=float(tick)/FixedClock::hz;
    for(auto& car:result.drivers) {
        car.metres=t*60.f;
        car.pose.position={t*60.f,0.f};
        car.pose.speed=60;
        for(auto& wheel:car.pose.wheels) {
            wheel.angle=std::remainder(180.f*t,tau);
            wheel.speed=180.f;
        }
    }
    return result;
}
void jitter(unsigned display) {
    // 40 Hz network with varying server stalls and transit delays, both
    // independent of the display cadence. Travel is exactly 60 m/s.
    DuelTimeline stream;
    constexpr std::array periods{6u,7u,5u,7u,6u,6u,5u,7u,5u,6u,8u,4u};
    constexpr std::array delays{.004,.011,.003,.007,.000,.006,.010,.001,.008,.012,.003,.004};
    unsigned n=0,tick=0,latest=0,pauses=0,valid=0;
    float previous=0,maxError=0;
    double delay=0;
    for(unsigned frame=0;frame<15*display;++frame) {
        double now=double(frame)/display;
        for(;;) {
            double arrival=double(tick)/Duel::hz+.017+delays[n%delays.size()];
            if(now<arrival) break;
            stream.push(rolling(tick),arrival);
            latest=tick;
            tick+=periods[n++%periods.size()];
        }
        if(!n) continue;
        auto packet=stream.read(now);
        CHECK(packet.tick<=latest);
        auto& c=packet.drivers[0];
        float delta=c.metres-previous;
        CHECK(delta>=0);
        if(frame>display) {
            pauses+=delta==0;
            maxError=std::max(maxError,std::abs(delta*display/60.f-1));
            delay+=now-c.metres/60.;
            ++valid;
            CHECK(std::abs(angleDiff(c.pose.wheels[0].angle,c.metres*3.f))<.001f);
            CHECK(std::abs(c.metres-c.pose.position.x)<.001f && c.pose.speed==60);
        }
        previous=c.metres;
    }
    std::printf("Display %u Hz | jitter %.3f worst relative speed error | %.2f ms lag incl. transit | %u stalls\n",
                display,maxError,delay/valid*1000,pauses);
    CHECK(!pauses && maxError<.092f && delay/valid<.080);
    auto frozen=stream.read(16);
    CHECK(frozen.tick==latest && stream.read(20).tick==latest);
    auto recover=rolling(20*Duel::hz);
    stream.push(recover,20.01);
    CHECK(stream.read(20.01).tick==recover.tick);
    stream.push(frozen,20.02); // stale reply cannot rewind
    CHECK(stream.read(20.02).tick==recover.tick);
    auto reset=rolling(recover.tick+6);
    reset.drivers[0].pose.position.y=5;
    reset.drivers[0].penalty=5;
    stream.push(reset,20.035);
    CHECK(stream.read(20.038).drivers[0].pose.position.y==0);
    CHECK(stream.read(20.11).drivers[0].pose.position.y==5);
    auto done=rolling(reset.tick+6);
    done.complete=true;
    done.winner=0;
    stream.push(done,20.12);
    CHECK(stream.read(20.12).complete && stream.read(20.12).winner==0);
}
void race(const Track& track,Car car,Weather w,bool assisted) {
    Duel match(track,{track.id(),car,w,assisted});
    check(match.state());
    for(unsigned i=0;i<240*500 && !match.state().complete;++i) {
        std::array<Command,2> input;
        input[0].controls=match.car(0).benchmarkInput(.99f,-1.6f);
        input[1].controls=match.car(1).benchmarkInput(.945f,1.6f);
        match.step(input);
        if(i%9==0) check(match.state());
    }
    const auto& result=match.state();
    check(result);
    auto a=result.drivers[0],b=result.drivers[1];
    std::printf("Duel %s / %s   %.3f (%+.0f s) / %.3f (%+.0f s)\n",
                track.name(),spec(car).title,a.finish,a.penalty,b.finish,b.penalty);
    CHECK(result.complete && result.winner==0 && match.eligible());
    CHECK(a.finish>40 && b.finish>a.finish && a.metres>=track.length());
    CHECK(a.conduct==4 && !a.penalty && b.conduct==4 && !b.penalty);
    auto tick=result.tick;
    match.withdraw(0);
    match.step({});
    CHECK(result.tick==tick && result.winner==0 && result.drivers[0].conduct==4);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    for(unsigned hz:{60u,100u,120u,144u}) jitter(hz);
    Track road;
    Duel missing(road,{});
    for(unsigned i=0;i<31*Duel::hz;++i) missing.step({});
    CHECK(!missing.eligible());
    missing.disconnect(3);
    CHECK(missing.state().complete && missing.state().winner==-1);
    for(auto& driver:missing.state().drivers) CHECK(driver.forfeit && driver.retired && driver.conduct==-10);
    check(missing.state());
    Duel match(road,{});
    auto& s=match.state();
    Snapshot received{};
    auto packet=encode(s);
    CHECK(unpack(packet,received));
    CHECK(!decode(std::as_bytes(std::span(packet)).first(100),received));
    for(auto bad:{-1.f,3.f,std::numeric_limits<float>::quiet_NaN()}) {
        packet[0]=bad;
        CHECK(!unpack(packet,received));
    }
    packet=encode(s);
    packet[1]=.25f;
    CHECK(!unpack(packet,received));
    CHECK(received.tick==0);
    std::array<Command,2> commands{};
    commands[0].keys.throttle=true;
    for(unsigned i=0;i<4*Duel::hz;++i) match.step(commands);
    CHECK(s.drivers[0].metres>s.drivers[1].metres+15);
    commands[0].recover=true;
    for(unsigned i=0;i<20;++i) match.step(commands);
    CHECK(s.drivers[0].penalty==5 && s.drivers[0].conduct==-2);
    match.withdraw(0);
    match.withdraw(1);
    CHECK(s.complete && s.winner==1 && s.drivers[0].conduct==-12 && !s.drivers[1].forfeit);
    check(s);
    race(road,Car::cala,Weather::dry,false);
    race(road,Car::arco,Weather::storm,true);
    race(Track(Circuit::panorama,argv[1]),Car::bruma,Weather::dry,true);
    race(Track(Circuit::spa,argv[1]),Car::filo,Weather::rain,false);
}
