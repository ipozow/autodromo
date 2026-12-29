#include "Check.hpp"
#include "sim/Vehicle.hpp"
#include "sim/SteeringInput.hpp"
#include <array>
#include <cstdio>

using namespace autodromo;
namespace {
constexpr double dt = FixedClock::period;
constexpr float gravity = Vehicle::weight / Vehicle::mass;
constexpr int limit = 12 * FixedClock::hz;

void checkContact(const Pose& pose, Surface expected, Car model=Car::bruma) {
    CHECK(pose.impact == 0);
    for (const auto& wheel : pose.wheels) {
        CHECK(wheel.surface == expected);
        CHECK(wheel.load > 0);
        const float force = std::hypot(wheel.longitudinalForce, wheel.lateralForce);
        float grip=Track::grip(expected)*(expected==Surface::asphalt?spec(model).grip:1.f);
        CHECK(force <= grip * wheel.load + .01f);
    }
}

struct Stop {
    double accelerationTime{}, brakeTime{}, distance{};
    float measuredSpeed{}, maxDeceleration{}, maxFrontLoad{};
};

Stop straight(const Track& track, float target, Surface surface) {
    Vehicle car(track);
    // The right apron is paved here for the pit lane.
    car.reset(-43.f, surface == Surface::asphalt ? 0.f : -9.8f);
    Stop result;
    int ticks = 0;
    while (car.state().kmh() < target && ticks < limit) {
        car.step({1});
        checkContact(car.state(), surface);
        ++ticks;
    }
    CHECK(ticks > 0 && ticks < limit);
    const auto& now = car.state();
    const float previous = car.previous().kmh();
    result.measuredSpeed = now.kmh();
    const float fraction = (target - previous) / (result.measuredSpeed - previous);
    CHECK(fraction >= 0 && fraction <= 1);
    result.accelerationTime = (ticks - 1. + fraction) * dt;
    CHECK(now.wheels[0].load < now.wheels[2].load);
    CHECK(now.gear >= (target >= 100 ? 2 : 1));

    // Switch the brake on at the very next fixed tick. Include actuator lag
    // and the final low-speed contact regime in the measured path length.
    const V2 start = now.position;
    ticks = 0;
    while (car.state().speed > 0 && ticks < limit) {
        car.step({0, 1});
        const auto& p = car.state();
        checkContact(p, surface);
        CHECK(p.speed >= 0);
        result.distance += simd_distance(p.position, car.previous().position);
        result.maxDeceleration = std::max(result.maxDeceleration, -p.longitudinalG);
        result.maxFrontLoad = std::max(result.maxFrontLoad, p.wheels[0].load + p.wheels[1].load);
        ++ticks;
    }
    CHECK(ticks > 0 && ticks < limit);
    result.brakeTime = ticks * dt;
    CHECK(std::abs(simd_distance(start, car.state().position) - result.distance) < .01);
    CHECK(result.maxFrontLoad > 2 * Suspension::staticLoad(0));

    // Holding the same brake pressure at zero speed must not restart the car.
    const V2 stopped = car.state().position;
    for (int i = 0; i < FixedClock::hz; ++i) car.step({0, 1});
    CHECK(car.state().speed == 0 && simd_distance(stopped, car.state().position) < .0001f);
    for (const auto& wheel : car.state().wheels) CHECK(wheel.speed == 0);
    const float v = result.measuredSpeed / 3.6f;
    const double equivalentG = v * v / (2. * result.distance * gravity);
    CHECK(equivalentG > 0 && equivalentG < 1.15 * Track::grip(surface));
    std::printf("%s | 0-%.0f km/h %.4f s | %.3f-0 km/h %.4f s, %.3f m | "
                "equivalent %.3f g, peak %.3f g | front axle peak %.1f N\n",
                surface == Surface::asphalt ? "Asphalt" : "Gravel", target,
                result.accelerationTime, result.measuredSpeed, result.brakeTime, result.distance,
                equivalentG, result.maxDeceleration, result.maxFrontLoad);
    return result;
}

float sideslip(const Pose& p) {
    return std::atan2(-p.lateral,p.speed)*180.f/pi;
}

void slideAndCatch(const Track& track,Car model) {
    Vehicle car(track,model);
    // Start on the outside of the straight. The entire comparison must
    // take place on tarmac, before touching a kerb or the perimeter.
    car.reset(-54.f,-3.65f);
    for(int i=0;i<limit && car.state().kmh()<120;++i) car.step({1});
    CHECK(car.state().kmh()>=120 && car.state().kmh()<120.2f);
    Vehicle gentle=car;
    for(int i=0;i<163;++i) {
        car.step({1,0,1});
        gentle.step({1,0,.25f});
    }
    auto sliding=car.state();
    CHECK(sideslip(sliding)>5 && sideslip(sliding)<10);
    CHECK(sideslip(gentle.state())<2 && gentle.state().slip<.4f);
    CHECK(sliding.slip>.8f && sliding.yawRate>0);
    CHECK(Vehicle::steeringLock(sliding,-1)>Vehicle::steeringLock(sliding,1));
    Vehicle released=car;
    for(int i=0;i<144;++i) {
        car.step({0,0,i<55?-.85f:0.f});
        released.step({});
        for(auto v:{&car,&released}) {
            CHECK(v->state().impact==0);
            for(auto& wheel:v->state().wheels) {
                CHECK(wheel.surface==Surface::asphalt);
                auto force=std::hypot(wheel.longitudinalForce,wheel.lateralForce);
                CHECK(force<=wheel.load*spec(model).grip*Track::grip(wheel.surface)+.01f);
                if(!wheel.load) CHECK(!wheel.sideForce);
            }
        }
    }
    float caught=sideslip(car.state()),neutral=sideslip(released.state());
    CHECK(std::abs(caught)<2.f && neutral>4.f && std::abs(caught)<.4f*neutral);
    std::printf("%s | 120 km/h power turn | slip angle %.2f deg | after 0.6 s neutral %.2f, countersteer %.2f\n",
                spec(model).name,sideslip(sliding),neutral,caught);
}

void keyboardCatch(const Track& track,Car model) {
    Vehicle car(track,model);
    car.reset(-54,-3.75f);
    for(int i=0;i<limit && car.state().kmh()<100;++i) car.step({1});
    SteeringInput keyboard;
    // Isolate steering from throttle modulation. An unmetered pedal makes
    // all models reach the same initial slide before the end of the straight.
    for(int i=0;i<FixedClock::hz && sideslip(car.state())<6;++i) {
        car.step(keyboard.apply({1},{1},car.state()));
        checkContact(car.state(),Surface::asphalt,model);
    }
    CHECK(sideslip(car.state())>=6);
    Vehicle neutral=car,released=car;
    SteeringInput releasedKeys=keyboard;
    int reversal=0;
    for(int i=0;i<144;++i) {
        car.step(keyboard.apply({},{i<55?-1:0},car.state()));
        if(!reversal && car.state().steer<0) reversal=i+1;
        neutral.step({});
        const float before=released.state().steer;
        auto command=releasedKeys.apply({}, {},released.state());
        CHECK(command.steer==0);
        released.step(command);
        CHECK(released.state().steer>=0 && released.state().steer<=before);
        if(i+1>=SteeringInput::centerTicks) CHECK(released.state().steer==0);
        checkContact(car.state(),Surface::asphalt,model);
        checkContact(neutral.state(),Surface::asphalt,model);
        checkContact(released.state(),Surface::asphalt,model);
    }
    CHECK(reversal>0 && reversal<=FixedClock::hz/16);
    CHECK(sideslip(released.state())>1 && sideslip(released.state())<sideslip(neutral.state()));
    CHECK(std::abs(sideslip(car.state()))<1.f && sideslip(neutral.state())>4.f);
    std::printf("%s | steering at 6 deg | rack crossed centre in %d ticks | "
                "straight %.2f, release %.2f, opposite %.2f deg\n", spec(model).name,reversal,
                sideslip(neutral.state()),sideslip(released.state()),sideslip(car.state()));
}

void stormCatch(const Track& track) {
    constexpr int hz=FixedClock::hz;
    struct Result {
        bool contact{},paved{true},abs{};
        float slip{},yaw{};
        bool stable() const {return !contact && std::abs(slip)<2 && std::abs(yaw)<.24f;}
    };
    for(auto model:{Car::filo,Car::arco}) for(int side:{-1,1}) {
        const auto turn=side>0?DriveKey::right:DriveKey::left;
        const auto opposite=side>0?DriveKey::left:DriveKey::right;
        auto attempt=[&](float offset,int cornerTicks,int delay,int duration,bool keepGas=false) {
            Vehicle car(track,model);
            car.setWeather(Weather::storm);
            car.setAids({.abs=true});
            car.reset(-66,-side*offset);
            DrivingKeyboard keyboard;
            SteeringInput steering;
            auto tick=[&] {
                auto sample=keyboard.consume();
                if(sample.tap) steering.press(sample.tap);
                car.step(steering.apply({},sample.keys,car.state()));
            };
            const auto& p=car.state();
            keyboard.change(DriveKey::up,true);
            for(int i=0;i<limit && p.kmh()<80;++i) tick();
            CHECK(p.kmh()>=80 && !p.impact);
            keyboard.change(turn,true);
            for(int i=0;i<cornerTicks;++i) tick();
            CHECK(!p.impact && side*sideslip(p)>3 && side*sideslip(p)<8);
            for(const auto& w:p.wheels) CHECK(w.surface==Surface::asphalt);
            keyboard.change(turn,false);
            if(!keepGas) {
                keyboard.change(DriveKey::up,false);
                keyboard.change(DriveKey::down,true);
            }
            Result result;
            for(int i=0;i<3*hz/2;++i) {
                if(i==delay && duration) keyboard.change(opposite,true);
                if(i==delay+duration) keyboard.change(opposite,false);
                tick();
                result.contact|=p.impact>0;
                result.abs|=p.absActive;
                for(auto& w:p.wheels) result.paved&=w.surface==Surface::asphalt;
                if(i+1>=delay+duration+SteeringInput::centerTicks) CHECK(!p.steer);
            }
            result.slip=sideslip(p);
            result.yaw=p.yawRate;
            return result;
        };

        // A stable chassis can still be headed into the runoff. Vary the
        // response and release independently, with two different entry lines.
        unsigned stable=0,latePaved=0,earlyPaved=0;
        for(int delay:{18,24,30}) for(int duration:{60,72,84}) {
            auto late=attempt(1.2f,144,delay,duration);
            auto early=attempt(3.25f,120,delay,duration);
            CHECK(late.abs && late.stable());
            CHECK(early.abs && early.stable() && early.paved);
            stable+=unsigned(late.stable())+unsigned(early.stable());
            latePaved+=late.paved;
            earlyPaved+=early.paved;
        }
        // Compare braking alone and staying on power. Holding the opposite
        // key to the end can leave the body rotating the other way.
        CHECK(!attempt(1.2f,144,0,0).stable());
        CHECK(!attempt(1.2f,144,24,72,true).stable());
        auto held=attempt(1.2f,144,24,2*hz);
        CHECK(held.yaw*side<-.18f);
        std::printf("%s | storm ABS %s | stable %u | on asphalt late %u, early %u\n",
                    spec(model).name,side>0?"right":"left",stable,latePaved,earlyPaved);
    }
}


void catchWindow(const Track& track,Car model) {
    // Test a range of real driver timing errors. No steering, braking or
    // traction aids. Use an unmetered throttle to reach comparable slips.
    auto onRoad=[](const Pose& p) {
        return !p.impact && std::ranges::all_of(p.wheels,[](const auto& wheel) {
            return wheel.surface==Surface::asphalt;
        });
    };
    unsigned attempts=0,recovered=0,snaps=0;
    for(int sign:{1,-1}) for(bool keyboard:{false,true}) for(int speed:{75,95,115}) {
        Vehicle straight(track,model);
        straight.reset(-54,-4.9f*sign);
        for(int i=0;i<limit && straight.state().kmh()<speed;++i) straight.step({1});
        CHECK(straight.state().kmh()>=speed && onRoad(straight.state()));
        for(int angle:{4,6,7,8}) {
            Vehicle entry=straight;
            SteeringInput keys;
            for(int i=0;i<320 && sideslip(entry.state())*sign<angle;++i) {
                auto input=keyboard?keys.apply({1},{sign},entry.state()):Controls{1,0,float(sign)};
                entry.step(input);
            }
            // Some high-speed entries run out of straight before reaching
            // the larger angle. Count only slides reached on dry tarmac.
            if(sideslip(entry.state())*sign<angle || !onRoad(entry.state())) continue;
            for(int wait:{0,12,24,36,48}) for(int duration:{30,38,46,54,62,70,78,86}) {
                auto car=entry;
                auto steering=keys;
                bool valid=true;
                for(int i=0;i<144;++i) {
                    int direction=i>=wait && i<wait+duration?-sign:0;
                    car.step(keyboard?steering.apply({},{direction},car.state()):Controls{0,0,.85f*direction});
                    valid&=onRoad(car.state());
                }
                auto& p=car.state();
                CHECK(std::isfinite(p.yawRate) && std::isfinite(sideslip(p)));
                ++attempts;
                recovered+=valid && std::abs(sideslip(p))<2 && std::abs(p.yawRate)<.24f;
                snaps+=sideslip(p)*sign< -4;
            }
        }
    }
    std::printf("%s | countersteer timing sweep | %u/%u recovered | %u opposite slides\n",
                spec(model).name,recovered,attempts,snaps);
    CHECK(attempts>=1600 && recovered>.56*attempts && snaps<.01*attempts);
}

void keyboardRelease(const Track& track) {
    // Exercise short taps, sustained turns and slides. Steering travel must
    // be independent of the other keys still held after release.
    unsigned cases=0;
    for(auto model:cars) for(int speed:{35,65,80,100,120}) for(int sign:{-1,1}) {
        Vehicle entry(track,model);
        entry.reset(-53,-sign*3.6f);
        for(int i=0;i<limit && entry.state().kmh()<speed;++i) entry.step({1});
        CHECK(entry.state().kmh()>=speed && entry.state().kmh()<speed+.2f);
        for(int ticks:{4,24,48,84,120,144,168,192}) {
            Vehicle turn=entry;
            SteeringInput input;
            for(int i=0;i<ticks;++i) turn.step(input.apply({},{sign,true},turn.state()));
            CHECK(turn.state().steer*sign>0);
            for(auto pedals:{DrivingKeys{},DrivingKeys{0,true},DrivingKeys{0,false,true}}) {
                Vehicle car=turn;
                auto keys=input;
                for(int i=1;i<=FixedClock::hz/4;++i) {
                    auto command=keys.apply({},pedals,car.state());
                    CHECK(!command.steer && (command.brake>0)==pedals.brake);
                    CHECK((command.throttle>0)==pedals.throttle);
                    float before=car.state().steer*sign;
                    car.step(command);
                    float after=car.state().steer*sign;
                    CHECK(after>=0 && (before>0?after<before:after==0));
                    if(i>=FixedClock::hz/10) CHECK(!after);
                }
                ++cases;
            }
        }
    }
    std::printf("Keyboard | %u releases with coast, throttle or brake | centred within 100 ms\n",cases);
}

void keyboardPower(const Track& track) {
    // Mirror the same corner entry on dry asphalt. Both cars use the same
    // steering ramp. The reference holds an unmetered accelerator and
    // requests a straight rack with the standard analog response on release.
    for(int speed:{65,80,100,120}) for(int direction:{-1,1}) {
        Vehicle car(track,Car::filo);
        car.reset(-53.f,-direction*3.6f);
        SteeringInput keys;
        for(int i=0;i<limit && car.state().kmh()<speed;++i) {
            auto input=keys.apply({},{0,true},car.state());
            CHECK(input.throttle==1 && input.steer==0);
            car.step(input);
        }
        CHECK(car.state().kmh()>=speed && car.state().kmh()<speed+.2f);
        Vehicle reference=car;
        SteeringInput rack;
        float peak=0,full=0,g=0,initialRack=0;
        int centered=0,nearCenter=0;
        for(int i=0;i<168+144;++i) {
            bool down=i<168;
            auto input=keys.apply({},{down?direction:0,down},car.state());
            if(!down) CHECK(input.steer==0);
            car.step(input);
            const auto& p=car.state();
            if(i==167) initialRack=p.steer*direction;
            if(!down) {
                CHECK(p.steer*direction>=0 && p.steer*direction<=car.previous().steer*direction);
                if(!nearCenter && p.steer*direction<=.01f*initialRack) nearCenter=i-167;
                if(!centered && !p.steer) {
                    centered=i-167;
                    CHECK(p.yawRate*direction>0); // The chassis retains angular momentum.
                }
                if(centered) CHECK(!p.steer && !p.wheels[0].steer && !p.wheels[1].steer);
            }
            reference.step(down?Controls{1,0,rack.step(0,direction,reference.state())}:Controls{});
            checkContact(car.state(),Surface::asphalt,Car::filo);
            checkContact(reference.state(),Surface::asphalt,Car::filo);
            peak=std::max(peak,direction*sideslip(car.state()));
            full=std::max(full,direction*sideslip(reference.state()));
            g=std::max(g,direction*car.state().lateralG);
            if(i==167) CHECK(car.state().steer*direction>.98f*std::abs(reference.state().steer));
        }
        float end=direction*sideslip(car.state()),before=direction*sideslip(reference.state());
        CHECK(peak>3.5f && peak<full && peak<6 && g>1.15f);
        CHECK(std::abs(end)<1.6f && std::abs(end)<.85f*before);
        CHECK(nearCenter>0 && nearCenter<=centered && centered<=FixedClock::hz/10);
        if(direction>0)
            std::printf("Filo V8 | %d km/h | 700 ms power turn | peak %.2f -> %.2f deg | "
                        "600 ms after release %.2f -> %.2f deg | peak %.2f g | 99%% %.1f ms, centre %.1f ms\n",
                        speed,full,peak,before,end,g,nearCenter*dt*1000,centered*dt*1000);
    }
}

void broadside(const Track& track,Car model) {
    Vehicle car(track,model);
    car.reset(-60.f,-3.6f);
    for(int i=0;i<limit && car.state().kmh()<100;++i) car.step({1});
    CHECK(car.state().kmh()>=100);
    // Yaw through 90 degrees. Ground speed and scrub must stay continuous
    // when forward speed crosses zero during a handbrake turn.
    int samples=0;
    for(int i=0;i<2*FixedClock::hz;++i) {
        car.step({0,0,1,false,true});
        auto& p=car.state();
        CHECK(!p.impact);
        if(std::abs(p.speed)<1.f) {
            CHECK(p.kmh()>55 && p.slip>.9f);
            CHECK(std::abs(p.groundSpeed()-car.previous().groundSpeed())<.08f);
            CHECK(p.wheels[2].lateralForce+p.wheels[3].lateralForce>1000);
            if(std::abs(p.speed)<.35f) {
                Vehicle shift=car;
                shift.step({.reverse=true});
                CHECK(shift.state().gear>0 && shift.state().brake>p.brake);
            }
            ++samples;
        }
        if(p.speed< -1) break;
    }
    CHECK(samples>5 && car.state().speed< -1);
}

void steerPulse(const Track& track) {
    Vehicle left(track), right(track);
    const V2 axis = direction(left.state().heading), side = rightOf(axis);
    for (int i = 0; i < limit && left.state().kmh() < 72.f; ++i) {
        left.step({1});
        right.step({1});
    }
    const Pose start = right.state();
    CHECK(start.kmh() >= 72.f && start.kmh() < 72.2f);
    const int pulse = FixedClock::hz / 2;
    float maxRate = 0, maxLateral = 0;
    int peakTick = 0;
    for (int i = 0; i < pulse + FixedClock::hz; ++i) {
        float turn = i < pulse ? .25f : 0.f;
        left.step({0, 0, -turn});
        right.step({0, 0, turn});
        const auto& a = left.state();
        const auto& b = right.state();
        checkContact(a, Surface::asphalt);
        checkContact(b, Surface::asphalt);
        CHECK(std::abs(a.yawRate + b.yawRate) < .0001f);
        CHECK(std::abs(a.roll + b.roll) < .0001f);
        CHECK(std::abs(a.lateralG + b.lateralG) < .0001f);
        CHECK(std::abs(simd_dot(a.position - b.position, axis)) < .001f);
        CHECK(std::abs(simd_dot(a.position + b.position - 2.f * start.position, side)) < .001f);
        for (int j = 0; j < 4; ++j) CHECK(std::abs(a.wheels[j].load - b.wheels[j ^ 1].load) < .3f);
        if (b.yawRate > maxRate) {
            maxRate = b.yawRate;
            peakTick = i + 1;
        }
        maxLateral = std::max(maxLateral, b.lateralG);
    }
    const auto& end = right.state();
    const float displacement = simd_dot(end.position - start.position, side);
    CHECK(maxRate > .05f && maxLateral > .1f);
    CHECK(peakTick > 0 && peakTick < pulse + FixedClock::hz / 3);
    CHECK(displacement > .1f && displacement < Track::halfWidth);
    CHECK(std::abs(end.yawRate) < maxRate * .05f);
    std::printf("Left/right pulse at %.3f km/h | peak yaw %.3f deg/s at %.4f s | "
                "peak %.3f g | lateral %.3f m at 1.5 s\n",
                start.kmh(), maxRate * 180.f / pi, peakTick * dt, maxLateral, displacement);
}
}

int main() {
    Track track;
    auto sprint = straight(track, 100, Surface::asphalt);
    CHECK(sprint.distance > 25 && sprint.distance < 50);
    auto road = straight(track, 30, Surface::asphalt);
    auto loose = straight(track, 30, Surface::gravel);
    CHECK(loose.accelerationTime > road.accelerationTime);
    CHECK(loose.distance > 1.4 * road.distance);
    CHECK(loose.maxDeceleration < road.maxDeceleration);
    steerPulse(track);
    keyboardRelease(track);
    keyboardPower(track);
    stormCatch(track);
    for(auto model:cars) {
        slideAndCatch(track,model);
        keyboardCatch(track,model);
        catchWindow(track,model);
        broadside(track,model);
    }
}
