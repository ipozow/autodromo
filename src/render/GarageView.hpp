#pragma once
#include "sim/TimeTrial.hpp"
#include "sim/Race.hpp"
#include "iphone/Wheel.hpp"
#include "world/Atmosphere.hpp"

namespace autodromo {
// The layout is evaluated in output pixels. UIKit safe areas are in points.
// All hit tests and the off-axis lens use this same coordinate system.
struct GarageCanvas {
    float scale,x,y,w,h;
    GarageCanvas(unsigned width,unsigned height,phone::Screen screen={}) {
        float sx=screen?width/screen.width:1.f,sy=screen?height/screen.height:1.f;
        float usableW=width-(screen.left+screen.right)*sx;
        float usableH=height-(screen.top+screen.bottom)*sy;
        scale=std::max(.1f,std::min(usableW/1200,usableH/660));
        w=std::min(usableW/scale,1450.f);
        h=std::min(usableH/scale,788.f);
        x=(width/scale-w+(screen.left-screen.right)*sx/scale)*.5f;
        y=(height/scale-h+(screen.top-screen.bottom)*sy/scale)*.5f;
    }
};
enum class GaragePage { cars,drivers,history,lap,create,rename,routes,format,settings,awards };
enum class GarageAction {
    none,route,rule,lapCount,difficulty,lineup,done,cycleTrack,home,drivers,history,previousCar,nextCar,orbit,track,light,mode,ghost,start,resume,
    driver,add,rename,previous,next,lap,back,character,shift,space,erase,accept,settings,weather,aid,awards
};
struct GarageHit {
    GarageAction action{};
    unsigned index{};
    bool operator==(const GarageHit&) const = default;
};
struct CircuitOutline {
    std::array<V2,210> points{};
    std::array<float,210> elevation{};
    std::array<float,2> splits{};
    float relief{};
    std::array<const char*,32> names{};
    unsigned turns{};
    float length{};
};
struct GarageView {
    static constexpr unsigned driverRows=5, lapRows=5, awardRows=5;
    GaragePage page{GaragePage::cars};
    DriverProfile driver{};
    History history{};
    AwardPage awards;
    std::vector<DriverCard> profiles;
    std::array<CircuitOutline,circuits.size()> maps{};
    Light light{Light::day};
    GhostMode ghost{defaultGhost};
    Car liveCar{Car::bruma};
    GarageHit hover{};
    SessionConfig session{};
    unsigned choice{};
    bool canResume{},storage{true},lower{},replaceName{};
    bool saving{},saveFailed{};
    unsigned firstLap{},lapCursor{},firstDriver{},driverCursor{},firstAward{},letter{};
    std::string input,message;
    float orbit{},transition{};
    bool editing() const {return page==GaragePage::create || page==GaragePage::rename;}
    RecordKey key() const {return {driver.id,driver.car,driver.circuit,session.weather,session.aids};}
};
}
