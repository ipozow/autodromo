#include "Check.hpp"
#include "render/Renderer.hpp"
#include "render/Device.hpp"
#include "sim/LapRun.hpp"
#include <cstdio>
#include <vector>
using namespace autodromo;
namespace {
// The right fence at the entry to The Chase passes in front of a bright
// sky. Compare the output to 3x in both dimensions using the same poses,
// not a second simulation driven by the time taken to render the images.
constexpr unsigned w=864,h=486,frames=60;
using Window=std::array<float,12*5>;
using Series=std::array<Window,frames>;
Series record(MTL::Device* gpu,const Track& t,const char* root,unsigned scale) {
    LapRun run(t);
    run.seek(1,170.5,false);
    Renderer renderer(gpu,t,root,frames,4);
    Request q;
    q.width=w*scale;q.height=h*scale;
    q.hud=q.motion=q.performance=false;
    std::vector<std::byte> pixels(size_t(q.width)*q.height*4);
    Series series{};
    for(auto& light:series) {
        auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        q.pose=run.car.state();
        q.time=float(run.ticks)/FixedClock::hz;
        q.trial=run.trial.read();
        q.trail=run.wake();
        renderer.draw(q);
        renderer.copyFrame(pixels,q.width*4);
        // Per-block green signal after display mapping. Each output block
        // spans exactly 10 x 8 pixels at the lower resolution.
        for(unsigned z=0;z<light.size();++z) {
            int x0=(736+z%12*10)*scale, y0=(118+z/12*8)*scale;
            unsigned sum=0;
            for(unsigned y=0;y<8*scale;++y) for(unsigned x=0;x<10*scale;++x)
                sum+=unsigned(pixels[((y+y0)*q.width+x+x0)*4+1]);
            light[z]=sum/(80.f*scale*scale);
        }
        for(unsigned i=0;i<FixedClock::hz/60;++i) run.step();
    }
    renderer.drain();
    CHECK(renderer.metrics().latest.wireBatches>0);
    return series;
}
void compare(const Series& lo,const Series& hi) {
    double bias=0,rmse=0,motion=0;
    unsigned n=0;
    for(unsigned t=1;t<frames;++t) for(int i=0;i<60;++i) {
        if(hi[t][i]<120 || hi[t-1][i]<120) continue; // sky through the net
        double err=lo[t][i]-hi[t][i];
        double prev=lo[t-1][i]-hi[t-1][i];
        bias+=err;rmse+=err*err;motion+=(err-prev)*(err-prev);++n;
    }
    CHECK(n>3000);
    double spatial=std::sqrt(rmse/n),temporal=std::sqrt(motion/n);
    std::printf("Fence | %u blocks | bias %.4f | RMSE %.4f | temporal residual %.4f\n",
                n,bias/n,spatial,temporal);
    CHECK(spatial<2.2 && temporal<1.88);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto d=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    Track t(Circuit::panorama,argv[1]);
    auto hi=record(d.get(),t,argv[1],3);
    compare(record(d.get(),t,argv[1],1),hi);
}
