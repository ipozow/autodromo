#pragma once
#ifndef __METAL_VERSION__
#include "core/Math.hpp"
namespace autodromo {
#endif

// Geometry of a single bead on a pane or body panel. All distances
// are fractions of one grid cell. Rotate the grid without rotating the
// direction of travel. Keep a margin for the longest stretched radius.
namespace droplet {
#ifdef __METAL_VERSION__
using Point=metal::float2;
#else
using Point=V2;
inline Point fract(Point p) {return p-Point{std::floor(p.x),std::floor(p.y)};}
inline float fract(float a) {return a-std::floor(a);}
#endif
inline Point grid(Point point) {
    return Point{.918997f*point.x+.394264f*point.y,.918997f*point.y-.394264f*point.x};
}
inline Point surface(Point q) {
    return Point{.918997f*q.x-.394264f*q.y,.918997f*q.y+.394264f*q.x};
}
struct Shape {
    Point center;
    float radius,compression;
};
inline Shape bead(float seed,float cycle) {
    float family=fract(seed*71.7f);
    float radius=.052f+.184f*family*(.45f+.55f*family);
    float travel=.026f+.18f*family;
    Point down=grid(Point{0,-travel});
    Point jitter=2.f*fract(seed*Point{17.1f,173.f})-1.f;
    Point room=Point{.48f,.48f}-1.24f*radius+.5f*down;
    return {down*(cycle*cycle-.5f)-jitter*room,radius,1.f-.19f*cycle};
}
}

#ifndef __METAL_VERSION__
}
#endif
