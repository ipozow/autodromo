#include "Check.hpp"
#include "render/Renderer.hpp"
#include "render/Device.hpp"
#include "sim/LapRun.hpp"
#include <cstdio>

using namespace autodromo;
namespace {
using Image=std::vector<std::byte>;
unsigned changed(const Image& first,const Image& last,unsigned width,phone::Box rect,float scale) {
    unsigned count=0;
    for(unsigned y=unsigned(rect.y*scale);y<unsigned((rect.y+rect.h)*scale);++y)
        for(unsigned x=unsigned(rect.x*scale);x<unsigned((rect.x+rect.w)*scale);++x) {
            auto p=4*(width*y+x);
            CHECK(p+3<first.size() && last.size()==first.size());
            int diff=0;
            for(int i=0;i<3;++i) diff+=std::abs(int(first[p+i])-int(last[p+i]));
            if(diff>36) ++count;
        }
    return count;
}
}
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    CHECK(gpu);
    Track track(Circuit::panorama,argv[1]);
    Renderer renderer(gpu.get(),track,argv[1],0,1);
    Request r;
    r.width=2532;
    r.height=1170;
    r.touch.screen={844,390,47,0,47,21};
    r.touch.motion=true;
    r.scale=.67f;
    r.preferMSL=true;
    r.hints=false;
    r.performance=false;
    auto capture=[&](const Request& req,const char* name) {
        renderer.draw(req);
        Image pixels(req.width*req.height*4);
        renderer.copyFrame(pixels,4*req.width);
        if(argc==3 && name) renderer.saveFrame(std::filesystem::path(argv[2])/name);
        return pixels;
    };
    LapRun run(track);
    run.seek(2,108.57,true);
    auto update=[&](bool completed) {
        r.trial=run.trial.read(GhostMode::previous,completed);
        r.pose=run.car.state();
        r.trail=run.wake();
        r.time=float(run.ticks)/240;
    };
    update(false);
    CHECK(showCorner(r));
    auto idle=capture(r,nullptr);
    r.touch.throttle=.83f;
    r.touch.brake=.45f;
    r.touch.steer=.44f;
    auto driven=capture(r,"multitouch.png");
    phone::Layout layout(r.touch.screen,phone::Page::drive);
    for(auto k:{phone::Action::throttle,phone::Action::brake,phone::Action::steer}) {
        auto box=layout.box(k);
        CHECK(changed(idle,driven,r.width,box,3)>500);
    }
    if(argc==3) {
        r.touch.throttle=r.pose.throttle;
        r.touch.brake=r.pose.brake;
        r.touch.steer=run.car.benchmarkInput().steer;
        capture(r,"driving.png");
    }
    r.paused=true;
    auto menu=capture(r,"pause.png");
    CHECK(changed(driven,menu,r.width,{180,60,440,240},3)>300000);
    run.seek(0,92,true);
    update(true);
    CHECK(r.trial.completed && r.trial.corner==23);
    r.sheet=true;
    r.selectedTurn=14;
    auto sheet=capture(r,"timing.png");
    auto clip=run.trial.review(GhostMode::previous,true,14,4.8,true);
    CHECK(clip);
    auto req=turnView(r,*clip,track,Camera::trackside,false);
    auto review=capture(req,"replay.png");
    CHECK(changed(sheet,review,r.width,{180,60,440,240},3)>180000);
    renderer.drain();
    std::puts("iPhone layout at 2532 x 1170, touch response, lap two, pause, splits and replay passed");
}
