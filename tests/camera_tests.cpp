#include "Check.hpp"
#include "render/View.hpp"
#include "render/CornerPlan.hpp"
#include "render/DriverRig.hpp"
#include "render/Windscreen.hpp"
#include "sim/LapRun.hpp"
#include "../shaders/Damage.h"
#include <cstdio>
#include <string_view>
using namespace autodromo;
static void closeLight(const Track& track) {
    Request req;
    req.camera=Camera::cabin;
    req.race.phase=RacePhase::racing;
    Vehicle car(track);
    car.reset(0);
    req.pose=car.state();
    Atmosphere source{.sun=unit(V3{1,.74f,0}),.direct={4.2f,3.7f,3.1f},.diffuse={1.7f,1.9f,2.6f}};
    float previous=100;
    for(auto weather:{Weather::dry,Weather::rain,Weather::storm}) {
        req.session.weather=weather;
        auto f=makeFrame(req,source,{},1920,1080,track,car.contact().segment);
        float energy=simd_length(xyz(f.direct));
        CHECK(energy<previous && simd_reduce_min(xyz(f.sky))>0);
        CHECK((energy>0)==(weather!=Weather::storm));
        CHECK(directSun(f.conditions.x)==(energy>0));
        previous=energy;
    }
    req.session.weather=Weather::rain;
    double relativeArea=0;
    unsigned projections=0;
    for(float distance=0;distance<track.length();distance+=89.f) {
        car.reset(distance);
        req.pose=car.state();
        req.race.opponents[0]=req.pose;
        req.race.opponents[0].brake=.06f;
        req.race.opponents[1].damage.front=1.f;
        req.race.opponents[2].damage.rear=1.f;
        for(unsigned k=0;k<16;++k) {
            Atmosphere sky{.sun=unit(V3{.64f,.09f+.05f*k,.72f})};
            req.pose.heading+=pi/8;
            auto f=makeFrame(req,sky,{},1920,1080,track,car.contact().segment);
            // Reconstruct the shader's coefficients on both light-space axes.
            auto rows=simd_transpose(f.carLightVP);
            auto rx=xyz(rows.columns[0]),ry=xyz(rows.columns[1]);
            float dx=1.f/simd_length(rx),dy=1.f/simd_length(ry);
            float limit=float(CarSunRadiusCM)*.01f;
            CHECK(dx>.90f && dy>.90f && std::max(dx,dy)<limit+.0001f);
            CHECK(std::abs(simd_dot(rx,ry))<.0001f);
            CHECK(std::abs(dx-f.carSunFilter.x)<.0001f && std::abs(dy-f.carSunFilter.y)<.0001f);
            CHECK(f.carSunFilter.z>0 && f.carSunFilter.w>0);
            relativeArea+=dx*dy/(limit*limit);
            ++projections;
            CHECK(f.lamps[0].z==1 && f.lamps[1].w>f.lamps[0].w);
            CHECK(f.lamps[2].z==0 && f.lamps[3].w==0);
            // The body, roof and outboard mirrors stay within the small
            // solar map at every heading. A sudden steering reversal or
            // change of camera must not shift the receiver out of bounds.
            for(float x:{-1.06f,1.06f}) for(float z:{-2.34f,2.34f}) for(float y:{.03f,1.32f}) {
                auto sample=f.carLightVP*(f.model[Body]*V4{x,y,z,1});
                CHECK(std::abs(sample.x)<1 && std::abs(sample.y)<1);
                CHECK(sample.z>0 && sample.z<1);
            }
            for(float side:{-1.f,1.f}) for(auto point:{V4{1.165f*side,.99f,-.43f,1},
                    V4{.90f*side,.118f,-2.451f,1},V4{1.04f*side,1.22f,2.39f,1},
                    V4{.69f*side,1.489f,.15f,1}}) {
                auto q=f.carLightVP*(f.model[Body]*point);
                CHECK(std::max(std::abs(q.x),std::abs(q.y))<.999f && q.z>0 && q.z<1);
            }
        }
    }
    std::printf("Car shadow | %s | %u projections | %.2f%% mean texel area\n",
                track.name(),projections,100.*relativeArea/projections);
    CHECK(relativeArea/projections<.80);
}
static void driverMotion(const Track& track,const Atmosphere& sun) {
    Request r;
    r.width=3440;
    r.height=1440;
    r.camera=Camera::cabin;
    Vehicle car(track);
    CHECK(simd_length(pilot::headTravel(0,0))==0);
    CHECK(pilot::headTravel(-.01f,0).z<0 && pilot::headTravel(0,.02f).x<0);
    auto axis=[](const FrameData& f){return unit(xyz(simd_transpose(f.vp).columns[3]));};
    for(float station=0;station<track.length();station+=217.f) {
        car.reset(station);
        r.pose=car.state();
        for(auto model:cars) for(int k=0;k<24;++k) {
            r.car=model;
            r.pose.roll=.039f*std::sin(tau*k/24.f);
            r.pose.pitch=.019f*std::cos(tau*k/24.f);
            r.pose.yawRate=.5f*std::sin(tau*k/24.f);
            auto shift=pilot::headTravel(r.pose.pitch,r.pose.roll);
            CHECK(simd_length(shift)<.0101f && shift.y<=0 && shift.y>-.00025f);
            auto f=makeFrame(r,sun,{},r.width,r.height,track);
            const auto& body=f.model[Body];
            V3 eye=xyz(f.eyeTime);
            CHECK(simd_distance(eye,xyz(body*vec4(pilot::eye+shift,1)))<.0003f);
            CHECK(simd_distance(xyz(f.model[Helmet]*vec4(pilot::helmet,1)),
                                xyz(body*vec4(pilot::helmet+shift,1)))<.0005f);
            // Lateral weight transfer moves the eye without steering the view.
            CHECK(std::abs(simd_dot(axis(f),xz(rightOf(direction(r.pose.heading)))))<.0001f);
            auto verify=[&](const FrameData& lens,V3 center,V3 normal) {
                V3 incident=unit(xyz(body*vec4(center,1))-eye);
                V3 n=unit(xyz(body*vec4(normal,0)));
                auto expected=incident-2*simd_dot(n,incident)*n;
                CHECK(simd_distance(expected,axis(lens))<.0008f);
            };
            verify(mirrorFrame(f),pilot::mirror,pilot::mirrorNormal());
            for(bool left:{true,false}) {
                auto door=doorMirror(f,left);
                CHECK(door);
                float s=left?-1.f:1.f;
                V3 center{s*1.032f,model==Car::cala?.76f+.134f*1.205f:.894f,-.494f};
                V3 rear=unit(V3{s*std::sin(.302f),-.067f,std::cos(.302f)});
                verify(*door,center,unit(rear-unit(center-pilot::eye)));
            }
        }
    }
}
static void rearWindowProjection(const Track& track,const Atmosphere& sun) {
    Request r;
    r.camera=Camera::cabin;
    r.width=1920; r.height=1080;
    Vehicle car(track);
    float worst=0,registration=0,minClear=1;
    unsigned tested=0;
    for(auto model:{Car::cala,Car::filo}) for(int step=0;step<24;++step) {
        car.reset(track.length()*step/24);
        r.pose=car.state();
        r.pose.roll=.064f*std::sin(tau*step/24);
        r.pose.pitch=.048f*std::cos(tau*step/24);
        r.car=model;
        auto f=makeFrame(r,sun,{},r.width,r.height,track);
        auto& body=f.model[Body];
        V3 eye=xyz(simd_transpose(body)*vec4(xyz(f.eyeTime-body.columns[3]),0));
        auto mirror=mirrorFrame(f);
        unsigned clear=0,total=0;
        for(int j=0;j<=32;++j) for(int i=0;i<=112;++i) {
            V2 at{float(i)/112,float(j)/32};
            auto hit=rearGlass::intersect(eye,at,model==Car::cala);
            ++total;
            CHECK(std::isfinite(hit.border));
            if(std::abs(at.x-.5f)<.27f && std::abs(at.y-.5f)<.21f)
                CHECK(hit.border>.062f);
            if(hit.border<=.015f) continue;
            ++clear;
            ++tested;
            auto p=hit.point;
            auto ref=windscreen::surface(p.x/windscreen::halfWidth(p.z),p.z,model);
            worst=std::max(worst,simd_distance(p,ref));
            auto clip=mirror.vp*(body*vec4(p,1));
            V2 tex=.5f+V2{.5f,-.5f}*clip.xy/clip.w;
            registration=std::max(registration,simd_length((tex-at)*V2{mirrorWidth,mirrorHeight}));
        }
        minClear=std::min(minClear,float(clear)/total);
    }
    std::printf("%s | rear pane %u hits | surface %.3f mm | registration %.3f px | opening %.1f%%\n",
                track.name(),tested,1000*worst,registration,100*minClear);
    CHECK(worst<.00065f && registration<1.2f && minClear>.65f);
}
static void tyreSupport(const Track& track) {
    constexpr float radius=Vehicle::radius,preload=.015f;
    auto stations=track.stations();
    float error=0,transition=0;
    unsigned checks=0;
    for(size_t i=0;i<stations.size();++i) {
        const auto& a=stations[i];
        const auto& b=stations[(i+1)%stations.size()];
        if(track.elevated()) {
            // Interpolate known points inside both triangles of every
            // asphalt strip, including the reverse-curvature hairpins.
            float left=-1.f;
            for(float right:{-Track::asphaltSplit,0.f,Track::asphaltSplit,1.f}) {
                auto start=a.world(a.width*left),end=b.world(b.width*right);
                for(auto corner:{a.world(a.width*right),b.world(b.width*left)}) {
                    auto p=.29f*start+.37f*corner+.34f*end;
                    auto at=surfaceContact(track,int(i),horizontal(p));
                    error=std::max(error,std::abs(asphaltHeight(track,at,horizontal(p))-p.y));
                    auto up=at.road.normal();
                    auto contact=kerbContact(track,int(i),p+up*radius,up,radius,radius+preload,.002f);
                    CHECK(std::abs(contact.compression-preload)<.0005f);
                    CHECK(simd_dot(contact.up,up)>.99999f);
                    ++checks;
                }
                left=right;
            }
        }
        if(i%17) continue;
        for(float side:{1.f,-1.f}) {
            auto up=a.normal();
            float last=0;
            for(int j=-12;j<=212;++j) {
                auto offset=side*(a.width+j*.01f);
                auto p=a.world(offset,Track::elevation(offset,a.width));
                auto hub=p+up*radius;
                auto patch=kerbContact(track,int(i),hub,up,radius,radius+preload,preload);
                auto airborne=kerbContact(track,int(i),hub+up*.052f,up,radius+.052f,radius+preload,0);
                CHECK(airborne.compression==0.f);
                CHECK(simd_dot(patch.up,up)>.99f);
                if(j>-12) transition=std::max(transition,std::abs(patch.compression-last));
                last=patch.compression;
                if(j==20 || j==75) {
                    float outward=side*simd_dot(horizontal(patch.up-up),rightOf(a.forward));
                    CHECK(j==20?outward<-.08f:outward>.068f);
                }
            }
        }
    }
    std::printf("%s | %u road samples | height %.3f mm | kerb step %.3f mm\n",track.name(),checks,error*1000,transition*1000);
    CHECK(error<.0001f && transition<.001f);
}
static void tyreOrientation(const Track& track,const Atmosphere& sun) {
    Request r;
    r.width=1920; r.height=1080;
    r.session.weather=Weather::storm;
    Vehicle car(track);
    car.reset(36);
    r.pose=car.state();
    r.pose.roadPitch=.079f;
    r.pose.roadRoll=-.057f;
    r.pose.roll=.036f;
    r.pose.pitch=-.011f;
    r.pose.damage.drive=.71f;
    for(auto model:cars) for(int k=0;k<11;++k) {
        r.car=model;
        for(unsigned i=0;i<4;++i) {
            auto& w=r.pose.wheels[i];
            w.angle=.413f*k+.47f*i;
            w.steer=i<2?.36f:0.f;
            w.load=357.f*i+689.f*k;
            w.deflation=saturate(.12f*i+.061f*k);
        }
        auto f=makeFrame(r,sun,{},r.width,r.height,track);
        auto reference=xyz(f.roadPlane);
        CHECK(std::abs(simd_length(reference)-1)<.000001f);
        auto check=[&](const auto& data) {
            for(int i=0;i<4;++i) {
                auto axis=data.patch.up[i];
                auto up=xyz(data.model[FrontLeft+i]*vec4(xyz(axis),0));
                CHECK(simd_distance(up,reference)<.000001f);
                CHECK(axis.w==r.pose.wheels[i].load/Suspension::tireRate);
                CHECK(data.patch.preload[i]==Suspension::staticLoad(i,model)/Suspension::tireRate);
            }
        };
        check(f);
        auto ahead=r.pose;
        ahead.position+=direction(ahead.heading)*12.f;
        auto ghost=ghostFrame(f,ahead);
        CHECK(ghost);
        check(*ghost);
        FrameData opponent;
        placeRival(opponent,f,ahead,1,model);
        check(opponent);
        r.inspecting=true;
        auto stand=makeFrame(r,sun,{},r.width,r.height,track);
        for(int i=0;i<4;++i) CHECK(stand.patch.up[i].w==stand.patch.preload[i]);
        r.inspecting=false;
    }
}
static void mirrors(const Track& track,const Atmosphere& sun) {
    Request req;
    req.camera=Camera::cabin;
    req.width=1920;req.height=1080;
    Vehicle vehicle(track);
    vehicle.reset(27);
    req.pose=vehicle.state();
    for(auto model:cars) {
        req.car=model;
        auto camera=[&](unsigned width) {
            req.width=width;
            return makeFrame(req,sun,V3{},width,req.height,track);
        };
        auto normal=camera(1920);
        CHECK(normal.readout.x==(spec(model).electric()?req.pose.powerKW:req.pose.rpm));
        CHECK(normal.readout.y==spec(model).shiftRPM/spec(model).redline);
        CHECK(!normal.readout.z && !normal.readout.w);
        CHECK(doorMirror(normal,true) && !doorMirror(normal,false));
        auto wide=camera(3440);
        auto center=mirrorFrame(wide);
        auto port=doorMirror(wide,true),starboard=doorMirror(wide,false);
        CHECK(port && starboard);
        for(auto lens:{&*port,&*starboard,&center}) {
            CHECK(!lens->inCabin && !lens->route.y && !lens->shutterSeconds);
            CHECK(!doorMirror(*lens,true) && !doorMirror(*lens,false));
            auto point=lens->inverseVP*V4{0,0,.05f,1};
            auto dir=unit(xyz(point)/point.w-xyz(lens->eyeTime));
            CHECK(simd_dot(dir,xyz(wide.forward))<-.88f);
            float lateral=simd_dot(dir,xyz(wide.model[Body].columns[0]));
            if(lens==&center) CHECK(std::abs(lateral)<.004f);
            else CHECK(lens==&*port?lateral<-.24f:lateral>.24f);
        }
        CHECK(simd_distance(xyz(port->eyeTime),xyz(starboard->eyeTime))>1.85f);
        req.pose.damage.left=1;
        auto dented=camera(3440);
        auto bent=doorMirror(dented,true),intact=doorMirror(dented,false);
        CHECK(bent && intact);
        CHECK(simd_distance(xyz(bent->eyeTime),xyz(port->eyeTime))>.08f);
        CHECK(simd_distance(xyz(intact->eyeTime),xyz(starboard->eyeTime))<.0001f);
        req.pose.damage={};
        // Follow both sightlines continuously as the hinge yields and the
        // mount fails. The reflected and incident rays have equal angles
        // to the transformed normal. A missing lens would skip its pass.
        for(bool left:{true,false}) {
            float side=left?-1.f:1.f;
            V3 rest{side*1.032f,model==Car::cala?.76f+.134f*1.205f:.894f,-.494f};
            V3 nominal=unit(V3{std::sin(side*.302f),-.067f,std::cos(.302f)});
            V3 unbent=unit(nominal-unit(rest-pilot::eye));
            for(float peak:{0.f,17.f,31.f,55.f}) for(int k=0;k<=40;++k) {
                auto main=wide;
                float dent=k/40.f;
                main.panels[left?2:3]=dent;
                main.impulse.w=peak;
                auto lens=doorMirror(main,left);
                CHECK(lens);
                auto fold=[&](V3 a){return impact::foldedMirror(a,side,dent,peak);};
                V3 n=unit(xyz(main.model[Body]*vec4(fold(unbent)-fold(V3{}),0)));
                V3 target=xyz(main.model[Body]*vec4(fold(rest),1));
                V3 towardEye=unit(xyz(main.eyeTime)-target);
                auto point=lens->inverseVP*V4{0,0,.05f,1};
                auto beam=unit(xyz(point)/point.w-xyz(lens->eyeTime));
                CHECK(simd_distance(target,xyz(lens->eyeTime)+.265f*beam)<.001f);
                CHECK(std::abs(simd_dot(n,beam)-simd_dot(n,towardEye))<.001f);
                CHECK(simd_length(simd_cross(n,towardEye+beam))<.001f);
            }
        }
    }
    req.car=Car::arco;
    req.pose.powerKW=-92;
    req.session.aids={true,true,true,true};
    req.pose.stabilityActive=req.pose.absActive=true;
    auto regen=makeFrame(req,sun,V3{},1920,1080,track);
    CHECK(regen.power.z<0 && regen.power.w==1 && regen.readout.x==-92);
    CHECK(regen.readout.z==15 && regen.readout.w==12);
    req.pose.wheels[0].tireC=128;
    req.pose.wheels[0].brakeC=620;
    req.pose.damage.tires[0]=.699f;
    req.pose.wheels[1].tireC=151;
    req.pose.wheels[2].brakeC=718;
    req.pose.damage.tires[3]=.70f;
    req.pose.wheels[3].brakeC=624;
    auto hot=makeFrame(req,sun,V3{},1920,1080,track);
    CHECK(!hot.warning[0] && hot.warning[1]==HotTread);
    CHECK(hot.warning[2]==BrakeFade && hot.warning[3]==(LowPressure|BrakeFade));
}
void checkPlan(const Track& track) {
    for(auto turn:track.turns()) {
        TurnTrace trace;
        trace.start=turn.apex-65.f;
        trace.length=120;
        trace.apex=turn.apex;
        for(unsigned i=0;i<trace.count;++i) {
            trace.lap[i].lateral=-1;
            trace.reference[i].lateral=i==22?11.f:1.f;
        }
        CornerPlan shape(track,trace,true);
        auto scale=shape.unitsPerMetre;
        CHECK(scale>.5f && scale<8.f);
        for(unsigned i=0;i<trace.count;++i) {
            auto& p=shape.samples[i];
            auto u=float(i)/(trace.count-1);
            for(V2 xy:{p.left,p.right,p.own,p.reference}) {
                CHECK(xy.x>=-.01f && xy.x<=shape.width+.01f);
                CHECK(xy.y>=-.01f && xy.y<=shape.height+.01f);
            }
            auto st=track.at(trace.start+u*trace.length);
            CHECK(std::abs(simd_distance(p.left,p.right)/scale-2*st.width)<.001f);
            CHECK(std::abs(simd_distance(p.own,p.reference)/scale-(i==22?12.f:2.f))<.001f);
            CHECK(simd_dot(p.right-p.left,p.reference-p.own)>0);
            CHECK(simd_distance(shape.at(u,&CornerPlan::Point::own),p.own)<.001f);
        }
        auto mid=[](const auto& p){return (p.left+p.right)*.5f;};
        auto baseline=mid(shape.samples.back())-mid(shape.samples.front());
        CHECK(baseline.x>1 && std::abs(baseline.y)<.005f);
    }
}
static void cockpitMotion(const char* assets,const Atmosphere& sun) {
    Request r;
    r.camera=Camera::cabin;
    r.width=1920;
    r.height=1080;
    r.motion=false;
    for(auto circuit:circuits) {
        Track track(circuit,assets);
        r.selected=circuit;
        unsigned frames=0;
        float motion=0,jump=0;
        for(auto car:cars) for(auto weather:{Weather::dry,Weather::rain,Weather::storm}) {
            r.car=car;
            r.session.weather=weather;
            LapRun run(track,-43,true,{},car,0,r.session);
            V2 previous{};
            while(run.trial.lap()<2) {
                CHECK(run.ticks<360*FixedClock::hz);
                for(int j=0;j<FixedClock::hz/60;++j) run.step();
                r.pose=run.car.state();
                r.time=run.ticks*float(FixedClock::period);
                auto f=makeFrame(r,sun,{},r.width,r.height,track,run.car.contact().segment);
                auto vp=f.vp*f.model[Body];
                auto project=[&](V3 point) {
                    auto p=vp*vec4(point,1);
                    CHECK(p.w>.047f);
                    return V2{960*p.x,-540*p.y}/p.w;
                };
                // Translating the wheel by the eye travel gives the
                // projection from an eye fixed to the harness.
                auto shift=pilot::headTravel(r.pose.pitch,r.pose.roll);
                auto delta=project(pilot::wheel)-project(pilot::wheel+shift);
                motion=std::max(motion,simd_length(delta));
                jump=std::max(jump,simd_distance(delta,previous));
                previous=delta;
                ++frames;
            }
        }
        std::printf("%s | %u cockpit frames | extra motion %.3f px | peak step %.3f px\n",
                    track.name(),frames,motion,jump);
        CHECK(motion>2 && motion<12 && jump<1);
    }
}
static void checkReplays(const char* assets,const Atmosphere& sun) {
    Request base;
    base.width=cornerWidth;
    base.height=cornerHeight;
    base.performance=base.hud=false;
    unsigned count=0;
    float extent=0,smallest=cornerHeight;
    for(auto circuit:circuits) {
        Track track(circuit,assets);
        for(auto car:cars) for(auto weather:{Weather::dry,Weather::rain,Weather::storm}) {
            base.car=car;
            base.session.weather=weather;
            LapRun run(track,-43,true,{},car,0,base.session);
            run.seek(3,0,true);
            for(unsigned turn=1;turn<=track.turns().size();++turn) {
                auto clip=run.trial.review(GhostMode::previous,true,turn,0);
                CHECK(clip && clip->clip.duration>0);
                for(unsigned k=0;k<=40;++k) {
                    auto pair=run.trial.review(GhostMode::previous,true,turn,clip->clip.duration*k/40.);
                    CHECK(pair);
                    auto shot=turnView(base,*pair,track,Camera::trackside,true);
                    auto frame=makeFrame(shot,sun,V3{},base.width,base.height,track);
                    auto vp=frame.vp*frame.model[Body];
                    V2 lo{1,1},hi{-1,-1};
                    // A conservative car-sized box must fit even when the
                    // camera pans between two laps with different lines.
                    for(float x:{-1.05f,1.05f}) for(float y:{.01f,1.36f}) for(float z:{-2.35f,2.36f}) {
                        auto p=vp*V4{x,y,z,1};
                        CHECK(p.w>.047f);
                        V2 uv{p.x/p.w,p.y/p.w};
                        lo=simd_min(lo,uv);
                        hi=simd_max(hi,uv);
                        extent=std::max(extent,simd_reduce_max(simd_abs(uv)));
                    }
                    V2 pixels=(hi-lo)*V2{cornerWidth*.5f,cornerHeight*.5f};
                    smallest=std::min(smallest,simd_reduce_min(pixels));
                    ++count;
                }
            }
        }
    }
    std::printf("%u inset poses | max extent %.4f | narrowest side %.2f px\n",count,extent,smallest);
    CHECK(count && extent<.97f && smallest>30.f);
}
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    Atmosphere sun{.sun=unit(V3{1,1,0})};
    if(argc==3) {
        auto mode=std::string_view(argv[2]);
        CHECK(mode=="--replays" || mode=="--motion");
        if(mode=="--motion") cockpitMotion(argv[1],sun);
        else checkReplays(argv[1],sun);
        return 0;
    }
    unsigned tests=0;
    for(auto id:circuits) {
        Track track(id,argv[1]);
        closeLight(track);
        driverMotion(track,sun);
        tyreSupport(track);
        rearWindowProjection(track,sun);
        if(!track.elevated()) tyreOrientation(track,sun);
    }
    for(auto id:{Circuit::panorama,Circuit::bahia}) {
        Track track(id,argv[1]);
        mirrors(track,sun);
        checkPlan(track);
        Request req;
        req.width=1920;req.height=1080;
        Vehicle vehicle(track);
        float minimum=1000;
        for(float d=0;d<track.length();d+=17) {
            auto road=track.at(d);
            float heading=std::atan2(road.forward.x,-road.forward.y);
            for(float side:{-1.f,1.f}) {
                vehicle.reset(d,(road.boundary(side)-1.26f)*side);
                req.pose=vehicle.state();
                for(int i=0;i<16;++i) {
                    req.pose.heading=heading+i*tau/16.f;
                    req.pose.yawRate=side*1.31f;
                    for(auto lens:{Camera::chase,Camera::quarter,Camera::front}) {
                        req.camera=lens;
                        auto frame=makeFrame(req,sun,V3{0,0,0},1920,1080,track,vehicle.contact().segment);
                        auto eye=xyz(frame.eyeTime);
                        auto hit=track.project(horizontal(eye),vehicle.contact().segment);
                        minimum=std::min(minimum,hit.road.boundary(hit.offset)-std::abs(hit.offset));
                        CHECK(eye.y>hit.height()+1.12f);
                        V4 center=frame.vp*(frame.vehicle+V4{0,.6f,0,0});
                        CHECK(center.w>1 && std::abs(center.x)<center.w && std::abs(center.y)<center.w);
                        ++tests;
                    }
                }
            }
        }
        std::printf("%s | minimum lateral clearance %.3f m\n",track.name(),minimum);
        CHECK(minimum>.44f);
    }
    std::printf("%u camera poses\n",tests);
}
