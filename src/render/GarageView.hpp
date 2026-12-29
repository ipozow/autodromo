#pragma once
#include "online/Client.hpp"
#include "sim/Race.hpp"
#include "sim/ProvingGround.hpp"
#include "sim/SteeringWheel.hpp"
#include "iphone/Wheel.hpp"
#include "world/Atmosphere.hpp"
#include <optional>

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
enum class HubTab : unsigned { school, cups, dealer, workshop, design, teams, challenges, rules, online };
inline constexpr std::array hubTitles{"ESCUELA","COPAS","TIENDA","TALLER","PINTURA","EQUIPOS","RETOS","REGLAS","EN LÍNEA"};
struct League {
    enum Row : unsigned { times,publish,ghost,cached,duel,server,available,ladder,count };
    online::Board board;
    online::Access access;
    std::optional<online::Category> meeting;
    std::string origin,guest;
    unsigned index{},source{},opening{},ranked{};
    const online::Opening* queue() const {
        return opening && opening<=board.openings.size()?&board.openings[opening-1]:nullptr;
    }
    bool weekly{},loaded{},busy{};
    const online::Standing* selected() const {
        return index<board.items.size()?&board.items[index]:nullptr;
    }
};
inline constexpr std::array<unsigned,9> hubRows{3,2,7,8,8,3,5,8,League::count};
struct Hub {
    HubTab tab{};
    bool advanced{},testing{};
    unsigned tier{},seasonsBack{};
    Weather surface{};
    struct Trial {
        ProvingGround rig;
        ProvingGround::Reading result{};
    };
    std::array<std::optional<Trial>,2> trials{};
    bool supportsTests() const {return tab==HubTab::dealer || tab==HubTab::workshop;}
    bool comparing() const {return testing && supportsTests();}
    unsigned previewPart() const {
        return tab==HubTab::dealer && row>=4 && row<=6?1u<<(row-4):0;
    }
    unsigned row{};
    Stable stable;
    League league;
    unsigned count() const {return hubRows[unsigned(tab)];}
    bool records() const {return tab==HubTab::cups && advanced;}
    bool adjustable() const {
        if(records()) return !stable.archive.at(row).empty();
        return (tab==HubTab::online && (row==League::times || row==League::ghost ||
            row==League::duel || row==League::available || row==League::ladder)) ||
            (tab==HubTab::school && advanced) || tab==HubTab::rules || tab==HubTab::workshop || tab==HubTab::design;
    }
    bool showroom() const {return tab==HubTab::dealer || tab==HubTab::workshop || tab==HubTab::design;}
    Event event() const {
        if(tab==HubTab::school && advanced) return {EventKind::exercise,tier*3+row};
        if(tab==HubTab::school) return {EventKind::school,row};
        if(tab==HubTab::challenges) return row?Event{EventKind::challenge,row-1}:Event{EventKind::weekly,stable.week};
        if(tab==HubTab::cups) return {row?EventKind::world:EventKind::regional,stable.championships[row].rounds};
        return {};
    }
};
enum class GaragePage { hub,cars,drivers,history,lap,create,rename,server,invitation,routes,format,settings,awards,peripherals };
enum class GarageAction {
    none,route,rule,lapCount,difficulty,lineup,done,cycleTrack,home,drivers,history,previousCar,nextCar,orbit,track,light,mode,ghost,start,resume,
    driver,add,rename,previous,next,lap,back,character,shift,space,erase,accept,settings,weather,aid,awards,career,section,item,apply,less,more,
    peripherals,axisUp,axisDown,tuning,standing,compare,changeSurface,nextMeeting,handbook,chapter,visit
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
    std::array<float,32> apex{};
    unsigned turns{};
    float length{};
};
struct GarageView {
    static constexpr unsigned driverRows=5, lapRows=5, awardRows=5;
    GaragePage page{GaragePage::cars};
    // This modal can be dismissed without moving the selection, starting
    // a race or altering the setup of a suspended weekend.
    std::optional<HubTab> guide;
    Hub hub;
    SteeringWheel* rig{};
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
    bool canResume{},teamRadio{true},storage{true},lower{},replaceName{};
    bool saving{},saveFailed{};
    unsigned firstLap{},lapCursor{},firstDriver{},driverCursor{},firstAward{},letter{};
    std::string input,message;
    float orbit{},transition{};
    // A recommendation only opens a briefing. The normal Start control
    // continues to select free play, and Resume always has priority.
    bool itinerary() const {return storage && driver.id && !canResume && !saving && !saveFailed;}
    struct Destination {HubTab tab;unsigned row;Car car;};
    Destination nextObjective() const {
        auto& s=hub.stable;
        auto& region=s.championships[0];
        auto& world=s.championships[1];
        auto series=[&](unsigned n) {
            auto model=s.car(driver.car).owned?driver.car:Car::cala;
            return Destination{HubTab::cups,n,model};
        };
        if(!s.license) return {HubTab::school,0,lessons[0].car};
        if(region.rounds<3 && (region.season==1 || region.rounds)) return series(0);
        if(s.license<lessons.size()) return {HubTab::school,s.license,lessons[s.license].car};
        if(world.rounds<3 && (world.season==1 || world.rounds)) return series(1);
        if(!s.weeklyWon) return {HubTab::challenges,0,objective({EventKind::weekly,s.week}).car};
        for(unsigned i=0;i<challenges.size();++i)
            if(!(s.challenges&(1u<<i))) return {HubTab::challenges,i+1,challenges[i].car};
        for(unsigned i=0;i<lessons.size();++i)
            if(lessons[i].grade(s.certificates[i])!=Medal::gold) return {HubTab::school,i,lessons[i].car};
        return series(1);
    }
    ProvingGround rigFor(unsigned index) const {
        auto build=session.setup;
        if(unsigned bit=hub.previewPart()) {
            if(index) build.upgrades|=bit;
            else build.upgrades&=~bit;
        } else if(!index) build={};
        return ProvingGround(driver.car,build,hub.surface);
    }
    bool testing() const {return page==GaragePage::hub && hub.comparing();}
    bool measured() const {
        auto& samples=hub.trials;
        for(unsigned i=0;i<2;++i)
            if(!samples[i] || samples[i]->rig!=rigFor(i)) return false;
        return true;
    }
    bool editing() const {
        return page==GaragePage::create || page==GaragePage::rename ||
               page==GaragePage::server || page==GaragePage::invitation;
    }
    RecordKey key() const {return {driver.id,driver.car,driver.circuit,session.weather,session.aids};}
};
}
