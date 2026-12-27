#pragma once
#ifndef __METAL_VERSION__
#include "core/Math.hpp"
namespace autodromo {
#endif
namespace bladePath {
#ifdef __METAL_VERSION__
using Point=metal::float3;
using Arc=metal::float2;
#else
using Point=V3;
using Arc=V2;
using std::abs;
using std::atan2;
using std::sqrt;
using std::max;
#endif
// Inverse of windscreen::pose. Project onto the plane normal to the axle
// so every point of the curved rubber travels at the same angular speed.
// Returns distance from the axle (metres), then sweep from rest (radians).
inline Arc sweep(Point p,bool tall) {
    p.x=abs(p.x)-.060024f;
    p.y-=.73958933f;
    p.z+=1.013f;
    // Axes follow windscreen::axis. Mirroring the canopy lets both blades
    // use the same inverse transform.
    float x=tall?.999891f*p.x-.010939f*p.y+.009955f*p.z:
                 .999968f*p.x-.006369f*p.y+.004809f*p.z;
    float y=tall?.673041f*p.y+.739605f*p.z:.602551f*p.y+.798081f*p.z;
    float r=sqrt(x*x+y*y);
    float u=1.f/max(r,.077f);
    // Least squares fit to r * atan2(y,x) on windscreen::blade at
    // t = 0, .01, ... 1. Basis for the arc length is r^-3 through r^2.
    // world.assets checks the distance to the actual 14 blade segments.
    float rest=tall?.11086468f+.11935365f*r+
                    u*(.05078583f+u*(.00506934f+u*(-.0005464772f+u*.00002783884f))):
                    .10740204f+.12181253f*r+
                    u*(.05060899f+u*(.00546555f+u*(-.0005979870f+u*.00003055769f)));
    return Arc{r,atan2(y,x)-rest};
}
}
namespace glazing {
// Local metres on a curved pane. A positive slope fits the windscreen,
// but would compress both beads and fracture radii on a rear window.
// Each rear axis bisects the steepest and shallowest tangents between
// the roof and the trailing seal. Both are unit length to four decimals.
inline bladePath::Arc paneCoordinates(bladePath::Point p,bool side,bool rear,bool tall) {
    if(side) return {p.z,p.y-.91f};
    if(rear) {
        float h=p.y-1.05f, z=p.z-1.05f;
        return {p.x,tall?.87167f*z-.49009f*h:.90542f*z-.42451f*h};
    }
    return {p.x,.575f*(p.y-.74f)+.818f*(p.z+1.013f)};
}
}
#ifndef __METAL_VERSION__
}
#endif
