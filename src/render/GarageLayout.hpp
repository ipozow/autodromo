#pragma once
#include "GarageView.hpp"
#include <string_view>

namespace autodromo {
inline constexpr std::array<std::string_view,40> keyCaps{
    "1","2","3","4","5","6","7","8","9","0",
    "Q","W","E","R","T","Y","U","I","O","P",
    "A","S","D","F","G","H","J","K","L","Ñ",
    "Z","X","C","V","B","N","M","-",".","_"
};
inline constexpr std::array<std::string_view,40> lowerCaps{
    "1","2","3","4","5","6","7","8","9","0",
    "q","w","e","r","t","y","u","i","o","p",
    "a","s","d","f","g","h","j","k","l","ñ",
    "z","x","c","v","b","n","m","-",".","_"
};
inline std::string_view editorKey(const GarageView& m,unsigned i) {
    if(m.page==GaragePage::server) {
        if(i==29) return ":";
        if(i==39) return "/";
        return lowerCaps[i];
    }
    return (m.lower?lowerCaps:keyCaps)[i];
}
inline constexpr std::array<GarageAction,4> lastRow{
    GarageAction::shift,GarageAction::space,GarageAction::erase,GarageAction::accept
};
struct ResultsLayout : GarageCanvas {
    phone::Box home,retry,inspect{},podium{};
    ResultsLayout(unsigned width,unsigned height,phone::Screen screen={})
        :GarageCanvas(width,height,screen) {
        float cx=x+.5f*w,cy=y+.5f*h;
        home={cx-439,cy+207,255,82};
        inspect={cx-167,cy+207,334,82};
        retry={cx+184,cy+207,255,82};
        podium={cx-91,cy-295,182,40};
    }
};
struct InspectionLayout : GarageCanvas {
    phone::Box back,orbit;
    float panelX{},top{};
    InspectionLayout(unsigned width,unsigned height):GarageCanvas(width,height) {
        panelX=x+w-375;
        top=y+.5f*h-312;
        back={x+34,top+558,246,62};
        orbit={x,top+78,w-385,466};
    }
};
struct GarageLayout : GarageCanvas {
    using Box=phone::Box;
    struct Control {GarageHit hit; Box area;};
    struct Roster {
        unsigned cursor{},first{},visible{};
        float step{};
    } roster;
    std::array<Control,50> controls{};
    unsigned count{};
    float bar{},foot{};
    GarageLayout(const GarageView& menu,unsigned width,unsigned height,phone::Screen screen={})
        :GarageCanvas(width,height,screen) {
        using enum GarageAction;
        const float m=38,mid=w*.493f;
        bar=y+82;
        foot=y+h-144;
        auto addBox=[&](GarageAction a,float dx,float dy,float dxw,float dyh,unsigned id=0) {
            controls[count++]={{a,id},{x+dx,y+dy,dxw,dyh}};
        };
        if(menu.guide) {
            float step=(h-221)/hubTitles.size();
            for(unsigned i=0;i<hubTitles.size();++i) addBox(chapter,m,104+i*step,298,step-3,i);
            addBox(back,m,h-92,208,58);
            addBox(visit,w-m-303,h-105,303,73);
            return;
        }
        if(menu.page==GaragePage::invitation) {
            float left=w*.5f-240;
            addBox(back,left-146,30,154,67);
            float step=std::min(95.f,(h-294)/4);
            for(unsigned i=0;i<12;++i) {
                float dx=left+(i%3)*162,dy=238+(i/3)*step;
                if(i==9 || i==11) addBox(i==9?erase:accept,dx,dy,156,step-6);
                else addBox(character,dx,dy,156,step-6,i==10?9:i);
            }
            return;
        }
        if(menu.editing()) {
            float left=w*.5f-408;
            float row=(h-244)/5;
            addBox(back,left,26,152,70);
            for(unsigned i=0;i<40;++i)
                addBox(character,left+(i%10)*82,198+(i/10)*row,78,row-4,i);
            float top=198+4*row;
            addBox(shift,left,top,119,row-4);
            addBox(space,left+123,top,283,row-4);
            addBox(erase,left+410,top,160,row-4);
            addBox(accept,left+574,top,242,row-4);
            return;
        }
        if(screen) {
            constexpr GarageAction tabs[]{home,career,drivers,history,settings};
            for(unsigned i=0;i<5;++i) addBox(tabs[i],mid-278+i*111,4,111,77);
        } else {
            constexpr GarageAction tabs[]{home,career,drivers,history,awards,settings};
            for(unsigned i=0;i<6;++i) addBox(tabs[i],mid-325+i*104,4,104,77);
        }
        addBox(drivers,w-m-258,4,258,77,1);
        switch(menu.page) {
        case GaragePage::hub: {
            const float room=w-2*m,tab=room/hubTitles.size(),side=room*.374f;
            for(unsigned i=0;i<hubTitles.size();++i) addBox(section,m+i*tab,94,tab,54,i);
            if(menu.hub.tab==HubTab::workshop || menu.hub.tab==HubTab::school || menu.hub.tab==HubTab::cups) addBox(tuning,m+side-183,158,183,50);
            float step=std::min(86.f,(h-318)/menu.hub.count());
            for(unsigned i=0;i<menu.hub.count();++i) {
                float top=218+step*i;
                addBox(item,m,top,side,step-4,i);
            }
            if(menu.hub.tab==HubTab::online) {
                auto& league=menu.hub.league;
                auto& board=league.board;
                unsigned row=menu.hub.row;
                bool openings=row==League::available,ranked=row==League::ladder;
                auto size=unsigned(openings?board.openings.size():ranked?board.league.size():
                                   row<League::duel && league.loaded?board.items.size():0);
                auto cursor=openings?(league.queue()?league.opening-1:0):ranked?league.ranked:league.index;
                float rowHeight=screen?44.f:31.f;
                unsigned maxRows=unsigned(std::max(0.f,(h-520)/rowHeight));
                unsigned rows=std::min(size,maxRows);
                unsigned first=std::min(size-rows,cursor>rows/2?cursor-rows/2:0u);
                roster={cursor,first,rows,rowHeight};
                for(unsigned j=0;j<rows;++j)
                    addBox(standing,m+side+32,310+j*rowHeight,room-side-32,rowHeight,first+j);
            }
            if(menu.hub.showroom() && !menu.testing()) addBox(orbit,m+side+26,212,room-side-26,h-428);
            if(menu.hub.supportsTests()) addBox(compare,w-m-177,158,177,50);
            if(menu.testing()) addBox(changeSurface,w-m-339,158,154,50);
            addBox(back,m,h-91,172,56);
            if(menu.hub.adjustable()) {
                addBox(less,w-m-460,h-104,62,69);
                addBox(more,w-m-392,h-104,62,69);
            }
            addBox(apply,w-m-312,h-104,312,69);
            break;
        }
        case GaragePage::cars: {
            float strip=w-2*m;
            if(menu.session.timed()) addBox(ghost,m-3,h*.232f+187,296,68);
            if(menu.session.racing()) addBox(mode,m-3,h*.232f+187,296,68,1);
            addBox(previousCar,m-6,h*.688f-38,76,76);
            addBox(nextCar,m+222,h*.688f-38,76,76);
            addBox(orbit,w*.31f,84,w*.69f,h-232);
            addBox(handbook,w-m-193,100,193,55);
            if(menu.canResume) addBox(resume,w-m-236,h-237,236,74);
            else if(menu.itinerary()) addBox(nextMeeting,w-m-strip*.285f,h-230,strip*.285f,79);
            addBox(track,m,h-141,strip*.308f,106);
            addBox(light,m+strip*.308f,h-141,strip*.168f,106);
            addBox(mode,m+strip*.476f,h-141,strip*.22f,106);
            addBox(start,m+strip*.715f,h-141,strip*.285f,106);
            break;
        }
        case GaragePage::awards:
            addBox(done,w-m-245,h-108,245,70);
            if(menu.awards.total>menu.awardRows) {
                addBox(previous,w-m-487,h-107,67,68);
                addBox(next,w-m-332,h-107,67,68);
            }
            break;
        case GaragePage::peripherals: {
            float rows=(h-305)/SteeringWheel::rowCount;
            float span=(w-2*m)*.47f;
            for(unsigned i=0;i<SteeringWheel::rowCount;++i) {
                bool pair=i==SteeringWheel::lock || i==SteeringWheel::deadZone ||
                          i==SteeringWheel::brakeCurve || i==SteeringWheel::returnForce;
                if(pair) addBox(axisDown,m,167+i*rows,span-131,rows-4,i);
                addBox(axisUp,m+(pair?span-131:0),167+i*rows,pair?131:span,rows-4,i);
            }
            addBox(done,w-m-258,h-116,258,81);
            break;
        }
        case GaragePage::settings: {
            if(menu.rig) addBox(peripherals,w-m-495,h-122,220,86);
            float room=w-2*m,split=room*.424f,span=h-323;
            for(unsigned i=0;i<3;++i)
                addBox(weather,m,176+i*span/3,split,span/3-7,i);
            for(unsigned i=0;i<5;++i)
                addBox(aid,m+split+24,176+i*span/5,room-split-24,span/5-6,i);
            addBox(done,w-m-258,h-122,258,86);
            break;
        }
        case GaragePage::routes: case GaragePage::format: {
            const bool routes=menu.page==GaragePage::routes;
            float room=w-2*m,card=(room-32)/3;
            for(unsigned i=0;i<3;++i)
                addBox(routes?route:rule,m+i*(card+16),175,card,h-(routes?220:325),i);
            if(!routes && menu.session.racing()) {
                float option=(room-48)*.25f;
                addBox(lapCount,m,h-122,option,86);
                addBox(difficulty,m+option+16,h-122,option,86);
                addBox(lineup,m+2*(option+16),h-122,option,86);
                card=option;
            }
            if(routes) addBox(back,w-m-213,99,213,64);
            else addBox(done,w-m-card,h-122,card,86);
            break;
        }
        case GaragePage::drivers: {
            float list=w*.554f;
            float row=(h-283)/GarageView::driverRows;
            for(unsigned i=0;i<GarageView::driverRows && menu.firstDriver+i<menu.profiles.size();++i)
                addBox(driver,m,172+i*row,list,row-3,i);
            addBox(previous,m,h-108,76,72);
            addBox(next,m+211,h-108,76,72);
            addBox(rename,m+list-281,h-108,281,72);
            addBox(add,w*.62f,h-141,w*.38f-m,106);
            break;
        }
        case GaragePage::history: {
            float left=w-m-658;
            addBox(previousCar,left,105,74,70);
            addBox(nextCar,left+242,105,74,70);
            addBox(track,left+336,105,322,70);
            float row=(h-352)/GarageView::lapRows;
            for(unsigned i=0;i<menu.history.laps.size() && i<GarageView::lapRows;++i)
                addBox(lap,m,246+i*row,w-2*m,row-2,i);
            addBox(previous,m,h-95,72,70);
            addBox(next,m+212,h-95,72,70);
            addBox(back,w-m-249,h-95,249,70);
            break;
        }
        case GaragePage::lap:
            addBox(back,w-m-249,105,249,70);
            break;
        default: break;
        }
    }
    Box box(GarageAction a,unsigned id=0) const {
        for(unsigned i=0;i<count;++i) if(controls[i].hit==GarageHit{a,id}) return controls[i].area;
        return {};
    }
    GarageHit at(float px,float py) const {
        // Later controls (notably Resume over the stage) take priority.
        for(unsigned i=count;i>0;--i)
            if(controls[i-1].area.contains(px/scale,py/scale)) return controls[i-1].hit;
        return {};
    }
};
}
