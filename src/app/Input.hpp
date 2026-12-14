#pragma once
#include <array>
#include <cstdint>

namespace autodromo {
enum class Key : std::uint8_t {
    up,down,left,right,reverse,handbrake,camera,lookBack,reset,pause,hud,details,mute,low,medium,high,efficient,
    ghost,track,mode,confirm,times,replay,inset,light,garage,drivers,add,erase,count
};
enum class Button : std::uint8_t { a,b,x,y,menu,leftShoulder,rightShoulder,up,down,left,right,count };
enum class Panel { driving,pause,times,replay,garage };

constexpr Key binding(Button button,Panel panel) {
    constexpr Key layout[][unsigned(Button::count)]={
        {Key::handbrake,Key::reverse,Key::times,Key::ghost,Key::pause,Key::lookBack,Key::camera,
         Key::replay,Key::details,Key::reset,Key::inset},
        {Key::confirm,Key::pause,Key::times,Key::ghost,Key::pause,Key::mode,Key::light,
         Key::inset,Key::mode,Key::left,Key::right},
        {Key::handbrake,Key::times,Key::track,Key::ghost,Key::pause,Key::track,Key::count,
         Key::up,Key::down,Key::left,Key::right},
        {Key::handbrake,Key::times,Key::details,Key::ghost,Key::pause,Key::details,Key::camera,
         Key::up,Key::down,Key::left,Key::right},
        {Key::confirm,Key::pause,Key::times,Key::mode,Key::garage,Key::track,Key::light,
         Key::up,Key::down,Key::left,Key::right}
    };
    return layout[unsigned(panel)][unsigned(button)];
}

// Latch the action on press. The same A button means handbrake, confirm
// or play, and the visible panel can change before the release arrives.
class Input {
    std::array<bool,unsigned(Key::count)> keyboard_{};
    std::array<Key,unsigned(Button::count)> buttons_{};
public:
    Input(){clearPad();}
    void clearPad(){buttons_.fill(Key::count);}
    void clear(){keyboard_.fill(false);clearPad();}
    bool pressed(Key key) const {
        if(keyboard_[unsigned(key)]) return true;
        for(auto k:buttons_) if(k==key) return true;
        return false;
    }
    Key change(Key key,bool down) {
        const bool trigger=down && !keyboard_[unsigned(key)];
        keyboard_[unsigned(key)]=down;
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
