#pragma once
#include "Check.hpp"
#include "render/Renderer.hpp"
#include "sim/Vehicle.hpp"

namespace autodromo {
// Compare the same pose with the terrain test on and off. Alternate the
// order to cover all in-flight slots, including an unchanged light probe.
inline void checkTerrain(Renderer& renderer,const Track& track) {
    unsigned count=std::getenv("AUTODROMO_TERRAIN_SWEEP")?480:12;
    Vehicle car(track);
    Request r;
    r.width=960;
    r.height=540;
    r.selected=track.id();
    r.hud=r.motion=r.performance=false;
    std::vector<std::byte> baseline(r.width*r.height*4),filtered(baseline.size());
    unsigned long long total=0,less=0;
    unsigned affected=0,changed=0,identical=0;
    for(unsigned i=0;i<count;++i) {
        auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        float distance=track.length()*float(i)/float(count);
        car.reset(distance,(int(i%5)-2)*1.42f);
        r.pose=car.state();
        r.time=5.71f+.13f*i;
        r.camera=i%4==0?Camera::cabin:i%4==1?Camera::chase:i%4==2?Camera::quarter:Camera::nose;
        r.session.weather=Weather(i%3);
        auto measure=[&](bool only) {
            r.frustumOnly=only;
            renderer.draw(r);
            renderer.copyFrame(only?baseline:filtered,r.width*4);
            return renderer.metrics().latest.triangles;
        };
        auto first=measure(i%2==0),second=measure(i%2!=0);
        auto before=i%2==0?first:second,after=i%2==0?second:first;
        CHECK(before>=after);
        total+=before;
        less+=before-after;
        affected+=before>after;
        if(filtered==baseline) ++identical;
        else {
            unsigned errors=0;
            for(std::size_t j=0;j<filtered.size();++j)
                errors+=std::abs(int(filtered[j])-int(baseline[j]))>2;
            std::printf("Terrain at %.1f m | %u channels outside rounding tolerance\n",distance,errors);
            changed+=errors;
        }
    }
    std::printf("Terrain %s | %u/%u culled, %llu of %llu triangles skipped, %u exact, %u channels out of tolerance\n",
                track.name(),affected,count,less,total,identical,changed);
    CHECK(affected && less>total/1000 && !changed);
}
}
