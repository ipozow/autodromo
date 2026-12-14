#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace autodromo {
// Values are stable keys in the local time trial database.
enum class Car : unsigned { cala=0, bruma=1, filo=2 };
inline constexpr std::array cars{Car::cala,Car::bruma,Car::filo};

// Original vehicle designs. All three share the suspension hard points, tyre
// radius and six-speed transaxle layout. Torque samples are in N m at 1000 rpm
// intervals. Aerodynamic areas include their coefficient, in square metres.
struct Specification {
    const char* id;
    const char* name;
    const char* title;
    const char* asset;
    const char* engine;
    unsigned cylinders;
    float mass, yawInertia, wheelInertia, cg, rideRate;
    float grip, brakeForce, dragArea, downArea;
    float finalDrive, shiftSeconds, shiftRPM, redline;
    std::array<float,10> torqueCurve;
    constexpr float weight() const {return mass*9.80665f;}
    constexpr float torque(float rpm) const {
        float x=std::clamp(rpm*.001f,0.f,8.99f);
        auto i=unsigned(x);
        return std::lerp(torqueCurve[i],torqueCurve[i+1],x-float(i));
    }
    constexpr float peakTorque() const {
        return *std::max_element(torqueCurve.begin(),torqueCurve.end());
    }
    // The product of the interpolated torque and rpm is quadratic in each
    // interval. Consider its stationary point as well as the interval ends.
    constexpr float peakKW() const {
        float best=0;
        for(unsigned i=0;i<9 && i*1000<redline;++i) {
            float slope=torqueCurve[i+1]-torqueCurve[i];
            float x=std::min(1.f,redline*.001f-i);
            auto power=[&](float dx){return (i+dx)*(torqueCurve[i]+slope*dx);};
            best=std::max(best,power(x));
            if(slope<0) best=std::max(best,power(std::clamp(-.5f*(i+torqueCurve[i]/slope),0.f,x)));
        }
        return best*std::numbers::pi_v<float>/30;
    }
};
inline constexpr std::array fleet{
    Specification{"cala","Cala R4","CALA R4","Cala.admesh","L4",4,
        1190,1840,1.49f,.505f,.83f,
        .92f,1.20f,.64f,.32f,
        4.32f,.19f,6830,7200,
        {116,145,177,208,222,236,228,197,105,0}},
    Specification{"bruma","Bruma S6","BRUMA S6","Bruma.admesh","V6",6,
        1325,2070,1.62f,.47f,1.f,
        1.f,1.38f,.68f,1.05f,
        3.96f,.135f,7630,8150,
        {220,250,316,372,410,437,434,404,338,0}},
    Specification{"filo","Filo V8","FILO V8","Filo.admesh","V8",8,
        1280,1960,1.54f,.428f,1.34f,
        1.14f,1.64f,.79f,2.12f,
        3.64f,.083f,7940,8490,
        {289,365,425,501,561,608,623,603,544,0}}
};
constexpr const Specification& spec(Car model) {return fleet[unsigned(model)];}
constexpr Car cycleCar(Car current,int step) {
    return cars[(unsigned(current)+int(cars.size())+step)%cars.size()];
}
}
