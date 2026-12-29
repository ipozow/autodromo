#pragma once
#include "View.hpp"

namespace autodromo {
struct PhotoLayout {
    float scale,w,h;
    static constexpr float x=28,y=29,width=254,first=y+72,row=34;
    static constexpr float foot=first+Photo::controls*row+11;
    static constexpr float saveY=foot+52;
    PhotoLayout(unsigned pixels,unsigned lines)
        :scale(hudScale(pixels,lines)),w(pixels/scale),h(lines/scale){}
    bool button(float px,float py) const {
        return px>=w-184 && px<=w-32 && py>=124 && py<=162;
    }
};
}
