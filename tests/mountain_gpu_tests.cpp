#include "Check.hpp"
#include "FrameChecks.hpp"
#include "TerrainChecks.hpp"
#include "render/Renderer.hpp"
#include "render/PassTimer.hpp"
#include "render/Device.hpp"
#include "sim/LapRun.hpp"
#include "world/Scenery.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace autodromo;
namespace {
using Pixels=std::vector<std::byte>;
struct Images {
    Renderer& renderer;
    Pixels capture(const Request& req,const char* name=nullptr) const {
        auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        renderer.draw(req);
        Pixels pixels(req.width*req.height*4);
        renderer.copyFrame(pixels,req.width*4);
        if(name) {
            renderer.saveFrame(name);
            frame_checks::Image check(name,req.width,req.height);
        }
        return pixels;
    }
};
// Compare graph strokes in the final sRGB output to a box integration of
// the identical HUD at 3x in both dimensions. Keep characters out of the ROI.
void strokeError(const Images& images,Request request) {
    constexpr unsigned w=1104,h=690,r=3;
    request.width=w; request.height=h;
    request.motion=false;
    request.scale=1;
    auto low=images.capture(request);
    request.width*=r; request.height*=r;
    auto high=images.capture(request);
    double sum=0,err=0;
    unsigned n=0;
    auto region=[&](unsigned x0,unsigned y0,unsigned width,unsigned height) {
        for(unsigned y=y0;y<y0+height;++y) for(unsigned x=x0;x<x0+width;++x) {
            for(unsigned channel=0;channel<3;++channel) {
                unsigned total=0;
                for(unsigned j=0;j<r;++j) for(unsigned i=0;i<r;++i)
                    total+=unsigned(high[((y*r+j)*w*r+x*r+i)*4+channel]);
                double d=unsigned(low[(y*w+x)*4+channel])-double(total)/(r*r);
                sum+=std::abs(d);
                err+=d*d;
                ++n;
            }
        }
    };
    region(42,375,264,95);
    region(96,205,210,58);
    for(int row=0;row<4;++row) region(861,219+66*row,202,33);
    std::printf("Overlay | %u RGB | MAE %.4f | RMSE %.4f\n",n,sum/n,std::sqrt(err/n));
    CHECK(sum/n<1.6 && std::sqrt(err/n)<6.5);
}
unsigned cyanAdded(const Pixels& a,const Pixels& b) {
    CHECK(a.size()==b.size());
    unsigned changed=0;
    for(std::size_t i=0;i<a.size();i+=4) {
        int blue=int(a[i]),green=int(a[i+1]),red=int(a[i+2]);
        changed+=blue>red+28 && green>red+19 && blue>int(b[i])+18;
    }
    return changed;
}
// Keep the car inside the space between telemetry plots. The reference
// may leave the frame on a large time gap, as in a real trackside pan.
void framing(const Request& playback,const Track& track,const Atmosphere& sun) {
    auto req=playback;
    req.hud=true;
    for(auto size:{V2{800,600},V2{1280,800},V2{1920,1080},V2{2560,1080}}) {
        req.width=unsigned(size.x); req.height=unsigned(size.y);
        auto frame=makeFrame(req,sun,V3{0,0,0},req.width,req.height,track);
        auto scale=hudScale(req.width,req.height);
        auto check=[&](M4 body) {
            auto model=frame.vp*body;
            for(float x:{-1.05f,1.05f}) for(float y:{.01f,1.36f})
                for(float z:{-2.35f,2.36f}) {
                    auto p=model*V4{x,y,z,1};
                    CHECK(p.w>0.f);
                    float u=(.5f+.5f*p.x/p.w)*size.x;
                    float v=(.5f-.5f*p.y/p.w)*size.y;
                    CHECK(u>reviewLeft*scale && u<size.x-reviewRight*scale);
                    CHECK(v>0 && v<size.y-reviewBottom*scale);
                }
        };
        check(frame.model[Body]);
        if(req.trial.hasGhost && simd_distance(req.pose.position,req.trial.ghost.position)<5.f) {
            auto ref=ghostFrame(frame,req.trial.ghost,true);
            if(ref) check(ref->model[Body]);
        }
    }
}
// A track camera can be mathematically in front of the car and still be
// behind a wall, a branch or a bridge in the actual depth buffer.
void reviewAll(const Track& track,LapRun& run,const Images& camera) {
    Request base;
    base.width=512; base.height=288;
    base.performance=false;
    base.hud=false;
    const bool save=std::getenv("AUTODROMO_PROOFS")!=nullptr;
    unsigned worst=~0u;
    for(unsigned turn=1;turn<=track.turns().size();++turn) {
        auto clip=run.trial.review(GhostMode::previous,true,turn,0);
        CHECK(clip);
        double duration=clip->clip.turnTime;
        std::printf("C%02u | red body area",turn);
        unsigned frame=0;
        for(double fraction:{.05,.5,.95}) {
            double position=clip->clip.leadIn+duration*fraction;
            clip=run.trial.review(GhostMode::previous,true,turn,position,true);
            CHECK(clip && clip->clip.turn==turn);
            auto shot=turnView(base,*clip,track,Camera::trackside,true);
            CHECK(shot.clip.trace && std::abs(shot.clip.trace->gap.back()-shot.trial.cornerDelta)<1.e-5);
            framing(shot,track,Atmosphere{.sun=unit(V3{1,1,0})});
            char target[64];
            std::snprintf(target,sizeof(target),"angle-%02u-%u.png",turn,frame++);
            auto pixels=camera.capture(shot,save?target:nullptr);
            unsigned count=0;
            for(unsigned y=base.height/4;y<base.height*3/4;++y)
                for(unsigned x=base.width/4;x<base.width*3/4;++x) {
                    auto idx=(y*base.width+x)*4;
                    int b=int(pixels[idx]),g=int(pixels[idx+1]),r=int(pixels[idx+2]);
                    count+=r>70 && r>g*1.6 && r>b*1.75;
                }
            std::printf(" %u",count);
            worst=std::min(worst,count);
        }
        std::puts("");
    }
    CHECK(worst>100);
}
void tyreEffects(const Track& track,const Images& camera) {
    for(bool gravel:{false,true}) {
        LapRun run(track,-106.f,false);
        if(gravel) run.car.reset(5180.f,10.5f);
        unsigned steps=gravel?927:1098;
        for(unsigned i=0;i<steps;++i) {
            bool lock=!gravel && i>=915;
            run.step({lock?0.f:1.f,0,lock && i<1040?.34f:0.f,false,lock});
            if(!gravel && i==850) CHECK(!run.wake());
        }
        Request req;
        req.width=1280;req.height=800;
        req.hud=req.performance=false;
        req.pose=run.car.state();
        req.time=run.ticks*FixedClock::period;
        req.trail=run.wake();
        CHECK(req.trail);
        std::array<TireTrail::Segment,TireTrail::maxSegments> segments;
        unsigned count=req.trail->encode(segments);
        CHECK(count>30);
        for(unsigned i=0;i<count;++i) {
            CHECK((segments[i].b.w<0)==gravel);
            CHECK(segments[i].stamp.x>=0 && segments[i].stamp.x<2.01f);
        }
        auto wake=camera.capture(req,gravel?"bathurst-gravel.png":"bathurst-slide.png");
        auto triangles=camera.renderer.metrics().latest.mainTriangles;
        req.trail.reset();
        auto clean=camera.capture(req);
        CHECK(triangles==camera.renderer.metrics().latest.mainTriangles+4*count);
        unsigned visible=0;
        for(std::size_t i=0;i<clean.size();i+=4)
            visible+=std::abs(int(wake[i+2])-int(clean[i+2]))>4;
        std::printf("Tyre effects %s | %u segments, %u affected pixels\n",gravel?"gravel":"slide",count,visible);
        CHECK(visible>300);
    }
}
void lowSun(MTL::Device* device,const Track& track,const char* resources) {
    Request req;
    req.width=1104;
    req.height=690;
    req.performance=req.hud=false;
    LapRun run(track);
    req.pose=run.car.state();
    req.trial=run.trial.read();
    for(auto light:{Light::afternoon,Light::sunset}) {
        Renderer renderer(device,track,resources,4,4,light);
        Images camera{renderer};
        auto pixels=camera.capture(req,light==Light::sunset?"bathurst-sunset.png":"bathurst-afternoon.png");
        CHECK(renderer.metrics().latest.light==unsigned(light));
        if(light==Light::sunset) {
            // Unpainted strip in direct sun, between the left and right grid
            // boxes. A constant lookup depth at all PCF taps produced visible
            // bands here (mean row jump >4 on a 0-255 green scale).
            auto green=[&](int x,int y) {return int(pixels[(req.width*y+x)*4+1]);};
            double intensity=0,jump=0,previous=0;
            for(int y=270;y<317;++y) {
                double row=0;
                for(int x=540;x<592;++x) row+=green(x,y)/52.;
                if(y>270) jump+=std::abs(previous-row);
                intensity+=row;
                previous=row;
            }
            std::printf("Sunset road mean %.2f, row variation %.2f\n",intensity/47,jump/46);
            CHECK(intensity/47>157 && intensity/47<236 && jump/46<3);
            // Adjacent patches under the gantry, in direct sun, and under the
            // car's shadow. Average instead of sampling an asphalt particle.
            auto strip=[&](int x) {
                unsigned total=0;
                for(int y=378;y<386;++y)
                    for(int dx=0;dx<15;++dx) total+=green(x+dx,y);
                return total/120.;
            };
            CHECK(strip(235)+59<strip(355) && strip(415)+59<strip(355));
        }
    }
}

void localLight(const Track& track,Renderer& renderer) {
    Vehicle car(track);
    Request req;
    req.width=704;req.height=440;
    req.hud=req.motion=false;
    auto measure=[&](float station) {
        car.reset(station);
        req.pose=car.state();
        renderer.draw(req);
        auto sample=renderer.readIrradiance();
        for(auto& c:sample.coefficient) for(int i=0;i<4;++i) CHECK(std::isfinite(c[i]));
        auto up=xyz(probeLight(sample,V4{0,1,0,0}));
        auto down=xyz(probeLight(sample,V4{0,-1,0,0}));
        std::printf("Probe %5.1fm | top %.4f %.4f %.4f bottom %.4f %.4f %.4f\n",
            station,up.x,up.y,up.z,down.x,down.y,down.z);
        CHECK(simd_reduce_min(up)>0 && simd_reduce_min(down)>0);
        return up;
    };
    auto covered=measure(0),exposed=measure(29);
    auto straight=measure(911);
    CHECK(covered.z<exposed.z && exposed.z<straight.z);
    CHECK(simd_length(covered-exposed)>.002f);
    CHECK(simd_length(covered-straight)>.002f);
    // The same scene is deterministic through all three in-flight slots,
    // including the cached probe path when the car does not move.
    for(int i=0;i<5;++i) CHECK(simd_distance(exposed,measure(29))<.00001f);
}
// Use the actual sign quads as sampling windows. A valid mesh with a tree,
// gantry or hut between a board and the driver is still a bad approach.
void boards(const Track& track,const Images& camera,const std::filesystem::path& assets) {
    struct Marker { V3 topLeft,right,down; float station; unsigned bend,metres; };
    std::vector<Marker> markers;
    {
        auto scene=buildScenery(track,assets);
        auto& vertices=scene.mesh.vertices;
        for(size_t i=0;i<vertices.size();++i) {
            if(vertices[i].tag!=DistanceBoard) continue;
            CHECK(i+3<vertices.size() && vertices[i+3].tag==DistanceBoard);
            V3 a=vertices[i].position(),u=vertices[i+1].position()-a,v=vertices[i+3].position()-a;
            auto here=track.project(horizontal(a+.5f*(u+v))).road.distance;
            unsigned metres=50*(1+unsigned(vertices[i].u));
            unsigned bend=0;
            for(auto& corner:track.turns()) {
                ++bend;
                if(std::abs(corner.apex-metres-here)<1.f) {
                    markers.push_back({a,u,v,here,bend,metres});
                    break;
                }
            }
            i+=3;
        }
    }
    CHECK(markers.size()==30);
    Request req;
    req.width=1024;req.height=640;
    req.performance=req.motion=req.hud=false;
    Vehicle car(track);
    unsigned failures=0;
    for(auto& sign:markers) for(float distance:{35.f,48.f}) for(auto lens:{Camera::chase,Camera::cabin}) {
        car.reset(sign.station-distance);
        req.pose=car.state();
        req.camera=lens;
        auto frame=makeFrame(req,Atmosphere{.sun=unit(V3{1,1,0})},V3{0,0,0},req.width,req.height,track);
        auto pixels=camera.capture(req);
        unsigned paper=0,ink=0,samples=0;
        for(unsigned j=0;j<12;++j) for(unsigned i=0;i<18;++i) {
            auto point=sign.topLeft+sign.right*((i+1)/19.f)+sign.down*((j+1)/13.f);
            auto clip=frame.vp*vec4(point,1);
            int x=int((.5f+.5f*clip.x/clip.w)*req.width),y=int((.5f-.5f*clip.y/clip.w)*req.height);
            if(clip.w<=0 || x<0 || y<0 || unsigned(x)>=req.width || unsigned(y)>=req.height) continue;
            auto p=pixels.data()+(y*req.width+x)*4;
            auto brightness=(unsigned(p[0])+2*unsigned(p[1])+unsigned(p[2]))/4;
            paper+=brightness>124;
            ink+=brightness<74;
            ++samples;
        }
        bool visible=samples==216 && paper>82 && ink>5;
        if(!visible || std::getenv("AUTODROMO_PROOFS")) {
            char name[64];
            std::snprintf(name,sizeof(name),"board-%02u-%03u-%u-%u.png",sign.bend,sign.metres,unsigned(lens),unsigned(distance));
            camera.renderer.saveFrame(name);
            std::printf("%s paper %u dark %u total %u\n",name,paper,ink,samples);
        }
        failures+=!visible;
    }
    CHECK(!failures);
}
void check(const Track& track,Renderer& r) {
    Images camera{r};
    Request req;
    req.width=1280; req.height=800;
    req.performance=false;
    LapRun run(track);
    auto snapshot=[&] {
        req.pose=run.car.state();
        req.trial=run.trial.read();
        req.time=run.ticks*float(FixedClock::period);
    };
    snapshot();
    camera.capture(req,"bathurst-start.png");
    req.paused=true;
    req.selected=track.id();
    camera.capture(req,"bathurst-pause.png");
    req.padHints=true;
    camera.capture(req,"bathurst-pad-menu.png");
    req.padHints=false;
    req.paused=false;
    req.hud=false;
    run.seek(2,10.4,true);
    snapshot();
    CHECK(req.trial.lap==2 && req.trial.hasGhost && req.trial.delta>.18);
    for(auto lens:{Camera::cabin,Camera::chase,Camera::nose}) {
        req.camera=lens;
        req.motion=lens!=Camera::nose;
        req.trial=run.trial.read();
        auto seen=camera.capture(req,lens==Camera::cabin?"bathurst-follow.png":nullptr);
        CHECK(r.metrics().latest.ghostDraw);
        req.trial=run.trial.read(GhostMode::hidden);
        auto absent=camera.capture(req);
        CHECK(!r.metrics().latest.ghostDraw);
        auto extra=cyanAdded(seen,absent);
        std::printf("Ghost %u | cyan pixels %u\n",unsigned(lens),extra);
        CHECK(extra>900);
    }
    // A reference at the same position must not block the player's sight.
    req.trial=run.trial.read();
    req.trial.ghost=req.pose;
    auto overlapping=camera.capture(req);
    CHECK(!r.metrics().latest.ghostDraw);
    req.trial.hasGhost=false;
    CHECK(camera.capture(req)==overlapping);
    req.hud=true;
    req.motion=true;
    req.camera=Camera::chase;
    for(int i=0;i<98*FixedClock::hz;++i) run.step();
    snapshot();
    CHECK(req.trial.last>0 && req.trial.sector==1 && req.trial.corner==12);
    CHECK(req.trial.cornerDelta<-.005 && req.trial.delta>0);
    CHECK(req.trial.inset);
    req.profileGPU=true;
    auto chase=camera.capture(req,"bathurst-esses.png");
    const auto live=r.metrics().latest;
    CHECK(live.worldDraws==6 && live.insetBatches>0 && !live.rearBatches);
    CHECK(live.ghostDraw && live.insetTurn==12 && live.insetGhost && live.insetTime>0 && live.stages[PassTimer::inset-1]>0);
    req.autoReplay=false;
    auto noInset=camera.capture(req);
    CHECK(!r.metrics().latest.insetTurn && !r.metrics().latest.stages[PassTimer::inset-1] && r.metrics().latest.ghostDraw);
    CHECK(live.mainTriangles==r.metrics().latest.mainTriangles && live.triangles>r.metrics().latest.triangles);
    // Compositing a replay cannot change the live frame underneath the overlay.
    unsigned changed=0;
    for(unsigned j=0;j<chase.size();j+=4) {
        unsigned x=(j/4)%req.width,y=(j/4)/req.width;
        if(!std::memcmp(chase.data()+j,noInset.data()+j,4)) continue;
        CHECK(x>=975 && x<1252 && y>=130 && y<300);
        ++changed;
    }
    CHECK(changed>29000);
    req.autoReplay=true;
    req.camera=Camera::cabin;
    auto withCabinInset=camera.capture(req,"bathurst-inset-cabin.png");
    CHECK(r.metrics().latest.stages[PassTimer::mirror-1]>0 && r.metrics().latest.stages[PassTimer::inset-1]>0 && r.metrics().latest.insetGhost);
    CHECK(r.metrics().latest.mirrorViews==2);
    CHECK(r.metrics().latest.worldDraws==12 && r.metrics().latest.insetBatches && r.metrics().latest.rearBatches);
    // The mirror occupies part of the usual right-hand inset area. Protect
    // the whole view outside the new upper central rectangle.
    req.autoReplay=false;
    auto withoutCabinInset=camera.capture(req);
    req.autoReplay=true;
    unsigned affected=0;
    for(unsigned j=0;j<withCabinInset.size();j+=4) {
        if(!std::memcmp(withCabinInset.data()+j,withoutCabinInset.data()+j,4)) continue;
        unsigned x=(j/4)%req.width,y=(j/4)/req.width;
        CHECK(x>=502 && x<778 && y>=18 && y<182);
        ++affected;
    }
    CHECK(affected>29000);
    std::printf("Windshield inset | %u changed pixels, none on mirror\n",affected);
    // The in-car display is part of the model, not a HUD sprite. With all
    // UI off, changing only the delta must light the LCD in the correct hue.
    Request cabin=req;
    cabin.hud=cabin.bloom=cabin.profileGPU=false;
    auto losing=camera.capture(cabin,"bathurst-clock.png");
    cabin.trial.delta=-cabin.trial.delta;
    auto gaining=camera.capture(cabin);
    unsigned reclassified=0;
    for(unsigned i=0;i<losing.size();i+=4) {
        auto red=[](auto& pixels,unsigned k){return int(pixels[k+2])-int(pixels[k+1]);};
        if(red(losing,i)>35 && red(gaining,i)<-35) ++reclassified;
    }
    CHECK(reclassified>350);
    req.camera=Camera::chase;
    req.profileGPU=false;
    req.details=true;req.muted=true;req.performance=true;req.scale=.67f;
    auto debug=camera.capture(req,"bathurst-instruments.png");
    CHECK(chase!=debug && !r.metrics().latest.insetTurn);
    req.details=false;req.muted=false;req.performance=false;req.scale=1;
    req.paused=true;req.sheet=true;
    auto timing=camera.capture(req,"bathurst-times.png");
    CHECK(timing!=chase);
    req.paused=false;req.sheet=false;
    req.hud=false;
    // The mirror must replay a car behind, independently of the main frustum.
    LapRun faster(track);
    faster.seek(2,1.57);
    req.pose=faster.car.state(); req.time=faster.ticks*float(FixedClock::period);
    req.camera=Camera::cabin;
    req.trial=faster.trial.read();
    CHECK(req.trial.hasGhost && req.trial.distance>req.trial.ghostDistance+5);
    auto rear=camera.capture(req,"bathurst-mirror.png");
    CHECK(!r.metrics().latest.ghostDraw && r.metrics().latest.ghostMirror);
    req.trial=faster.trial.read(GhostMode::hidden);
    auto noRear=camera.capture(req);
    CHECK(!r.metrics().latest.ghostMirror);
    auto mirror=cyanAdded(rear,noRear);
    std::printf("Mirror | cyan pixels %u\n",mirror);
    CHECK(mirror>15);
    // If the player crosses the line faster, their previous lap is behind.
    // The optional rear-view panel has its own view even in chase camera.
    req.camera=Camera::chase;
    req.trial=faster.trial.read();
    req.hud=true;
    CHECK(rearOverlay(req)>.9f);
    auto inset=camera.capture(req,"bathurst-ahead.png");
    CHECK(r.metrics().latest.ghostMirror);
    req.trial.ghost.position=req.pose.position;
    auto empty=camera.capture(req);
    CHECK(!r.metrics().latest.ghostMirror);
    CHECK(cyanAdded(inset,empty)>50);
    req.hud=false;
    req.trial=faster.trial.read();
    CHECK(rearOverlay(req)==0);
    camera.capture(req);
    CHECK(!r.metrics().latest.ghostMirror);
    req.camera=Camera::front;
    req.trial=faster.trial.read();
    auto lookBack=camera.capture(req);
    CHECK(r.metrics().latest.ghostDraw);
    req.trial=faster.trial.read(GhostMode::hidden);
    CHECK(cyanAdded(lookBack,camera.capture(req))>30);
    for(int i=0;i<92*FixedClock::hz;++i) run.step();
    req.hud=true;
    req.trial=run.trial.read(GhostMode::previous,true);
    CHECK(req.trial.completed && req.trial.lap==2 && req.trial.corner==23);
    req.paused=req.sheet=true;
    req.selectedTurn=14;
    camera.capture(req,"bathurst-result.png");
    auto clip=run.trial.review(GhostMode::previous,true,14,4.8);
    CHECK(clip && clip->timing.hasGhost);
    auto view=turnView(req,*clip,track,Camera::trackside,false);
    auto analysis=camera.capture(view,"bathurst-review.png");
    auto annotated=run.trial.review(GhostMode::previous,true,14,4.8,true);
    CHECK(annotated && annotated->clip.trace);
    auto detailed=turnView(req,*annotated,track,Camera::trackside,false);
    auto graph=camera.capture(detailed,"bathurst-apex.png");
    strokeError(camera,detailed);
    // Mirror the loss curve without changing the 3D scene. Only the new
    // plot and the entry/exit split values should change.
    for(auto& delta:detailed.clip.trace->gap) delta=-delta;
    detailed.clip.trace->apexGap=-detailed.clip.trace->apexGap;
    auto reflected=camera.capture(detailed);
    unsigned chartPixels=0;
    float scale=hudScale(req.width,req.height);
    for(unsigned j=0;j<graph.size();j+=4) {
        if(!std::memcmp(graph.data()+j,reflected.data()+j,4)) continue;
        unsigned x=(j/4)%req.width,y=(j/4)/req.width;
        CHECK(x>25*scale && x<reviewLeft*scale && y>173*scale && y<340*scale);
        ++chartPixels;
    }
    CHECK(chartPixels>700);
    // Hold camera and graphs fixed while changing only the speed at the
    // apex. It belongs exclusively to the two speed rows under the plan.
    auto inPlan=detailed;
    inPlan.clip=annotated->clip;
    inPlan.clip.trace->apexKmh=173;
    inPlan.clip.trace->referenceApexKmh=170;
    auto alternateSpeed=camera.capture(inPlan);
    unsigned readings=0;
    for(unsigned j=0;j<graph.size();j+=4) {
        if(!std::memcmp(graph.data()+j,alternateSpeed.data()+j,4)) continue;
        unsigned x=(j/4)%req.width,y=(j/4)/req.width;
        CHECK(x>190*scale && x<242*scale && y>500*scale && y<550*scale);
        ++readings;
    }
    CHECK(readings>45);
    auto unmodified=turnView(req,*annotated,track,Camera::trackside,false);
    for(float scaleFactor:{.67f,.8f}) {
        unmodified.scale=inPlan.scale=scaleFactor;
        unmodified.useFX=inPlan.useFX=scaleFactor<.7f;
        auto scaled=camera.capture(unmodified);
        auto scaledChange=camera.capture(inPlan);
        auto& stats=r.metrics().latest;
        CHECK(stats.width<stats.outputWidth && stats.outputWidth==req.width);
        // The two readings have a different 3D background for each scale.
        // Subtract renders in pairs to isolate only the changed glyphs.
        unsigned common=0,strong=0,moved=0;
        auto visible=[](const Pixels& a,const Pixels& b,unsigned j) {
            for(unsigned c=0;c<3;++c)
                if(std::abs(int(a[j+c])-int(b[j+c]))>32) return true;
            return false;
        };
        for(unsigned j=0;j<graph.size();j+=4) {
            bool full=visible(graph,alternateSpeed,j);
            bool reduced=visible(scaled,scaledChange,j);
            if(full || reduced) ++strong;
            if(full && reduced) ++common;
            moved+=full!=reduced;
        }
        std::printf("HUD @ %.2f | FX %d | %u shared, %u different pixels\n",
                    scaleFactor,stats.metalFX,common,moved);
        CHECK(common>45 && common*100>=strong*97);
    }


    view.padHints=true;
    camera.capture(view,"bathurst-pad-review.png");
    view.padHints=false;
    CHECK(r.metrics().latest.ghostDraw && r.metrics().latest.motion);
    view.trial.hasGhost=false;
    CHECK(cyanAdded(analysis,camera.capture(view))>1500);
    view.clip.still=true;
    view.width=777;view.height=481;
    auto still=camera.capture(view);
    CHECK(!r.metrics().latest.motion && still==camera.capture(view));
    // A shaded side view with the brakes released may have no highlights
    // above the lens threshold. Supply a known source and isolate scatter
    // from both motion and the replay HUD.
    auto lens=view;
    lens.camera=Camera::chase;
    lens.hud=false;
    lens.pose.brake=.1f;
    auto luminous=camera.capture(lens);
    lens.bloom=false;
    auto sharp=camera.capture(lens);
    CHECK(!r.metrics().latest.bloom);
    unsigned scattered=0;
    for(unsigned i=2;i<sharp.size();i+=4)
        scattered+=int(luminous[i])>int(sharp[i])+2;
    std::printf("Brake light bloom | %u red pixels\n",scattered);
    CHECK(scattered>80);
    CHECK(camera.capture(view)==still);
    // Resolve counters only after the frame's shared event signalled and check
    // that the opt-in state never leaks into unprofiled frames.
    view.profileGPU=true;
    camera.capture(view);
    const auto timed=r.metrics().latest;
    CHECK(timed.frequency>0 && timed.stages[PassTimer::wet-1]==0 && timed.stages[PassTimer::inset-1]==0 &&
          timed.stages[PassTimer::world-1]>0 && timed.stages[PassTimer::bloom-1]>0 && timed.stages[PassTimer::composite-1]>0);
    view.profileGPU=false;
    camera.capture(view);
    CHECK(r.metrics().latest.frequency==0);
    reviewAll(track,run,camera);
    tyreEffects(track,camera);
    req.paused=req.sheet=req.hud=false;
    req.camera=Camera::chase;
    req.trial={};
    for(float d:{795.f,1816.f,3250.f,3960.f,5430.f,6050.f}) {
        run.car.reset(d);
        req.pose=run.car.state();
        camera.capture(req);
        const auto& s=r.metrics().latest;
        CHECK(s.circuit==unsigned(Circuit::panorama) && s.length==track.length());
        CHECK(std::abs(s.station-d)<.005f && std::abs(s.roadHeight-track.at(d).height)<.01f);
        CHECK(s.visibleBatches>5 && s.mainTriangles>120000 && s.gpuMs>0);
    }
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    try {
        auto device=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        Track course(Circuit::panorama,argv[1]);
        lowSun(device.get(),course,argv[1]);
        Renderer renderer(device.get(),course,argv[1],48);
        localLight(course,renderer);
        check(course,renderer);
        boards(course,Images{renderer},argv[1]);
        checkTerrain(renderer,course);
    } catch(const std::exception& ex) {
        std::fprintf(stderr,"%s\n",ex.what());
        return 1;
    }
}
