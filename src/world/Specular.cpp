#include "Specular.hpp"
#include "core/Math.hpp"
#include <dispatch/dispatch.h>

namespace autodromo {
namespace {
// Stratified radial samples with a golden-angle rotation. Reuse the same
// projected disk for every texel to keep neighbour differences smooth.
constexpr unsigned count=1024;
struct Disk {
    float x,y,rim;
};
std::array<Disk,count> samples() {
    std::array<Disk,count> distribution;
    for(unsigned i=0;i<count;++i) {
        double a=2.399963229728653*i;
        double r=std::sqrt((i+.5)/count);
        float x=float(r*std::cos(a));
        distribution[i]={x,float(r*std::sin(a)),std::sqrt(1-x*x)};
    }
    return distribution;
}
V2 albedo(float cosine,float roughness,const Disk* projected) {
    // Tangent-space view is (sin(theta),0,cos(theta)). Stretch the projected
    // hemisphere, sample visible GGX facets, then undo the stretch. The
    // importance PDF cancels D, leaving correlated Smith G2 / G1 as weight.
    float vx=std::sqrt(1-cosine*cosine);
    float alpha=std::max(.003f,roughness*roughness),a2=alpha*alpha;
    float sv=std::sqrt(a2+(1-a2)*cosine*cosine);
    float sx=alpha*vx/sv,sz=cosine/sv;
    float blend=.5f*(1+sz);
    V2 sum{};
    for(unsigned i=0;i<count;++i) {
        auto p=projected[i];
        float y=std::lerp(p.rim,p.y,blend);
        float z=std::sqrt(std::max(0.f,1-p.x*p.x-y*y));
        float hZ=std::max(0.f,sx*y+sz*z);
        float hX=alpha*(sx*z-sz*y);
        float invLength=1.f/std::sqrt(hZ*hZ+hX*hX+a2*p.x*p.x);
        float c=saturate((hZ*cosine+hX*vx)*invLength);
        float nl=2*c*hZ*invLength-cosine;
        if(nl<=0.f) continue;
        float sl=std::sqrt(a2+(1-a2)*nl*nl);
        float weight=nl*(cosine+sv)/(nl*sv+cosine*sl);
        float fifth=square(square(1-c))*(1-c);
        sum+=weight*V2{1-fifth,fifth};
    }
    return sum/float(count);
}
}
const SpecularTable& SpecularTable::shared() {
    // Initialised on an asset worker once, including across session changes.
    static const SpecularTable generated=[] {
        SpecularTable table;
        auto disk=samples();
        auto* points=disk.data();
        auto* out=table.texels.data();
        dispatch_apply(side,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t y){
            float rough=(float(y)+.5f)/side;
            for(unsigned x=0;x<side;++x) {
                auto factors=albedo((x+.5f)/side,rough,points);
                out[y*side+x]=simd_half2{_Float16(factors.x),_Float16(factors.y)};
            }
        });
        return table;
    }();
    return generated;
}
}
