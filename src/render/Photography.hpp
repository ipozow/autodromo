#pragma once
#include "core/Math.hpp"
#include <array>

namespace autodromo {
struct Request;
struct FrameData;
class Track;

// A paused TV shot. The original camera and both race clocks belong to
// playback. The photograph never seeks, edits or steps the recording.
struct Photo {
    enum Control : unsigned { orbit, elevation, range, lens, aperture, focus, exposure,
                              tilt, horizontalShift, verticalShift, warmth, shutter, controls };
    struct Dial {
        const char* label;
        const char* format;
        float min,max,step;
    };
    static constexpr Dial dials[controls]{
        {"Órbita","%+.0f°",-180,180,1},
        {"Elevación","%+.1f°",-10,82,.5f},
        {"Distancia","%.1f m",3,66,.1f},
        {"Objetivo","%.0f mm",16,220,1},
        {"Apertura","f / %.1f",1.2f,22,.1f},
        {"Desplazar foco","%+.2f m",-3.f,15,.05f},
        {"Exposición","%+.1f EV",-2.5f,2.5f,.1f},
        {"Inclinación","%+.1f°",-40,40,.5f},
        {"Encuadre X","%+.0f %%",-60,60,1},
        {"Encuadre Y","%+.0f %%",-60,60,1},
        {"Temperatura","%+.0f",-40,40,1},
        {"Obturador","1 / %.0f",0,7,1}
    };
    enum class Result { none, saved, error };
    static constexpr unsigned samples=49;
    static constexpr unsigned speeds[]{0,2000,1000,500,250,125,60,30};
    std::array<float,controls> value{};
    unsigned selected{},preset{},width{},height{},sample{};
    float hold{},metres{},plane{};
    unsigned originDriver{};
    V3 origin{};
    bool pit{};
    bool active{},ready{},hidden{},thirds{},requested{};
    Result result{};
    std::array<char,88> file{};
    void reset(unsigned shot=0);
    void select(int step);
    void adjust(unsigned dial,float amount);
    void advance(unsigned w,unsigned h,int keys,float seconds);
    bool busy() const {return active && (sample<=samples || requested);}
    unsigned denominator() const {return speeds[unsigned(std::round(value[shutter]))];}
    double cursor(double time,double duration) const;
    bool sameTake(const struct VideoFrame&) const;
    void compose(Request&,const Track&);
    // A new pupil position on each draw. The projection offsets keep
    // every ray through a given focus-plane point coincident.
    void project(FrameData&,V3 eye,V3 target,float time) const;
};
}
