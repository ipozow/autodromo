#include "Check.hpp"
#include "render/Renderer.hpp"
#include "render/Device.hpp"
#include "render/Spatial.hpp"
#include "render/Coverage.hpp"
#include "FrameChecks.hpp"
#include <cstdlib>
#include <cstdio>
#include <thread>
using namespace autodromo;
namespace {
void lights(Renderer& renderer,const Track& track) {
    Vehicle car(track);
    Request r;
    r.width=1280;r.height=800;r.hud=false;r.motion=false;
    auto pixels=[&](Pose p){
        r.pose=p;
        renderer.draw(r);
        std::vector<std::byte> bgra(4*r.width*r.height);
        renderer.copyFrame(bgra,r.width*4);
        return bgra;
    };
    auto pose=car.state();
    auto regular=pixels(pose);
    pose.brake=.03f;
    CHECK(regular==pixels(pose));
    pose.brake=.05f;
    auto lightTouch=pixels(pose);
    pose.brake=1;
    auto brake=pixels(pose);
    CHECK(lightTouch==brake);
    pose.brake=0;
    pose.gear=-1;
    auto reverse=pixels(pose);
    unsigned stops=0,whites=0;
    for(unsigned y=525;y<670;++y) for(unsigned x=427;x<853;++x) {
        unsigned i=(y*r.width+x)*4;
        stops+=int(brake[i+2])-int(regular[i+2])>80 && int(brake[i])<80;
        whites+=int(reverse[i])-int(regular[i])>90 && int(reverse[i+1])>160 && int(reverse[i+2])>160;
    }
    std::printf("Rear lights: %u red stop pixels and %u white reverse pixels\n",stops,whites);
    CHECK(stops>180 && whites>30);
    pose.gear=1;
    pose.damage.rear=1;
    auto crushed=pixels(pose);
    // The rear window has two fracture origins. Repeating an unchanged
    // pose must not alter either line width between in-flight slots.
    auto steady=pixels(pose);
    pose.brake=1;
    auto damagedBrake=pixels(pose);
    pose.gear=-1;
    auto damagedBoth=pixels(pose);
    // A few edge samples on deformed geometry can differ by two sRGB
    // levels between identical submissions. No emitter may light up.
    for(auto image:{&steady,&damagedBrake,&damagedBoth}) {
        unsigned changes=0;
        int peak=0;
        for(unsigned i=0;i<crushed.size();++i) {
            int d=std::abs(int((*image)[i])-int(crushed[i]));
            changes+=d!=0;
            peak=std::max(peak,d);
        }
        std::printf("Crushed lamps: %u channel changes, peak %d/255\n",changes,peak);
        CHECK(peak<=4 && changes<64);
    }
    bool rejected=false;
    try {renderer.copyFrame(regular,r.width*4-1);}
    catch(const std::runtime_error&) {rejected=true;}
    CHECK(rejected);
    // A lamp has to be bright when seen from ahead, and must not emit
    // backwards through the fender in the bonnet view on the same stretch.
    for(int i=0;i<12*FixedClock::hz;++i) car.step(car.benchmarkInput());
    r.camera=Camera::front;
    r.time=12;
    auto front=pixels(car.state());
    for(int i=0;i<4*FixedClock::hz;++i) car.step(car.benchmarkInput());
    r.camera=Camera::nose;
    r.time=16;
    auto bonnet=pixels(car.state());
    auto whiteCount=[&](const auto& image,unsigned x0,unsigned x1,unsigned y0,unsigned y1) {
        unsigned count=0;
        for(unsigned y=y0;y<y1;++y) for(unsigned x=x0;x<x1;++x) {
            auto i=(y*r.width+x)*4;
            count+=int(image[i])>234 && int(image[i+1])>234 && int(image[i+2])>234;
        }
        return count;
    };
    auto left=whiteCount(front,420,640,525,668);
    auto right=whiteCount(front,640,915,525,668);
    auto glare=whiteCount(bonnet,60,1220,527,735);
    std::printf("Headlamps L %u R %u | bonnet glare %u\n",left,right,glare);
    CHECK(left>190 && right>190 && glare<32);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    try {
        auto device=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        auto caps=queryDevice(device.get());
        caps.print();
        Track circuit;
        Vehicle car(circuit);
        auto world=buildScenery(circuit,argv[1]);
        CameraBounds culler(world,groupCoverage(world));
        // Compare the GPU count to the exact camera geometry. Allow only
        // plane comparisons within 2 mm of the clip boundary to round either way.
        std::array<std::pair<unsigned,unsigned>,15> visibility{};
        Renderer renderer(device.get(),circuit,argv[1],16);
        Request r;
        r.width=1440; r.height=900;
        auto last=Clock::now();
        for(int i=0;i<15;++i) {
            auto framePool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
            auto now=Clock::now();
            r.intervalMs=milliseconds(last,now);
            last=now;
            if(i==13) for(unsigned tick=0;tick<1397;++tick) car.step(car.benchmarkInput());
            r.pose=car.state();
            r.camera=i<12?Camera(i/3):Camera::chase;
            r.details=i==4;
            if(i==8) {r.scale=.8f; r.useFX=false;}
            if(i==9) {r.scale=.67f; r.useFX=true;}
            if(i==10) {r.width=1176;r.height=728;}
            if(i==12) {r.width=1440;r.height=900;}
            if(i>=13) {r.camera=Camera::quarter;r.scale=1;r.motion=i==14;r.time=5.82f;}
            r.paused=i==11;
            auto expected=makeFrame(r,Atmosphere{.sun=unit(V3{1,1,0})},V3{},r.width,r.height,circuit,car.contact().segment);
            for(const auto& box:culler.ranges) {
                auto& b=box.source;
                float range=simd_distance(xyz(b.sphere),xyz(expected.eyeTime));
                float margin=std::min(range-b.minDistance,b.maxDistance-range);
                for(auto plane:expected.planes)
                    margin=std::min(margin,simd_dot(plane,box.center)+simd_dot(simd_abs(plane),box.extent));
                visibility[i].first+=margin>.002f;
                visibility[i].second+=margin>=-.002f;
            }
            renderer.draw(r);
            if(i==2) renderer.saveFrame("chase.png");
            if(i==4) renderer.saveFrame("cabin.png");
            if(i==7) renderer.saveFrame("quarter.png");
            if(i==10) renderer.saveFrame("nose.png");
            if(i==11) renderer.saveFrame("pause.png");
            if(i==12) renderer.saveFrame("scaled.png");
            if(i==13) renderer.saveFrame("fast.png");
            if(i==14) renderer.saveFrame("motion.png");
        }
        renderer.drain();
        auto& stats=renderer.metrics();
        stats.summary(1);
        CHECK(stats.log.size()==15);
        for(unsigned i=0;i<stats.log.size();++i) {
            auto& frame=stats.log[i];
            CHECK(frame.id==i+1 && frame.visibleBatches>0 && frame.visibleBatches<culler.ranges.size());
            CHECK(frame.visibleBatches>=visibility[i].first && frame.visibleBatches<=visibility[i].second);
            CHECK(frame.triangles>frame.mainTriangles && frame.mainTriangles>80000);
            CHECK(frame.width<=frame.outputWidth && frame.cpuMs>0);
        }
        CHECK(stats.log[8].width==1152 && !stats.log[8].metalFX);
        CHECK(stats.log[4].rearBatches>0 && stats.log[2].rearBatches==0);
        CHECK(stats.log[4].worldDraws==9 && stats.log[4].mirrorViews==2);
        CHECK(stats.log[2].worldDraws==3 && !stats.log[2].mirrorViews);
        CHECK(stats.log[12].width==965 && stats.log[12].height==603);
        const char* debug=std::getenv("MTL_DEBUG_LAYER");
        bool validating=debug && std::strcmp(debug,"1")==0;
        CHECK(stats.log[12].metalFX==(caps.spatial && !validating));
        CHECK(!stats.log[13].motion && stats.log[14].motion && stats.log[14].kmh>115);
        CHECK(stats.log[13].station==stats.log[14].station);
        frame_checks::verify();
        lights(renderer,circuit);
        if(!validating && caps.spatial) {
#ifdef AUTODROMO_METAL3
            auto compiler=device;
#else
            NS::Error* err=nullptr;
            auto desc=NS::TransferPtr(MTL4::CompilerDescriptor::alloc()->init());
            auto compiler=adopt(device->newCompiler(desc.get(),&err),"Test compiler",err);
#endif
            SpatialCache<3> cache;
            auto get=[&](unsigned slot,unsigned side) {
                return cache.acquire(device.get(),compiler.get(),{side,800,1818,1122},slot,false);
            };
            CHECK(!get(0,1256)); // another resize may supersede this request
            auto deadline=Clock::now()+std::chrono::seconds(10);
            while(!get(0,1296) && Clock::now()<deadline) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            for(unsigned i=0;i<3;++i) {
                auto* scaler=get(i,1296);
                CHECK(scaler && scaler->inputWidth()==1296 && scaler->outputHeight()==1122);
            }
            cache.clear();
        }
    } catch(const std::exception& e) {
        std::fprintf(stderr,"Render test: %s\n",e.what());
        return 2;
    }
}
