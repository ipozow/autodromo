#pragma once
#include "sim/Rehearsal.hpp"

namespace autodromo {
// All dimensions in HUD units. The chart adds a right wing to the
// debrief. Both buttons stay below the text in the original left panel.
struct DrillLayout {
    bool chart;
    float center,top,width;
    DrillLayout(float w,float h,const DrillView& d)
        :chart(d.done() && d.trace && w>=920 && h>=490),
         center(.5f*w-(chart?157:0)),top(.5f*h-146),width(chart?854:540) {}
    enum Action { none, retry, leave };
    Action hit(float x,float y) const {
        if(x<center-270 || x>=center+270 || y<top+242 || y>=top+292) return none;
        return x<center?retry:leave;
    }
};
}
