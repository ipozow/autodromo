#pragma once
#include "core/Math.hpp"
#include "render/Frame.h"
#include <memory>
#include <span>
#include <stdexcept>

namespace autodromo {
// Build once with the track. Camera motion, reverse views and replay
// scrubbing cannot change which lights are considered at a world point.
// The boundary test includes a complete cell, even at oblique angles.
inline std::unique_ptr<CircuitLights> lightingGrid(std::span<const TrackLamp> lamps) {
    if(lamps.size()>LampLimit) throw std::length_error("Demasiadas luminarias");
    auto data=std::make_unique<CircuitLights>();
    auto& g=*data;
    if(lamps.empty()) return data;
    V2 lo=lamps[0].position.xz,hi=lo;
    for(auto& item:lamps) {
        auto p=item.position;
        if(!(p.w>0 && p.w<=square(40.f))) throw std::invalid_argument("Alcance de luminaria inválido");
        float radius=std::sqrt(p.w);
        lo=simd_min(lo,p.xz-radius);
        hi=simd_max(hi,p.xz+radius);
    }
    constexpr int n=LightingSide;
    float cell=std::max(14.f,simd_reduce_max(hi-lo)/float(n-2));
    lo-=cell;
    g.domain={lo.x,lo.y,1.f/cell,float(lamps.size())};
    auto visit=[&](V4 lamp,auto fn) {
        auto center=lamp.xz-lo;
        auto r=std::sqrt(lamp.w);
        auto a=(center-r)/cell,b=(center+r)/cell;
        for(int y=int(a.y);y<=int(b.y);++y) for(int x=int(a.x);x<=int(b.x);++x) {
            V2 start{cell*x,cell*y};
            V2 nearest=simd_clamp(center,start,start+cell);
            if(simd_distance_squared(nearest,center)<=lamp.w)
                fn(g.tiles[y*n+x]);
        }
    };
    for(auto& item:lamps) visit(item.position,[](LightingTile& tile){++tile.count;});
    unsigned total=0;
    for(auto& tile:g.tiles) {
        tile.first=total;
        total+=tile.count;
        tile.count=0;
    }
    if(total>LampLinks) throw std::length_error("Demasiadas celdas de iluminación");
    for(unsigned i=0;i<lamps.size();++i) {
        g.lamps[i]=lamps[i];
        visit(lamps[i].position,[&](LightingTile& tile){g.links[tile.first+tile.count++]=i;});
    }
    return data;
}
static_assert(sizeof(TrackLamp)==48 && sizeof(LightingTile)==8);
}
