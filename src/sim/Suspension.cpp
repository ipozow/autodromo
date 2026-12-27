#include "Suspension.hpp"
#include "Vehicle.hpp"

namespace autodromo {
namespace {
constexpr float frontHub=37, rearHub=41;
constexpr float pitchInertia=1770, rollInertia=488; // kg m²
constexpr float dt=float(FixedClock::period);
constexpr float base=Vehicle::front+Vehicle::rear;
}

float Suspension::staticLoad(int i,Car car) {
    return spec(car).weight()*.5f*(i<2?Vehicle::rear:Vehicle::front)/base;
}
float Suspension::load(int i,float road) const {
    // The tire can push up but cannot pull a wheel toward the road.
    return std::max(0.f,staticLoad(i,model)+tireRate*(road-hubs[i].height));
}
float Suspension::travel(int i) const {
    auto arm=Vehicle::wheelOffset(i);
    return hubs[i].height-(heave+pitch*arm.y+roll*arm.x);
}
void Suspension::step(const std::array<float,4>& loads,float forwardForce,float rightForce,float downforce,
                      float normalCorrection,float frontDownforceShare) {
    const auto& car=spec(model);
    const float sprungMass=car.mass-2*(frontHub+rearHub);
    const float inertiaScale=car.mass/Vehicle::mass;
    const float aeroAt=frontDownforceShare*base-Vehicle::rear;
    float vertical=-downforce-sprungMass*normalCorrection;
    float pitchTorque=forwardForce*car.cg-downforce*aeroAt;
    float rollTorque=rightForce*car.cg;
    std::array<float,4> stroke;
    for(int i=0;i<4;++i) stroke[i]=travel(i);
    for(int i=0;i<4;++i) {
        auto arm=Vehicle::wheelOffset(i);
        auto& hub=hubs[i];
        float speed=hub.speed-(heaveRate+pitchRate*arm.y+rollRate*arm.x);
        float spring=(i<2?53400.f:60100.f)*stroke[i];
        // Leverage and rates are defined at the wheel. The dampers have
        // separate compression and rebound curves with a high-speed bleed.
        float damper=speed*(1240.f+(speed>0?1520.f:2600.f)/(1.f+std::abs(speed)*1.35f));
        float stop=225000.f*(stroke[i]-std::clamp(stroke[i],-.072f,.051f));
        float bar=(i<2?13400.f:8800.f)*(stroke[i]-stroke[i^1]);
        float force=(spring+damper+bar)*car.rideRate+stop;
        // Working around static equilibrium subtracts the preload from each
        // tire and avoids a second application of gravity to the sprung mass.
        hub.speed+=((loads[i]-staticLoad(i,model)-force)/(i<2?frontHub:rearHub)-normalCorrection)*dt;
        hub.height+=dt*hub.speed;
        vertical+=force;
        pitchTorque+=arm.y*force;
        rollTorque+=arm.x*force;
    }
    heaveRate+=dt*vertical/sprungMass;
    pitchRate+=dt*pitchTorque/(pitchInertia*inertiaScale);
    rollRate+=dt*rollTorque/(rollInertia*inertiaScale);
    heave+=dt*heaveRate;
    pitch+=dt*pitchRate;
    roll+=dt*rollRate;
}
}
