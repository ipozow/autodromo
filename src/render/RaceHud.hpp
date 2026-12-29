#pragma once
#include "Painter.hpp"

namespace autodromo::hud {
inline V4 driverColor(unsigned id) {
    auto hex=entrants[id].paint;
    return {((hex>>16)&255)/255.f,((hex>>8)&255)/255.f,(hex&255)/255.f,1.f};
}
unsigned broadcastHud(std::span<OverlayVertex>,const Atlas&,const Request&,const Track&);
unsigned serviceHud(std::span<OverlayVertex>,const Atlas&,const Request&);
unsigned duelDialog(std::span<OverlayVertex>,const Atlas&,const Request&);
void raceHud(Painter&,const Request&,float width,float height);
void mobileRaceHud(Painter&,const Request&,const phone::Layout&);
unsigned podiumHud(std::span<OverlayVertex>,const Atlas&,const Request&,const Track&);
unsigned results(std::span<OverlayVertex>,const Atlas&,const Request&,const Track&);
unsigned inspection(std::span<OverlayVertex>,const Atlas&,const Request&);
}
