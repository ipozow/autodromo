#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace autodromo::phone {
// Core Motion reports gravity in device coordinates, independent of UIKit.
// A clockwise turn rotates the projected gravity vector counterclockwise
// in both landscape orientations. Ignore flat poses and stale samples.
class Wheel {
    double x_{},y_{},stamp_{-1};
    float output_{};
    bool centered_{};
public:
    void reset() { *this=Wheel{}; }
    bool update(double x,double y,double stamp,double now) {
        if(!std::isfinite(stamp) || !std::isfinite(now) || stamp<stamp_ ||
           stamp>now+.02 || now-stamp>.2 || !std::isfinite(x) || !std::isfinite(y) ||
           std::hypot(x,y)<.30) return false;
        // A half turn can leave UIKit's landscape bounds and insets unchanged.
        // Recenter only well beyond full lock, in the opposite landscape pose.
        if(centered_ && std::abs(x)>=std::abs(y) &&
           x_*x+y_*y < -.75*std::hypot(x_,y_)*std::hypot(x,y)) centered_=false;
        if(!centered_) {
            if(std::abs(x)<std::abs(y)) return false;
            centered_=true;
            x_=x;
            y_=y;
        }
        stamp_=stamp;
        constexpr double deadZone=1.25, fullLock=30.0; // degrees from calibrated center
        const double angle=std::atan2(x_*y-y_*x,x_*x+y_*y)*180/std::numbers::pi;
        const double t=std::clamp((std::abs(angle)-deadZone)/(fullLock-deadZone),0.,1.);
        // Blend linear input with smoothstep for fine corrections at center
        // and a stronger response through the middle of the turn.
        const double steering=std::lerp(t,t*t*(3-2*t),.35);
        output_=float(std::copysign(steering,angle));
        return true;
    }
    float value() const { return output_; }
};

enum class Page { drive, pause, times, replay, broadcast };
struct DrivingLayout {
    bool paddles{},clutch{},pit{},service{};
};
enum class Action : std::uint8_t {
    none, throttle, brake, steer, reverse, handbrake, pause, center, camera,
    times, replay, reset, mute, track, mode, light, ghost, quality, confirm,
    previous, next, play, switchLap, gain, loss, charts, back, forward, inset, stats,
    clutch, downshift, upshift, pit, timeline, practiceTurn
};
struct Box {
    float x{},y{},w{},h{};
    bool contains(float px,float py) const {return px>=x && py>=y && px<x+w && py<y+h;}
};
struct Screen {
    float width{},height{},left{},top{},right{},bottom{}; // UIKit points
    explicit operator bool() const {return width>0 && height>0;}
};
struct State {
    Screen screen;
    float throttle{},brake{},steer{},clutch{};
    int shift{};
    bool motion{},manual{},limited{},stats{};
    unsigned quality{3}; // 3 selects a GPU-budgeted scale
};
struct Layout {
    float left,top,w,h;
    explicit Layout(Screen s):left(s.left+6),top(s.top+5),
        w(s.width-left-s.right-6),h(s.height-top-s.bottom-10) {}
    struct Item {Action action; Box box;};
    std::array<Item,18> items{};
    unsigned count{};
    Layout(Screen s,Page page,DrivingLayout controls={}):Layout(s) {
        using enum Action;
        auto add=[&](Action k,float x,float y,float a,float b) {
            items[count++]={k,{left+x,top+y,a,b}};
        };
        float c=w*.5f;
        if(page==Page::drive) {
            if(controls.service) {
                add(pause,w-53,0,53,47);
                return;
            }
            float side=std::min(174.f,(w-192)*.5f);
            add(times,0,0,side,51);
            add(replay,w-side,0,side,51);
            add(camera,c-83,0,49,44);
            add(center,c-30,0,60,44);
            add(pause,c+34,0,49,44);
            float pedal=std::min(91.f,.138f*w),height=std::min(138.f,h*.42f);
            add(brake,0,h-height,pedal,height);
            add(throttle,w-pedal,h-height,pedal,height);
            add(reverse,pedal+7,h-47,51,47);
            add(handbrake,w-pedal-58,h-47,51,47);
            float half=std::min(123.f,c-pedal-71);
            add(steer,c-half,h-47,2*half,47);
            if(controls.paddles) {
                add(upshift,w-pedal-58,h-98,51,45);
                if(controls.clutch) {
                    add(downshift,w-pedal-58,h-149,51,45);
                    add(clutch,pedal+7,h-149,51,96);
                } else add(downshift,pedal+7,h-98,51,45);
            }
            if(controls.pit) add(pit,0,56,110,44);
        } else if(page==Page::broadcast) {
            add(timeline,0,h-95,w,44);
            constexpr Action buttons[]{switchLap,ghost,next,camera,charts,play,pause};
            float col=(w+4)/7;
            for(unsigned i=0;i<7;i++) add(buttons[i],i*col,h-47,col-4,47);
        } else if(page==Page::pause) {
            constexpr Action cells[]={track,light,mode,ghost,quality,inset,mute,stats,reset};
            float span=std::min(w,620.f),col=(span-12)/3;
            float row=std::clamp((h-49)/5.f,42.f,57.f);
            float y=h-row*5;
            for(unsigned i=0;i<9;i++)
                add(cells[i],c-span/2+(i%3)*(col+6),y+(i/3)*row,col,row-4);
            add(times,c-span/2,y+3*row,col,row-4);
            add(center,c-span/2+col+6,y+3*row,col,row-4);
            add(camera,c-span/2+2*(col+6),y+3*row,col,row-4);
            add(confirm,c-span/2,h-row,span*.5f-3,row-3);
            add(pause,c+3,h-row,span*.5f-3,row-3);
        } else {
            constexpr Action timing[]{previous,next,gain,loss,switchLap,ghost,play,practiceTurn,pause};
            constexpr Action review[]{back,forward,play,camera,charts,ghost,times,practiceTurn,pause};
            float col=w/9;
            for(unsigned i=0;i<9;i++)
                add(page==Page::times?timing[i]:review[i],col*i,h-45,col-3,45);
        }
    }
    Action hit(float x,float y) const {
        for(unsigned i=0;i<count;++i) if(items[i].box.contains(x,y)) return items[i].action;
        return Action::none;
    }
    Box box(Action action) const {
        for(unsigned i=0;i<count;++i) if(items[i].action==action) return items[i].box;
        return {};
    }
};

