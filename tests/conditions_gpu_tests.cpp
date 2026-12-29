#include "Check.hpp"
#include "RaceLine.hpp"
#include "TerrainChecks.hpp"
#include "render/Device.hpp"
#include "render/Guidance.hpp"
#include "render/Hud.hpp"
#include "render/PassTimer.hpp"
#include "render/Renderer.hpp"
#include "sim/LapRun.hpp"
#include <cstdio>
#include <filesystem>
#include <unistd.h>

using namespace autodromo;
using Image=std::vector<std::byte>;
namespace fs=std::filesystem;
namespace {
unsigned changed(const Image& a,const Image& b,int threshold=48) {
    CHECK(a.size()==b.size());
    unsigned count=0;
    for(size_t i=0;i<a.size();i+=4) {
        int d=0;
        for(int k=0;k<3;++k) d+=std::abs(int(a[i+k])-int(b[i+k]));
        count+=d>threshold;
    }
    return count;
}
void stencil(const Track& track) {
    Guidance guide(track);
    FrameData first{},next{},wet{};
    guide.sample(first,track.length()-.01f,Car::filo,Weather::dry);
    guide.sample(next,.01f,Car::filo,Weather::dry);
    guide.sample(wet,.01f,Car::filo,Weather::storm);
    CHECK(first.route.y==track.length() && next.route.z==first.route.z);
    CHECK(first.route.w>next.route.w);
    float slower=0;
    for(unsigned i=0;i+1<GuideSamples;++i) {
        auto a=first.guide[i+1],b=next.guide[i];
        CHECK(std::abs(a.x-b.x)<.003f && std::abs(a.y-b.y)<.03f);
        CHECK(std::abs(b.x)<track.at(next.route.x+i*next.route.z).width);
        CHECK(b.y>10 && b.y<370);
        slower+=b.y-wet.guide[i].y;
    }
    CHECK(slower>0);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    CHECK(gpu);
    {
        const auto atlas=Atlas::build();
        for(auto ch:{176,186,35}) CHECK(atlas.fonts[1][ch].advance>0);
        for(auto& face:atlas.fonts)
            for(auto c:std::u16string_view(u"ÁÉÍÓÚÜÑáéíóúüñabcxyz")) CHECK(face[c].advance>0 && face[c].size.y>0);
    }
    Track track(Circuit::spa,argv[1]);
    stencil(track);
    Renderer renderer(gpu.get(),track,argv[1],32,4,Light::afternoon);
    Request r;
    r.width=1600;
    r.height=900;
    r.selected=track.id();
    r.hud=r.hints=r.performance=false;
    auto capture=[&](const char* name) {
        renderer.draw(r);
        Image image(size_t(r.width)*r.height*4);
        renderer.copyFrame(image,r.width*4);
        if(argc==3 && name) renderer.saveFrame(fs::path(argv[2])/(std::string(name)+".png"));
        return image;
    };
    r.car=Car::arco;
    LapRun run(track,-43,true,{},r.car);
    run.seek(0,47.2);
    r.pose=run.car.state();
    r.time=47.2f;
    auto plain=capture("spa-arco");
    {
        // Seek past dusk, switch views and restore the original time.
        // Compare all frame slots, including a light preset change with
        // no motion and a moving weather clock at constant replay time.
        auto saved=r;
        r.width=960; r.height=540;
        r.session.mode=Discipline::race;
        r.session.weekend.changing=true;
        r.race.phase=RacePhase::racing;
        r.race.participants=1;
        r.selectedLight=Light::cycle;
        r.race.weatherTime=12;
        r.time=12;
        r.motion=false;
        auto summer=capture("spa-clouds");
        auto sun=renderer.readIrradiance();
        for(int i=0;i<3;++i) {
            r.race.weatherTime=72;
            auto clouded=capture(nullptr);
            CHECK(changed(summer,clouded,32)>50000);
        }
        r.race.weatherTime=12;
        auto check=[&]() {
            for(int i=0;i<3;++i) {
                CHECK(changed(summer,capture(nullptr),10)<20);
                auto sky=renderer.readIrradiance();
                CHECK(simd_distance(sky.coefficient[0],sun.coefficient[0])<.00001f);
            }
        };
        check();
        r.selectedLight=Light::night;
        for(int i=0;i<3;++i) CHECK(changed(summer,capture(i?nullptr:"spa-moon"))>100000);
        r.selectedLight=Light::cycle;
        check();
        // Switch only the sky grid at the same time, internal size and
        // pose. Restore all three slots and their reflection probes.
        {
            auto clear=r;
            r.time=101; r.race.weatherTime=101;
            r.camera=Camera::cabin;
            r.scale=.75f; r.useFX=false;
            r.adaptive=false;
            auto detailed=capture(nullptr);
            auto light=renderer.readIrradiance();
            r.adaptive=true;
            for(int i=0;i<3;++i) {
                auto reduced=capture(nullptr);
                CHECK(changed(detailed,reduced,30)<r.width*r.height/1000);
            }
            r.adaptive=false;
            for(int i=0;i<3;++i) {
                CHECK(changed(detailed,capture(nullptr),10)<20);
                auto restored=renderer.readIrradiance();
                CHECK(simd_distance(light.coefficient[0],restored.coefficient[0])<.00001f);
            }
            r=clear;
        }
        r.time=163; r.race.weatherTime=163;
        for(auto camera:{Camera::front,Camera::cabin,Camera::nose}) {
            r.camera=camera;
            CHECK(changed(summer,capture(nullptr))>100000);
        }
        r.camera=saved.camera;
        r.time=12; r.race.weatherTime=12;
        check();
        r=saved;
    }
    {
        // A full-width diffuser and six small projectors can saturate
        // together if the high end of the tone curve clips. Exclude the
        // sky, traffic, windscreen and bumper badge from the test.
        auto saved=r;
        r.session.mode=Discipline::race;
        r.session.mixed=true;
        r.camera=Camera::front;
        LapRun grid(track,-43,false,{},r.car,0,r.session);
        grid.seek(0,8.8);
        r.time=float(grid.ticks)/FixedClock::hz;
        r.pose=grid.car.state();
        r.race=grid.field();
        for(unsigned width:{1600u,960u}) {
            r.width=width;
            r.height=width*9/16;
            auto image=capture(width==1600?"matrix-lens":nullptr);
            unsigned bright=0,clipped=0;
            unsigned span=0;
            for(unsigned x=552*width/1600;x<1048*width/1600;++x) {
                int peak=0;
                for(unsigned y=666*width/1600;y<720*width/1600;++y) {
                    auto i=4*(x+y*width);
                    int white=std::min({int(image[i]),int(image[i+1]),int(image[i+2])});
                    peak=std::max(peak,white);
                    bright+=white>219;
                    clipped+=white>=253;
                }
                span+=peak>200;
            }
            std::printf("Arco E %u | %u bright, %u clipped, span %u px\n",width,bright,clipped,span);
            CHECK(bright>width*width/2700 && 20*clipped<bright && span>width/5);
        }
        r=saved;
    }
    r.session.aids.line=true;
    auto line=capture("spa-guide");
    CHECK(changed(plain,line)>600);
    r.session.aids.line=false;
    {
        auto live=r;
        r.hud=true;
        r.trial.phase=TrialPhase::invalid;
        r.trial.toLine=734.5f;
        r.trial.invalid=TrialInvalid::limits;
        auto limits=capture("limits");
        r.trial.invalid=TrialInvalid::recovery;
        CHECK(changed(limits,capture(nullptr))>150);
        r.paused=r.sheet=true;
        auto recovered=capture(nullptr);
        r.trial.invalid=TrialInvalid::limits;
        CHECK(changed(recovered,capture("limits-sheet"))>150);
        r=live;
    }
    r.session.weather=Weather::rain;
    auto rain=capture("spa-wet");
    CHECK(changed(plain,rain)>55000);
    r.session.weather=Weather::storm;
    auto storm=capture("spa-storm");
    CHECK(changed(rain,storm)>22000);
    {
        // Repeat the very same shutter without the wheels' spray history.
        // Wipers, rain streaks, driver, camera and tarmac remain fixed.
        auto live=r;
        for(auto model:cars) for(auto weather:{Weather::rain,Weather::storm}) {
            r.car=model;
            r.session.weather=weather;
            LapRun wet(track,-43,true,{},model,0,r.session);
            // Use the acceleration zone after La Source. The slowest
            // car can still be in the hairpin on the storm preset.
            wet.seek(0,22.);
            r.time=float(wet.ticks*FixedClock::period);
            r.pose=wet.car.state();
            r.trail=wet.wake();
            CHECK(r.trail && r.pose.kmh()>70.f);
            r.pose.brake=0;
            r.motion=r.bloom=false;
            auto plume=capture(model==Car::filo && weather==Weather::storm?"spa-plume":nullptr);
            r.trail.reset();
            auto still=capture(nullptr);
            unsigned pixels=changed(plume,still,14);
            std::printf("Wheel spray | %u %u | %u px\n",unsigned(model),unsigned(weather),pixels);
            CHECK(pixels>1200);
            if(model==Car::filo && weather==Weather::storm) {
                // Remove both the unlit mist and the change in road
                // reflection. Only light scattered in the wake remains.
                r.pose.brake=.08f;
                auto stopped=capture(nullptr);
                r.trail=wet.wake();
                auto red=capture("spa-plume-lit");
                unsigned lit=0;
                for(size_t i=2;i<plume.size();i+=4) {
                    int delta=int(red[i])-int(plume[i])-int(stopped[i])+int(still[i]);
                    lit+=delta>2;
                }
                std::printf("Brake light in wheel spray | %u px\n",lit);
                CHECK(lit>100);
            }
        }
        r=live;
    }
    {
        auto live=r;
        r.camera=Camera::trackside;
        r.profileGPU=true;
        r.bloom=r.motion=false;
        r.observer=xz(r.pose.position-direction(r.pose.heading)*11.2f,r.pose.height+1.95f);
        r.pose.brake=0;
        auto coast=capture("spa-road-mirror");
        r.pose.brake=1.f;
        auto brake=capture("spa-road-brake");
        unsigned reflected=0;
        // The brake lamps themselves are above this strip. Keep bloom off
        // so reflected radiance has to come from the tarmac.
        for(unsigned y=unsigned(.645f*r.height);y<r.height;++y)
            for(unsigned x=r.width/4;x<3*r.width/4;++x) {
                auto i=(x+y*r.width)*4+2; // BGRA
                reflected+=int(brake[i])-int(coast[i])>13;
            }
        auto sample=renderer.metrics().latest;
        std::printf("Wet mirror %u red pixels | %.4f ms\n",reflected,sample.stages[PassTimer::wet-1]);
        CHECK(reflected>180 && sample.stages[PassTimer::wet-1]>0);
        CHECK(sample.car==3 && sample.weather==2 && sample.battery>0);
        CHECK(sample.stages[PassTimer::shadow-1]==0);
        // Overwrite every in-flight map in turn. A storm must never read
        // the previous car or track depth when the sun is occluded.
        r.session.weather=Weather::rain;
        for(unsigned i=0;i<3;++i) {
            capture(nullptr);
            CHECK(renderer.metrics().latest.stages[PassTimer::shadow-1]>0);
        }
        r.session.weather=Weather::storm;
        for(unsigned i=0;i<3;++i) {
            CHECK(!changed(brake,capture(nullptr)));
            CHECK(renderer.metrics().latest.stages[PassTimer::shadow-1]==0);
        }
        r=live;
    }
    {
        auto live=r;
        r.camera=Camera::nose;
        r.motion=r.bloom=false;
        r.session={Discipline::race,1,1,true,Weather::storm};
        r.race.phase=RacePhase::countdown;
        r.race.seconds=-.4;
        r.race.participants=1;
        r.selectedLight=Light::night;
        Vehicle grid(track,r.car);
        grid.reset(-37);
        r.pose=grid.state();
        auto wait=capture("spa-wet-hold");
        r.race.phase=RacePhase::racing;
        r.race.seconds=0;
        auto go=capture("spa-wet-launch");
        // The image of the traffic lights changes colour with the lamps.
        // Sample below the horizon and above the bonnet. Bloom is disabled.
        unsigned red=0,green=0;
        for(unsigned y=r.height*52/100;y<r.height*82/100;++y) {
            for(unsigned x=r.width/3;x<r.width*2/3;++x) {
                auto i=(x+y*r.width)*4;
                red+=int(wait[i+2])-int(go[i+2])>22;
                green+=int(go[i+1])-int(wait[i+1])>22;
            }
        }
        std::printf("Wet starting gantry red %u green %u\n",red,green);
        CHECK(red>12 && green>12);
        r=live;
    }
    r.camera=Camera::cabin;
    {
        // Isolate the physical instruments. The steering, scene, auxiliary
        // timing display, camera and HUD are identical between the frames.
        auto live=r;
        r.session.weather=Weather::dry;
        r.bloom=r.motion=false;
        r.pose.steer=0;
        r.pose.powerKW=253;
        r.pose.battery=.87f;
        r.session.aids={false,true,true,true};
        auto drive=capture("ev-load");
        const auto light=renderer.readIrradiance();
        for(unsigned i=0;i<3;++i) {
            auto rgb=xyz(openingLight(light,i));
            CHECK(simd_reduce_min(rgb)>0 && simd_reduce_max(rgb)<100);
        }
        CHECK(simd_distance(openingLight(light,1),openingLight(light,2))>.0001f);
        // Only the rear pane is damaged. The Arco has no rear wing, so
        // the visible change above the timer must come from the glazing.
        auto panels=r.pose.damage;
        r.pose.damage.rear=.95f;
        auto cracked=capture("ev-rear");
        unsigned rearCracks=0;
        for(unsigned y=139;y<323;++y) for(unsigned x=996;x<1478;++x) {
            auto p=4*(x+y*r.width);
            int delta=0;
            for(int c=0;c<3;++c) delta+=std::abs(int(cracked[p+c])-int(drive[p+c]));
            rearCracks+=delta>60;
        }
        std::printf("Rear window | %u changed pixels in mirror region\n",rearCracks);
        CHECK(rearCracks>100);
        r.pose.damage=panels;
        CHECK(changed(drive,capture(nullptr))<20);
        r.pose.powerKW=-102;
        auto regen=capture("ev-regen");
        CHECK(changed(drive,regen)>450);
        r.pose.battery=.03f;
        auto low=capture("ev-reserve");
        CHECK(changed(regen,low)>25);
        r.pose.tractionActive=r.pose.absActive=r.pose.stabilityActive=true;
        auto active=capture("ev-aids");
        CHECK(changed(low,active)>22);
        // No overlay or temperature-dependent geometry is visible from
        // the seat. Each lamp must light up on its own and clear again.
        auto cold=r.pose;
        r.pose.wheels[1].tireC=159;
        auto tire=capture("ev-tread");
        CHECK(changed(active,tire)>30);
        r.pose.wheels[3].brakeC=691;
        auto fade=capture("ev-brakes");
        CHECK(changed(tire,fade)>30);
        r.pose.damage.tires[0]=.70f;
        CHECK(changed(fade,capture("ev-flat"))>25);
        r.hud=true;
        capture("ev-warnings");
        {
            auto prior=r.pose;
            r.pose.damage.tires[3]=.82f;
            r.pose.gear=1;
            r.pose.roadPitch=.14f;
            r.pose.speed=r.pose.lateral=0;
            auto hill=capture("ev-hill");
            r.pose.speed=4.f;
            CHECK(changed(hill,capture(nullptr))>500);
            r.pose.speed=0;
            r.paused=true;
            capture("ev-hill-pause");
            r.paused=false;
            r.pose=prior;
        }
        r.hud=false;
        r.pose=cold;
        CHECK(changed(active,capture(nullptr))<20);
        r=live;
    }
    auto sweep=capture("spa-cabin-wet");
    auto overcast=renderer.readIrradiance();
    // With the car at rest, advance only the weather clock. The moving
    // cloud field must reach the cube and all three cached frame slots.
    float instant=r.time;
    r.time+=24.f;
    for(int i=0;i<3;++i) {
        renderer.draw(r);
        auto later=renderer.readIrradiance();
        CHECK(simd_distance(openingLight(overcast,0),openingLight(later,0))>.0001f);
    }
    r.time=instant;
    CHECK(changed(sweep,capture(nullptr))<20);
    CHECK(simd_distance(openingLight(overcast,0),openingLight(renderer.readIrradiance(),0))<.00001f);
    r.time+=.32f;
    auto after=capture("spa-cabin-wipers");
    CHECK(changed(sweep,after)>1500);
    {
        // Suppress only the water caught by our windscreen. Keep the
        // particles, other cars, glass scratches and blade positions fixed.
        auto saved=r;
        r.session={Discipline::race,1,1,true,Weather::storm};
        LapRun pass(track,-43,false,{},Car::arco,0,r.session);
        pass.seek(0,12.6);
        r.car=Car::arco;
        r.pose=pass.car.state();
        r.time=float(pass.ticks)/FixedClock::hz;
        r.race=pass.field();
        r.trail=pass.wake();
        RivalTrails marks{};
        pass.race->readTrails(marks);
        r.traffic=&marks;
        auto caught=capture("spa-spray-glass");
        auto history=r.race.spray;
        r.race.spray={};
        auto free=capture("spa-spray-clear");
        unsigned mist=changed(caught,free,18);
        std::printf("Water caught by screen | %u changed pixels\n",mist);
        CHECK(mist>100);
        r.race.spray=history;
        CHECK(changed(caught,capture(nullptr),18)<20);
        r.camera=Camera::chase;
        auto outside=capture("spa-swept");
        r.race.spray={};
        CHECK(changed(outside,capture(nullptr),18)<20);
        auto swept=r.race.waterLine;
        CHECK(swept);
        r.race.waterLine.reset();
        auto full=capture("spa-unswept");
        auto drained=changed(outside,full,12);
        std::printf("Standing water | %u pixels changed after the field\n",drained);
        CHECK(drained>400 && drained<outside.size()/24);
        r.race.waterLine=swept;
        CHECK(changed(outside,capture(nullptr),12)<20);
        r=saved;
    }
    r.session.weather=Weather::dry;
    r.time=47.2f; // include wind, flags and spectators at the original instant
    r.camera=Camera::chase;
    auto clear=capture(nullptr);
    CHECK(changed(plain,clear)<500);
    // Force every in-flight slot to see each camera without moving the
    // car. The irradiance cache must also notice rotation in place.
    for(auto camera:{Camera::cabin,Camera::chase,Camera::cabin}) {
        r.camera=camera;
        for(int i=0;i<3;++i) {
            renderer.draw(r);
            auto field=renderer.readIrradiance();
            for(auto c:field.coefficient) CHECK(camera==Camera::cabin?c.w>0:c.w==0);
        }
    }
    auto prior=renderer.readIrradiance();
    float heading=r.pose.heading;
    r.pose.heading+=.63f;
    renderer.draw(r);
    CHECK(simd_distance(openingLight(renderer.readIrradiance(),0),openingLight(prior,0))>.0001f);
    r.pose.heading=heading;
    r.camera=Camera::chase;
    // Run a real barrier strike. Only the reference draw clears the damage,
    // to isolate the change in silhouette from camera and vehicle motion.
    r.car=Car::filo;
    LapRun crash(track,-43,true,{},r.car);
    for(int i=0;i<FixedClock::hz*20 && !crash.car.state().damage.wrecked();++i) crash.step({1});
    CHECK(crash.car.state().damage.wrecked());
    r.pose=crash.car.state();
    r.motion=false;
    r.time=float(crash.ticks)/FixedClock::hz;
    r.camera=Camera::front;
    auto d=r.pose.damage;
    r.pose.strike={};
    r.pose.damage={};
    auto intact=capture("impact-reference");
    r.pose.damage=d;
    auto broken=capture("impact-front");
    CHECK(changed(intact,broken)>1000);
    r.camera=Camera::cabin;
    auto atImpact=crash.car.state().strike;
    r.pose.strike.peakDeltaV=atImpact.peakDeltaV;
    capture("impact-glass");
    {
        // A second hit on the passenger side must not translate or erase
        // the existing fractures in the driver's field of view.
        auto saved=r;
        r.pose=run.car.state();
        r.pose.strike={};
        r.time=47.2f;
        r.car=Car::filo;
        r.hud=false;
        r.session.weather=Weather::dry;
        r.pose.damage={};
        auto unbroken=capture(nullptr);
        r.pose.damage.front=.84f;
        r.pose.damage.left=.75f;
        auto first=capture("impact-left");
        r.pose.damage.right=.94f;
        auto second=capture("impact-both");
        unsigned lines=0,erased=0;
        for(unsigned y=224;y<410;++y) for(unsigned x=610;x<920;++x) {
            auto i=4*(x+y*r.width);
            if(int(first[i])-int(unbroken[i])>30) {
                ++lines;
                erased+=int(first[i])-int(second[i])>18;
            }
        }
        std::printf("Windscreen | %u highlights, %u lost after second contact\n",lines,erased);
        CHECK(lines>30 && erased*20<lines);
        CHECK(changed(first,second)>1000);
        r=saved;
    }
    CHECK(atImpact.active());
    for(int i=0;i<FixedClock::hz/6;++i) crash.step({});
    r.pose=crash.car.state();
    r.time=float(crash.ticks)/FixedClock::hz;
    CHECK(r.pose.strike.active() && r.pose.strike.age>.12f);
    CHECK(simd_distance(atImpact.origin,r.pose.strike.origin)<.01f);
    r.camera=Camera::trackside;
    r.observer=xz(atImpact.origin-atImpact.normal*4.8f+rightOf(atImpact.normal)*4.2f,atImpact.height+2.22f);
    auto fragments=capture("impact-debris");
    CHECK(changed(fragments,capture(nullptr))<20);
    r.pose.strike={};
    auto residue=changed(fragments,capture("impact-bare"),22);
    std::printf("Contact at +166 ms | %u changed pixels\n",residue);
    CHECK(residue>300);
    // This Filo impact trips the chassis. Give the rigid-body solver
    // the full roll and settle interval, keeping the short coast test
    // for ordinary wrecks.
    bool airborne=crash.car.state().tumble.active;
    for(int i=0;i<FixedClock::hz*(airborne?5:2);++i) crash.step({});
    CHECK(crash.retired());
    if(airborne) CHECK(crash.car.state().tumble.inverted && crash.car.state().groundSpeed()<.5f);
    r.pose=crash.car.state();
    r.time=float(crash.ticks)/FixedClock::hz;
    r.camera=Camera::quarter;
    r.hud=r.retired=r.paused=true;
    capture("impact-retirement");
    r.inspecting=true;
    r.inspectionAngle=-.84f;
    auto report=capture("impact-report");
    r.inspectionAngle=1.23f;
    CHECK(changed(report,capture("impact-side"))>75000);
    r.inspectionAngle=-.84f;
    r.session.weather=Weather::storm;
    auto drops=capture("impact-wet");
    CHECK(changed(report,drops)>1500);
    r.inspectionAngle=.51f;
    capture(nullptr);
    r.inspectionAngle=-.84f;
    CHECK(changed(drops,capture(nullptr))<20);
    r.session.weather=Weather::dry;
    r.pose.damage={};
    for(auto& wheel:r.pose.wheels) wheel.deflation=0;
    r.pose.strike={};
    CHECK(changed(report,capture("impact-undamaged"))>19000);
    {
        auto saved=r;
        r.inspectionAngle=degrees(20.f);
        for(auto model:{Car::cala,Car::filo}) {
            r.car=model;
            auto lens=capture(model==Car::cala?"projector":"running-lamp");
            // Front corner in a 1600 x 900 inspection. The guide stays
            // luminous but the projector and its facets should not clip.
            unsigned bright=0,clipped=0;
            for(unsigned y=563;y<652;++y) for(unsigned x=525;x<671;++x) {
                auto i=4*(x+y*r.width);
                int white=std::min({int(lens[i]),int(lens[i+1]),int(lens[i+2])});
                bright+=white>209;
                clipped+=white>247;
            }
            std::printf("Running light | %s | %u bright, %u near white\n",spec(model).id,bright,clipped);
            CHECK(bright>480 && clipped<70);
        }
        r=saved;
    }
    // Only the front-left rotor is heated. Exclude the telemetry panel
    // from this comparison so text cannot satisfy the glow threshold.
    r.inspectionAngle=-1.32f;
    auto cold=capture("inspection-cold");
    {
        auto saved=r;
        auto& tire=r.pose.wheels[0];
        tire.pickup=1;
        auto dirty=capture("inspection-gravel");
        unsigned affected=0,opposite=0;
        for(unsigned y=456;y<627;++y) for(unsigned x=200;x<980;++x) {
            auto i=(x+y*r.width)*4+2;
            if(int(dirty[i])-int(cold[i])>12) {
                affected+=x<422;
                opposite+=x>720;
            }
        }
        std::printf("Material on front-left | %u near, %u opposite\n",affected,opposite);
        CHECK(affected>200 && opposite<10);
        r.time+=3.25;
        CHECK(changed(dirty,capture(nullptr),9)<12);
        tire.pickup=0;
        CHECK(changed(cold,capture(nullptr),9)<12);
        r=saved;
    }
    // Swapping the flat diagonal keeps body roll, pitch and heave fixed.
    // Compare just the sill behind the front left wheel, excluding both
    // tyres, floor reflection, contact shadows and all UI.
    auto residuePixels=[&](const Image& beforeImage,const Image& afterImage) {
        unsigned darkened=0;
        for(unsigned y=516;y<587;++y) for(unsigned x=431;x<591;++x) {
            size_t i=4*(y*r.width+x);
            int before=int(beforeImage[i+2])+int(beforeImage[i+1]);
            int after=int(afterImage[i+2])+int(afterImage[i+1]);
            darkened+=before>220 && before-after>13;
        }
        return darkened;
    };
    auto diagonal=[&](int front,const char* label) {
        for(int i=0;i<4;++i) r.pose.wheels[i].deflation=i==front || i==3-front?1.f:0.f;
        return capture(label);
    };
    auto onLeft=diagonal(0,"inspection-front-flat");
    auto onRight=diagonal(1,nullptr);
    for(auto& wheel:r.pose.wheels) wheel.deflation=0;
    auto near=residuePixels(onRight,onLeft);
    auto far=residuePixels(onLeft,onRight);
    std::printf("Rubber behind left arch | %u near, %u opposite\n",near,far);
    CHECK(near>120 && far<20);
    r.pose.wheels[0].brakeC=821.f;
    r.pose.wheels[0].tireC=146.f;
    auto hot=capture("inspection-hot");
    unsigned red=0;
    for(unsigned y=r.height/4;y<r.height*4/5;++y)
        for(unsigned x=0;x<r.width*2/3;++x) {
            auto i=(x+y*r.width)*4+2;
            red+=int(hot[i])-int(cold[i])>18;
        }
    std::printf("Hot front disc | %u red pixels\n",red);
    CHECK(red>60);
    r.inspecting=false;
    r.retired=false;
    r.session={Discipline::race,1,1};
    // Exercise the live event settlement path in a disposable profile.
    auto temp=fs::temp_directory_path()/("ad-result-hud-"+std::to_string(getpid()));
    CHECK(fs::create_directory(temp));
    {
        RecordBook db(temp);
        auto id=db.active().id;
        LapRun race(track,-43,false,temp,r.car,id,r.session);
        for(int i=0;i<FixedClock::hz*300 && !race.race->complete();++i) race.step(race.race->scriptedInput());
        r.pose=race.car.state();
        r.race=race.field();
        CHECK(r.race.complete() && r.race.reward.credits && r.race.reputationAfter==db.career(id).reputation);
        capture("race-receipt");
        r.session={};
        r.race={};
        r.paused=false;
        r.camera=Camera::chase;
        LapRun lap(track,-43,true,temp,r.car,id,r.session);
        lap.seek(2,1.2);
        lap.trial.flush();
        r.pose=lap.car.state();
        r.trial=lap.trial.read();
        CHECK(r.trial.rewardLap==1 && r.trial.reward==lapReward());
        CHECK(r.trial.reputationAfter==db.career(id).reputation);
        CHECK(r.trial.justFinished);
        auto receipt=capture("lap-receipt");
        // After a recovery and a new crossing the previous lap time stays
        // in the timing tower. Its old receipt must not pop up again.
        r.trial.justFinished=false;
        auto carried=capture("lap-carried");
        CHECK(changed(receipt,carried)>1300);
        r.trial.reward={};
        r.trial.reputationAfter.reset();
        CHECK(changed(carried,capture(nullptr))<20);
        // Two scored finishes bring a separate profile to 48 REP. A saved
        // lap tips that profile across the 50-point promotion, once.
        auto newcomer=db.create("Vera").id;
        for(int i=0;i<2;++i)
            CHECK(db.awardRace({newcomer,r.car,track.id()},{newFinishId(),6,5,1,1045.+i,false}).reputation==24);
        CHECK(db.career(newcomer).reputation==48);
        LapRun promotion(track,-43,true,temp,r.car,newcomer,r.session);
        promotion.seek(2,1.2);
        promotion.trial.flush();
        r.pose=promotion.car.state();
        r.trial=promotion.trial.read();
        CHECK(r.trial.reputationAfter==50 && db.career(newcomer).rankNumber()==2);
        auto promoted=capture("lap-promotion");
        r.camera=Camera::cabin;
        r.performance=true;
        capture("lap-cabin");
        r.details=true;
        capture("lap-telemetry");
        r.performance=r.details=false;
        r.camera=Camera::chase;
        r.trial.reputationAfter.reset();
        CHECK(changed(promoted,capture(nullptr))>100);
        // Come through the last chicane with a real time penalty. Let the
        // next car through, with the HUD turned off at the physical flag.
        r.trial={};
        r.car=Car::cala;
        r.session={Discipline::race,1,2};
        auto before=db.career(id);
        LapRun cut(track,-43,false,temp,r.car,id,r.session);
        Image provisional;
        unsigned atFlag=0;
        bool notified=false;
        for(int i=0;i<300*FixedClock::hz && !cut.race->complete();++i) {
            if(cut.race->pending()) cut.step({});
            else cut.step(approachShortcut(*cut.race,cut.car,6600.f,busStopOffset,true));
            if(notified && (atFlag || !cut.race->pending())) continue;
            auto field=cut.field();
            if(field.entries[0].cuts!=2) continue;
            r.pose=cut.car.state();
            r.time=float(cut.ticks)/FixedClock::hz;
            r.race=field;
            if(!notified) {
                CHECK(!r.race.pending());
                capture("cut-warning");
                auto warning=renderer.metrics().latest;
                CHECK(!warning.raceCrossing && warning.penalty==field.entries[0].penalty && warning.trackCuts==2);
                CHECK(!warning.classificationPending);
                notified=true;
            } else if(r.race.pending()) {
                CHECK(!r.race.reward.credits && !r.race.reputationAfter && db.career(id)==before);
                r.hud=false;
                atFlag=r.race.position;
                provisional=capture("adjudication");
                auto submitted=renderer.metrics().latest;
                CHECK(submitted.classificationPending && submitted.raceCrossing==field.entries[0].crossing);
                CHECK(submitted.elapsed>=submitted.raceCrossing && submitted.elapsed<submitted.raceCrossing+submitted.penalty);
                r.paused=true;
                CHECK(changed(provisional,capture("adjudication-paused"))>100);
                r.paused=false;
            }
        }
        r.race=cut.field();
        CHECK(atFlag==2 && r.race.complete() && r.race.position==3);
        CHECK(r.race.reward.credits && db.career(id).races==before.races+1);
        CHECK(r.race.reputationAfter==db.career(id).reputation && !r.race.entries[0].best);
        CHECK(db.career(newcomer).reputation==50);
        r.paused=true;
        CHECK(changed(provisional,capture("adjudicated"))>10000);
        auto result=renderer.metrics().latest;
        CHECK(!result.classificationPending && result.racePosition==r.race.position);
        CHECK(result.raceCrossing+result.penalty==result.elapsed && result.elapsed==r.race.seconds);
        std::printf("Last chicane | P%u -> P%u | %.3f + %.1f = %.3f | %u CR %u REP\n",
            atFlag,r.race.position,r.race.entries[0].crossing,r.race.entries[0].penalty,
            r.race.seconds,r.race.reward.credits,r.race.reward.reputation);
    }
    fs::remove_all(temp);
    renderer.drain();
    checkTerrain(renderer,track);
    std::printf("Guide %u px, wet weather %u px, sweep %u px, crush %u px. Receipts rendered.\n",
        changed(plain,line),changed(plain,rain),changed(sweep,after),changed(intact,broken));
}
