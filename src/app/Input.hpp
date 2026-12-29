#pragma once
#include "sim/SteeringInput.hpp"
#include <array>
#include <cstdint>

namespace autodromo {
enum class Key : std::uint8_t {
    up,down,left,right,reverse,handbrake,camera,lookBack,reset,pause,hud,details,mute,low,medium,high,efficient,
    ghost,track,mode,confirm,times,replay,inset,light,garage,drivers,add,erase,settings,inspect,adaptive,downshift,upshift,clutch,pit,career,count
};
enum class KeySource { standard, arrows };
enum class Button : std::uint8_t { a,b,x,y,menu,leftShoulder,rightShoulder,up,down,left,right,count };
enum class Panel { driving,pause,times,replay,garage,manual,photo,film };

constexpr DriveKey drivingKey(Key key,KeySource source) {
    const bool arrow=source==KeySource::arrows;
    switch(key) {
        case Key::up:return arrow?DriveKey::up:DriveKey::w;
        case Key::down:return arrow?DriveKey::down:DriveKey::s;
        case Key::left:return arrow?DriveKey::left:DriveKey::a;
        case Key::right:return arrow?DriveKey::right:DriveKey::d;
        default:return DriveKey::count;
    }
}

constexpr Key binding(Button button,Panel panel) {
    constexpr Key layout[][unsigned(Button::count)]={
        {Key::handbrake,Key::reverse,Key::times,Key::ghost,Key::pause,Key::lookBack,Key::camera,
         Key::replay,Key::details,Key::reset,Key::inset},
        {Key::confirm,Key::pause,Key::times,Key::ghost,Key::pause,Key::mode,Key::light,
         Key::inset,Key::inspect,Key::left,Key::right},
        {Key::handbrake,Key::times,Key::track,Key::ghost,Key::pause,Key::track,Key::confirm,
         Key::up,Key::down,Key::left,Key::right},
        {Key::handbrake,Key::times,Key::details,Key::ghost,Key::pause,Key::details,Key::camera,
         Key::up,Key::down,Key::left,Key::right},
        {Key::confirm,Key::pause,Key::times,Key::mode,Key::garage,Key::track,Key::light,
         Key::up,Key::down,Key::left,Key::right},
        {Key::handbrake,Key::reverse,Key::clutch,Key::camera,Key::pause,Key::downshift,Key::upshift,
         Key::replay,Key::details,Key::reset,Key::inset},
        {Key::confirm,Key::inspect,Key::hud,Key::reset,Key::lookBack,Key::inset,Key::camera,
         Key::up,Key::down,Key::left,Key::right},
        {Key::confirm,Key::pause,Key::handbrake,Key::reset,Key::pause,Key::details,Key::camera,
         Key::up,Key::down,Key::left,Key::right}
    };
    return layout[unsigned(panel)][unsigned(button)];
}

// Latch the action on press. The same A button means handbrake, confirm
// or play, and the visible panel can change before the release arrives.
class Input {
    std::array<bool,unsigned(Key::count)> keyboard_{};
    std::array<bool,unsigned(Key::right)+1> arrows_{};
    std::array<Key,unsigned(Button::count)> buttons_{};
    bool keyHeld(Key key) const {
        auto i=unsigned(key);
        return keyboard_[i] || (i<arrows_.size() && arrows_[i]);
    }
public:
    Input(){clearPad();}
    void clearPad(){buttons_.fill(Key::count);}
    void clear(){keyboard_={};arrows_={};clearPad();}
    bool pressed(Key key) const {
        if(keyHeld(key)) return true;
        for(auto k:buttons_) if(k==key) return true;
        return false;
    }
    Key change(Key key,bool down,KeySource source=KeySource::standard) {
        auto i=unsigned(key);
        auto& physical=source==KeySource::arrows && i<arrows_.size()?arrows_[i]:keyboard_[i];
        const bool trigger=down && !keyHeld(key);
        physical=down;
        return trigger?key:Key::count;
    }
    Key change(Button button,bool down,Panel panel) {
        auto& target=buttons_[unsigned(button)];
        if(!down) target=Key::count;
        else if(target==Key::count) return target=binding(button,panel);
        return Key::count;
    }
};
}