// A finger owns the pedal it pressed until lift or cancellation. Dragging
// across the screen never changes a brake press into an accelerator press.
class Contacts {
    struct Finger {std::uintptr_t id{}; Action action{}; Box box{}; float amount{};};
    std::array<Finger,8> fingers_{};
public:
    bool held(Action action) const {
        for(auto& f:fingers_) if(f.id && f.action==action) return true;
        return false;
    }
    float value(Action action) const {
        for(auto& f:fingers_) if(f.id && f.action==action) return f.amount;
        return 0;
    }
    void clear() { fingers_={};pending_={}; }
    // UIKit may deliver both sides of a short tap before a display callback.
    // Remember one press, including clutch depth on that very touch.
    struct Pulse {
        int shift{};
        float clutch{};
        bool pit{};
    };
private:
    Pulse pending_{};
public:
    Pulse poll() {
        auto sample=pending_;
        pending_={};
        if(!sample.shift) sample.shift=int(held(Action::upshift))-int(held(Action::downshift));
        sample.clutch=std::max(sample.clutch,value(Action::clutch));
        sample.pit|=held(Action::pit);
        return sample;
    }
    void move(std::uintptr_t id,float x,float y) {
        for(auto& f:fingers_) if(id && f.id==id) {
            const auto b=f.box;
            if(f.action==Action::steer) f.amount=std::clamp((x-b.x)*2/b.w-1,-1.f,1.f);
            else f.amount=std::clamp((b.y+b.h-y)/(b.h*.82f),0.f,1.f);
        }
    }
    Action begin(std::uintptr_t id,const Layout& layout,float x,float y) {
        auto action=layout.hit(x,y);
        if(!id || action==Action::none || held(action)) return Action::none;
        for(auto& f:fingers_) if(f.id==id) return Action::none;
        for(auto& f:fingers_) if(!f.id) {
            f={id,action,layout.box(action),0};
            move(id,x,y);
            if(action==Action::upshift || action==Action::downshift) {
                pending_.shift=action==Action::upshift?1:-1;
                pending_.clutch=value(Action::clutch);
            }
            if(action==Action::pit) pending_.pit=true;
            return action;
        }
        return Action::none;
    }
    Action end(std::uintptr_t id) {
        for(auto& f:fingers_) if(id && f.id==id) {
            auto was=f.action;
            f={};
            return was;
        }
        return Action::none;
    }
};

inline float renderScale(unsigned quality,bool limited) {
    constexpr float scales[]={.55f,.67f,.80f};
    return limited?scales[0]:scales[quality<3?quality:1];
}
}
