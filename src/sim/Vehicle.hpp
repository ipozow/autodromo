#pragma once
#include "Conditions.hpp"
#include "Track.hpp"
#include "Suspension.hpp"
#include "core/FixedClock.hpp"
#include <array>
#include <cmath>
#include <cstdint>

namespace autodromo {
struct Controls {
    float throttle{}, brake{}, steer{}; // signed steer, positive is right
    bool reverse{}, handbrake{};
    float centering{}; // fraction of remaining rack travel to unwind this step
};
struct Wheel {
    float angle{}, speed{}, load{}, slip{}, compression{}, lift{}, sideForce{};
    float steer{}, slipRatio{}, longitudinalForce{}, lateralForce{};
    Surface surface{};
    float tireC{22.f},brakeC{22.f},deflation{}; // tread, rotor and fraction of radius loss
    float pickup{}; // normalized loose material retained by the tread
};
// Loose material only reduces grip on paved contacts. The driving guide
// can estimate cleaning ahead using distance at nominal load and no slip.
inline float pickupGrip(float pickup,Weather weather) {
    return 1.f-(.030f+.015f*wetness(weather))*saturate(pickup);
}
inline float remainingPickup(float pickup,Weather weather,float metres) {
    if(pickup<=0 || metres<=0) return saturate(pickup);
    float remaining=saturate(pickup)*std::exp(-metres/(3.f+1.8f*wetness(weather)));
    return remaining<.001f?0.f:remaining;
}
struct Damage {
    static constexpr float flatRadiusLoss=.051f;
    // Crushed sectors and mechanical impairment are normalised individually.
    float front{},rear{},left{},right{},drive{};
    std::array<float,4> tires{}; // front left, front right, rear left, rear right
    bool punctured(int i) const {return tires[i]>=.70f;}
    float tireGripFactor(int i,float deflation) const {return 1-.22f*square(tires[i])-.52f*deflation;}
    bool wrecked() const {return drive>=1.f;}
    float extraDragArea() const {return .29f*front+.19f*rear+.12f*(left+right);}
    // Fractions of the undamaged total. Losing a splitter or wing also
    // moves the centre of pressure relative to the contact patches.
    float frontDownforceFactor() const {return .42f*(1-.85f*front);}
    float rearDownforceFactor() const {return .58f*(1-.85f*rear);}
    float peak() const {
        return std::max({front,rear,left,right,drive,*std::max_element(tires.begin(),tires.end())});
    }
    bool operator==(const Damage&) const = default;
};
// Contact data in track space, retained as the chassis rebounds. Secondary
// fragments are visual only, never additional forces or collision bodies.
struct Impact {
    static constexpr float lifetime=1.65f;
    V2 origin{},normal{},gradient{},carry{};
    float height{},age{},deltaV{},peakDeltaV{};
    bool active() const {return deltaV>0 && age<lifetime;}
};
// Observations only. The hydraulic solver retains its full-precision state.
// 255 identifies a recording from before per-caliper measurements.
struct BrakeContact {
    static constexpr unsigned fullRelease=254;
    static constexpr float padStep=25.f; // Nm
    std::uint8_t release{255},pad{};
    bool measured() const {return release!=255;}
    float reduction() const {return measured()?float(release)/fullRelease:0.f;}
    float frictionNm() const {return pad*padStep;}
    static BrakeContact measure(float pressure,float friction) {
        auto reduced=pressure<.99f?(1.f-std::max(0.f,pressure))*fullRelease+.5f:0.f;
        auto effort=friction>0?std::min(255.f,friction*(1.f/padStep)+.5f):0.f;
        return {std::uint8_t(reduced),std::uint8_t(effort)};
    }
};
struct Pose {
    V2 position{};
    float heading{}, speed{}, lateral{}, yawRate{};
    float height{}, roadPitch{}, roadRoll{};
    float pitch{}, roll{}, steer{}, heave{};
    float throttle{}, brake{}, rpm{940}, slip{}, longitudinalG{}, lateralG{};
    float impact{}, impactPan{}; // short contact envelope and car-relative direction
    int gear{1};
    bool torqueCut{},tractionActive{},absActive{},stabilityActive{};
    std::array<Wheel,4> wheels{};
    Damage damage{};
    float battery{1.f},powerKW{}; // fraction of usable capacity, positive = draw
    std::array<BrakeContact,4> brakes{};
    Impact strike{};
    float groundSpeed() const { return std::sqrt(speed*speed+lateral*lateral); }
    float kmh() const { return groundSpeed()*3.6f; }
};
Pose interpolate(const Pose& a, const Pose& b, float f);

// Fractional reductions from the strongest wake, sampled before any
// chassis moves. A lone car always sees undisturbed air.
struct AeroWake {
    float dragLoss{},downforceLoss{};
    void include(const Pose& follower,const Pose& leader);
};

// In a contact chain, revisit each overlapping pair as needed to clear
// the geometry, but exchange momentum and apply damage only once per tick.
enum class ContactPass { impact, separate };

class Vehicle {
public:
    static constexpr float halfLength=2.235f,halfWidth=.991f;
    static constexpr float lowCharge=.055f;
    static constexpr float front = 1.29f, rear = 1.39f, halfAxle = .814f, radius = .344f;
    static constexpr float mass=spec(Car::bruma).mass, redline=spec(Car::bruma).redline,
                           wheelInertia=spec(Car::bruma).wheelInertia;
    static constexpr float weight=mass*9.80665f;
    static constexpr V2 wheelOffset(int i) {
        return {(i%2 == 0 ? -halfAxle : halfAxle), i<2 ? front : -rear};
    }
    static float steeringLock(const Pose& p,float input);
    explicit Vehicle(const Track& track,Car model=Car::bruma) : track_(track),model_(model) { reset(); }
    Car model() const { return model_; }
    void setWeather(Weather value) {weather_=value;}
    Weather weather() const {return weather_;}
    static float weatherGrip(Weather weather,Surface surface,float metresPerSecond);
    void setAids(DrivingAids value) {aids_=value;}
    DrivingAids aids() const {return aids_;}
    void reset(float s = -43.f, float offset = 0.f);
    void recover(float s,float offset=0.f);
    void step(Controls inputs,AeroWake wake={});
    // Symmetric planar impact of the two oriented chassis. Called only while racing.
    bool resolveContact(Vehicle& other,ContactPass pass=ContactPass::impact);
    const Pose& state() const { return p_; }
    const Pose& previous() const { return last_; }
    const Contact& contact() const { return contact_; }
    Pose sample(float f) const { return interpolate(last_, p_, f); }
    // Only for automated drive validation and repeatable benchmark input.
    Controls benchmarkInput(float pace=1.f,float line=0.f) const;
private:
    struct Axle;
    Axle actuate(Controls input);
    void integrateBattery(const Axle& axle);
    void groundFrame();
    void resolveWall(ContactPass pass=ContactPass::impact);
    void strike(float deltaV,V2 direction,V2 arm);
    const Track& track_;
    Car model_;
    Weather weather_{};
    DrivingAids aids_{};
    Pose p_, last_;
    Contact contact_{};
    Suspension ride_{};
    float shiftTime_{}, driveLimiter_{1.f}, tractionTrim_{};
    std::array<float,4> carcassC_{}, brakePressure_{}, treadWater_{};
    double chargeKWh_{};
};
}
