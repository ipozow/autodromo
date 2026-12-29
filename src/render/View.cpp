#include "View.hpp"
#include "DriverRig.hpp"
#include "GarageLayout.hpp"
#include "Windscreen.hpp"
#include "PitRig.hpp"
#include "Optics.h"
#include "sim/Tire.hpp"
#include "../../shaders/Damage.h"
namespace autodromo {
unsigned wheelWarning(const Pose& pose,int corner) {
    const auto& w=pose.wheels[corner];
    return (pose.damage.punctured(corner)?LowPressure:0u) |
           (WheelHeat::grip(w.tireC)<1.f?HotTread:0u) |
           (WheelHeat::fade(w.brakeC)>0.f?BrakeFade:0u);
}
namespace {
V4 lampState(const Pose& p) {
    // Average across the beam footprint. Individual lens segments are
    // evaluated separately at their own mounting points in the shader.
    auto transmission=[](float crush) {
        float t=saturate((crush-.34f)/.53f);
        return 1.f-t*t*(3.f-2.f*t);
    };
    return {p.height+p.heave,std::tan(p.roadPitch+p.pitch),transmission(p.damage.front),
            transmission(p.damage.rear)*(brakeLampsOn(p.brake)?1.f:.082f)};
}
// Resolve the two horizontal silhouettes once per vehicle pair. The
// receiver then needs only a few interval tests per visible beam.
// Poses can be from the live simulation, an interpolated duel or a tape.
void projectBeams(FrameData& frame,const Request& request) {
    auto pose=[&](unsigned i)->const Pose& {
        return i?request.race.opponents[i-1]:request.pose;
    };
    for(unsigned i=0;i<fieldSize;++i) {
        auto& screen=frame.beams[i];
        screen.source=i;
        if(!request.race.onTrack(i)) continue;
        auto& from=pose(i);
        auto lamp=frame.lamps[i];
        if(!lamp.z || from.tumble.active) continue;
        V2 f=direction(from.heading),r=rightOf(f);
        for(unsigned j=0;j<fieldSize;++j) {
            if(i==j || !request.race.onTrack(j)) continue;
            auto& car=pose(j);
            V2 offset=car.position-from.position;
            float depth=simd_dot(f,offset)-2.04f;
            if(depth<=.15f || depth>(i?74.f:118.f)) continue;
            float x=simd_dot(r,offset);
            if(std::abs(x)>5.9f+.443f*depth) continue;
            V2 axis=direction(car.heading);
            V2 a=V2{simd_dot(r,axis),simd_dot(f,axis)}*2.024f;
            V2 b=V2{simd_dot(r,rightOf(axis)),simd_dot(f,rightOf(axis))}*.923f;
            V2 lo{100,100},hi{-100,-100};
            float near=depth;
            for(auto corner:{a+b,a-b,b-a,-a-b}) {
                float z=std::max(.12f,depth+corner.y);
                V2 slope=V2{x+.67f+corner.x,x-.67f+corner.x}/z;
                lo=simd_min(lo,slope);
                hi=simd_max(hi,slope);
                near=std::min(near,z);
            }
            float bottom=car.height+car.heave-lamp.x-lamp.y*(depth+2.04f)-.578f;
            if(bottom>1.f+.075f*depth || bottom<-2.3f-.18f*depth) continue;
            float inv=1.f/std::max(1.f,depth);
            float height=car.tumble.active?1.7f:1.21f;
            screen.stop[j]={{lo.x,lo.y,hi.x,hi.y},
                            {near,.165f*inv+.005f,(bottom+.023f)*inv,(bottom+height)*inv}};
            screen.mask|=1u<<j;
        }
    }
}
void frustum(FrameData& frame) {
    auto t=simd_transpose(frame.vp);
    for(int i=0;i<6;++i) {
        V4 plane=t.columns[3]+t.columns[i/2]*(i%2?-1.f:1.f);
        if(i==4) plane=t.columns[2];
        frame.planes[i]=plane/simd_length(xyz(plane));
    }
}
void placeParts(M4 (&model)[PartCount],const Pose& p,Car car,float sweep,TyrePatch* patch=nullptr,WheelGround road={}) {
    V3 center=xz(p.position,p.height);
    constexpr V3 up{0,1,0}, x{1,0,0}, z{0,0,1};
    M4 yaw=rotation(-p.heading,up);
    M4 root=translation(center)*yaw*rotation(p.roadRoll,z)*rotation(p.roadPitch,x);
    M4 chassis=translation(up*(Suspension::cgHeight+p.heave))*rotation(p.roll,z)*rotation(p.pitch,x)*translation(-up*Suspension::cgHeight);
    model[Static]=matrix_identity_float4x4;
    model[Body]=root*chassis;
    if(p.tumble.active) {
        model[Body]=translation(center+up*(p.heave+Suspension::cgHeight))
            *simd_matrix4x4(p.tumble.orientation)*translation(-up*Suspension::cgHeight);
    }
    if(road.track && road.segment<0) road.segment=road.track->project(p.position).segment;
    for(int i=0;i<4;++i) {
        auto offset=Vehicle::wheelOffset(i);
        V3 pivot{offset.x,Vehicle::radius,-offset.y};
        auto& w=p.wheels[i];
        auto& d=p.damage;
        float bent=d.tires[i]*(i<2?d.front:d.rear);
        V3 shunt{(i%2?-.035f:.035f)*d.tires[i],0,(i<2?.11f:-.11f)*bent};
        auto base=p.tumble.active?model[Body]:root;
        auto hub=base*translation(pivot+up*(p.tumble.active?0.f:w.lift)+shunt)*rotation(-w.steer,up);
        if(w.deflation>0) {
            float bend=(i%2?1.f:-1.f)*(.035f+.12f*p.damage.drive)*w.deflation;
            hub=hub*rotation(bend,z);
        }
        model[HubFrontLeft+i]=hub*translation(-pivot);
        model[FrontLeft+i]=hub*rotation(-w.angle,x)*translation(-pivot);
        if(patch) {
            // The road's up vector precedes sprung roll, pitch and hub
            // damage. Include both camber and spin in its inverse rotation.
            const auto& wheel=model[FrontLeft+i];
            float preload=Suspension::staticLoad(i,car)/Suspension::tireRate;
            KerbContact support{xyz(root.columns[1]),w.load/Suspension::tireRate};
            if(p.tumble.active) support.compression=0;
            else if(road.track) {
                float freeRadius=Vehicle::radius-Damage::flatRadiusLoss*w.deflation+preload;
                support=kerbContact(*road.track,road.segment,xyz(hub.columns[3]),support.up,
                                    Vehicle::radius+w.lift,freeRadius,support.compression);
            }
            auto axis=simd_transpose(wheel)*vec4(support.up,0);
            patch->up[i]=vec4(xyz(axis),support.compression);
            patch->preload[i]=preload;
        }
    }
    float wheelAngle=-p.steer*8.f;
    M4 body=model[Body];
    model[Steering]=body*translation(pilot::wheel)*rotation(wheelAngle,pilot::column())*translation(-pilot::wheel);
    model[Helmet]=body*pilot::headPose(p.steer,p.yawRate,p.pitch,p.roll,p.speed);
    model[Torso]=body;
    for(int j=0;j<2;++j) {
        auto pose=pilot::solve(wheelAngle,j?1.f:-1.f);
        model[UpperLeft+j]=body*pose.upper;
        model[ForeLeft+j]=body*pose.fore;
        model[GloveLeft+j]=body*pose.hand;
        model[DigitsLeft+j]=body*pose.digits;
        model[ThumbLeft+j]=body*pose.thumb;
        model[WiperLeft+j]=body*windscreen::pose(j?1.f:-1.f,car,sweep);
    }
}
void placeCar(FrameData& f,const Pose& p,Car car,WheelGround road={}) {
    f.conditions.w=float(unsigned(car));
    placeParts(f.model,p,car,f.conditions.y,&f.patch,road);
    auto& d=p.damage;
    f.panels={d.front,d.rear,d.left,d.right};
    for(int i=0;i<4;++i) {
        f.tyres[i]=p.wheels[i].deflation;
        f.treadWear[i]=p.wheels[i].wear;
        f.rotors[i]=p.wheels[i].brakeC;
        f.pickup[i]=p.wheels[i].pickup;
        f.warning[i]=wheelWarning(p,i);
    }
    const auto& data=spec(car);
    float power=data.electric()?p.powerKW/(p.powerKW<0?data.regenKW:data.peakKW()):0.f;
    f.power={d.drive,p.battery,power,data.electric()?1.f:0.f};
    DrivingAids acting{false,p.tractionActive,p.stabilityActive,p.absActive};
    f.readout={data.electric()?p.powerKW:p.rpm,data.shiftRPM/data.redline,0,float(acting.mask())};
    auto& hit=p.strike;
    f.strike=vec4(xz(hit.origin,hit.height),hit.age);
    static_assert(float(FragmentLifetimeMs)/1000.f==Impact::lifetime);
    f.impulse={hit.normal.x,hit.normal.y,hit.active()?hit.deltaV:0.f,hit.peakDeltaV};
    f.slide={hit.carry.x,hit.carry.y,hit.gradient.x,hit.gradient.y};
    V3 center=xz(p.position,p.height);
    f.vehicle=vec4(center,1);
    f.forward=vec4(xz(direction(p.heading)*std::cos(p.roadPitch),std::sin(p.roadPitch)),0);
    if(f.conditions.x>0.f) {
        // Plane follows the road independently of pitch and roll from the springs.
        const auto ground=rotation(-p.heading,V3{0,1,0})*rotation(p.roadRoll,V3{0,0,1})*
                          rotation(p.roadPitch,V3{1,0,0});
        f.roadPlane=ground.columns[1];
    }
    f.brake=p.brake;
}
Pose atShutterOpen(const Pose& p,float shutter) {
    Pose open=p;
    auto forward=direction(p.tumble.active?p.heading:p.heading-.5f*shutter*p.yawRate);
    open.position-=shutter*(p.speed*forward+p.lateral*rightOf(forward));
    float slope=p.speed*std::sin(p.roadPitch)+p.lateral*std::sin(p.roadRoll);
    open.height-=shutter*slope;
    if(p.tumble.active) {
        open.heave-=shutter*(p.tumble.vertical-slope);
        float omega=simd_length(p.tumble.omega);
        if(omega>1.e-5f) {
            auto dq=simd_quaternion(-shutter*omega,p.tumble.omega/omega);
            open.tumble.orientation=simd_normalize(simd_mul(dq,p.tumble.orientation));
        }
    }
    open.heading-=shutter*p.yawRate;
    for(auto& wheel:open.wheels) wheel.angle-=shutter*wheel.speed;
    return open;
}
// Keep a chase lens on the track side of concrete and catch fencing. Ease
// the last metre, and gain height when a spin leaves little room to follow.
// Both shutter poses must follow the same constraint to avoid streaking.
void keepOnTrack(V3& eye,V3& look,V3 center,const Track& track,int segment) {
    auto stations=track.stations();
    if(segment<0) segment=track.project(horizontal(center)).segment;
    float along=simd_dot(horizontal(eye-center),stations[segment].forward);
    int count=int(stations.size());
    int hint=(segment+count+int(std::round(along/track.spacing())))%count;
    auto hit=track.project(horizontal(eye),hint);
    float side=hit.offset<0?-1.f:1.f;
    float offset=std::abs(hit.offset);
    float safe=hit.road.boundary(side)-.61f;
    float soft=safe-1.18f;
    if(offset>soft) {
        float adjusted=safe-1.18f*std::exp(-(offset-soft)/1.18f);
        eye+=xz(rightOf(hit.road.forward)*(side*(adjusted-offset)));
        float tight=saturate((5.21f-simd_length(horizontal(eye-center)))/3.82f);
        tight*=tight*(3-2*tight);
        eye.y+=tight*1.45f;
        look=look+(center+V3{0,.54f,0}-look)*(.89f*tight);
    }
    eye.y=std::max(eye.y,hit.height()+1.336f);
}
// A trackside camera pans about one fixed point. With graphs open, centre
// the optical axis in the available area and fit the projected extents of
// the car and its nearby reference. This preserves real camera parallax.
M4 reviewProjection(const Request& req,const FrameData& frame,const M4& view,float vertical,float aspect) {
    const float scale=hudScale(req.width,req.height);
    const float w=req.width/scale,h=req.height/scale;
    const float left=reviewLeft,right=reviewRight;
    float roomX=std::max(.12f,1.f-(left+right+22)/w);
    float roomY=std::max(.12f,1.f-(reviewBottom+48)/h);
    float slope=std::tan(vertical*.5f);
    auto fit=[&](const M4& model,float weight) {
        float required=0.f;
        const M4 transform=view*model;
        for(float x:{-1.08f,1.08f})
            for(float y:{-.06f,1.5f})
                for(float z:{-2.46f,2.5f}) {
                    const auto q=transform*V4{x,y,z,1};
                    float radius=std::max(std::abs(q.x)/(aspect*roomX),std::abs(q.y)/roomY);
                    required=std::max(required,radius/std::max(1.f,-q.z));
                }
        slope=std::max(slope,std::lerp(slope,std::min(required,1.29f),weight));
    };
    fit(frame.model[Body],1);
    if(req.trial.hasGhost) {
        const auto& g=req.trial.ghost;
        const auto distance=simd_distance(g.position,req.pose.position);
        if(distance<10.f) {
            const auto root=translation(xz(g.position,g.height))*rotation(-g.heading,V3{0,1,0})*
                rotation(g.roadRoll,V3{0,0,1})*rotation(g.roadPitch,V3{1,0,0});
            fit(root,saturate((10.f-distance)/5.f));
        }
    }
    M4 result=reversePerspective(2.f*std::atan(slope),aspect,.047f,14500.f);
    result.columns[2].x=-(left-right)/w;
    result.columns[2].y=-(reviewBottom-24)/h;
    return result;
}
V4 rainState(const Request& req,float t) {
    auto c=req.session.climate(req.weatherTime()+(t-req.time));
    if(req.garage) return {};
    if(c.wipers()==Weather::dry) return {c.film,0,0,0};
    float cycle=wiperClock::cycle(c.wipers()==Weather::storm,t);
    return {c.film,.5f-.5f*std::cos(tau*c.phase(t)),cycle,0};
}
void positionCamera(FrameData& f,const Request& req,const Pose& p,const Track& track,int segment,float shutter=0) {
    if(req.service()) {
        const auto& entry=req.race.entries[0];
        float total=float(std::max(12.,entry.serviceTotal));
        pit::Change phase(std::clamp(total-float(entry.serviceLeft),0.f,total),total);
        Pose level{};
        level.damage=p.damage;
        level.height=phase.lift;
        level.dirt=p.dirt;
        level.wheels=p.wheels;
        level.brake=1.f;
        if(phase.fresh) level.damage.tires={};
        for(auto& wheel:level.wheels) {
            if(phase.fresh) wheel.deflation=wheel.pickup=wheel.wear=0;
            wheel.steer=wheel.lift=0;
            wheel.load=0;
        }
        placeCar(f,level,req.car);
        phase.rig(f);
        phase.wheels(f);
        if(req.photo.active) req.photo.project(f,req.tv.eye,req.tv.aim,phase.t);
        else phase.camera(f,float(req.width)/req.height);
        return;
    }
    if(req.inspecting) {
        // Transfer damage to a level inspection floor. No interpolation of
        // race position, track banking or suspension transients into the stand.
        InspectionLayout layout(req.width,req.height);
        Pose parked;
        parked.damage=p.damage;
        parked.dirt=p.dirt;
        parked.strike.peakDeltaV=p.strike.peakDeltaV;
        for(int i=0;i<4;++i) {
            auto& w=parked.wheels[i];
            w=p.wheels[i];
            w.load=Suspension::staticLoad(i,req.car);
            w.lift=-Damage::flatRadiusLoss*w.deflation;
            if(w.deflation>0) {
                parked.heave+=w.lift*.25f;
                parked.roll+=(i%2?1.f:-1.f)*w.lift/(4*Vehicle::halfAxle);
                parked.pitch+=(i<2?1.f:-1.f)*w.lift/(2*(Vehicle::front+Vehicle::rear));
            }
        }
        placeCar(f,parked,req.car);
        const float a=req.inspectionAngle;
        V3 eye{7.5f*std::sin(a),2.24f,-7.5f*std::cos(a)},look{0,.64f,0};
        auto box=layout.orbit;
        float aspect=float(req.width)/req.height;
        float slope=std::max(2.91f*req.width/(box.w*layout.scale*aspect),
                             1.395f*req.height/(box.h*layout.scale))/7.5f;
        auto lens=reversePerspective(2*std::atan(slope),aspect,.1f,80.f);
        lens.columns[2].x=1.f-2.f*(box.x+.5f*box.w)*layout.scale/req.width;
        lens.columns[2].y=2.f*(box.y+.5f*box.h)*layout.scale/req.height-1.f;
        f.vp=lens*lookAt(eye,look);
        f.eyeTime=vec4(eye,req.time);
        return;
    }
    if(req.garage) {
        GarageCanvas layout(req.width,req.height,req.touch.screen);
        const float turn=req.garage->orbit;
        const float blend=req.garage->transition;
        const float angle=degrees(-53.f)+turn+blend*.19f;
        float distance=7.65f+std::abs(blend)*.33f;
        V3 eye{distance*std::sin(angle),1.86f,-distance*std::cos(angle)};
        V3 look{0,.625f,0};
        Pose parked{};
        for(int i=0;i<4;++i) parked.wheels[i].load=Suspension::staticLoad(i,req.car);
        parked.wheels[0].steer=parked.wheels[1].steer=.105f;
        placeCar(f,parked,req.car);
        float aspect=float(req.width)/req.height;
        float slope=std::max(2.49f*req.width/(layout.w*layout.scale*aspect*.622f),
                             1.19f*req.height/(layout.h*layout.scale*.54f))/7.65f;
        bool shop=req.garage->page==GaragePage::hub;
        if(shop) slope*=1.30f;
        auto lens=reversePerspective(2*std::atan(slope),aspect,.1f,80.f);
        lens.columns[2].x=1.f-2.f*(layout.x+layout.w*(shop?.682f:.647f))*layout.scale/req.width;
        lens.columns[2].y=2.f*(layout.y+layout.h*(shop?.48f:.436f))*layout.scale/req.height-1.f;
        f.vp=lens*lookAt(eye,look);
        f.eyeTime=vec4(eye,0);
        return;
    }
    placeCar(f,p,req.car,{shutter?nullptr:&track,segment});
    V3 center=xyz(f.vehicle),forward=xyz(f.forward),right=xz(rightOf(direction(p.heading)));
    constexpr V3 up{0,1,0};
    V3 eye,look;
    float fov;
    switch(req.activeCamera()) {
        case Camera::trackside: {
            if(req.tv.active) {
                eye=req.tv.eye;
                look=req.tv.aim;
                fov=req.tv.fov;
                if(shutter) {
                    const auto& focus=req.tv.subject?req.race.opponents[req.tv.subject-1]:req.pose;
                    V2 dir=direction(focus.heading);
                    V3 delta=xz(dir*focus.speed+rightOf(dir)*focus.lateral,focus.speed*std::sin(focus.roadPitch))*shutter;
                    look-=delta;
                    if(req.tv.lens!=Lens::trackside) eye-=delta;
                }
                break;
            }
            eye=req.observer;
            look=center+up*.51f+forward*.24f;
            float gap=0;
            if(req.trial.hasGhost) {
                V3 other=xz(req.trial.ghost.position,req.trial.ghost.height);
                auto separation=other-center;
                gap=simd_length(separation);
                float influence=saturate((20.f-gap)*.087f);
                look+=separation*(.42f*influence);
                gap*=influence;
            }
            float range=std::max(1.f,simd_distance(eye,look));
            // A replay has a fixed roadside pivot. Tighten the long shot
            // gradually so the car still reads in the 512 px inset as it
            // enters and exits the bend. Keep space for the reference lap.
            bool replay=req.clip.turn!=0;
            float radius=(replay?2.90f+.005f*range:2.98f+.015f*range)+.32f*gap;
            fov=std::clamp(2.f*std::atan(radius/range)*180.f/pi,replay?3.8f:5.2f,60.f);
            break;
        }
        case Camera::cabin:
            eye=xyz(f.model[Body]*vec4(pilot::eye+pilot::headTravel(p.pitch,p.roll),1));
            look=eye+forward*7.8f-up*(1.236f-1.9f*p.pitch);
            fov=65.f; break;
        case Camera::quarter:
            eye=center-forward*5.43f+right*4.56f+up*1.49f;
            look=center-forward*.45f+up*.79f;
            fov=35.f; break;
        case Camera::nose:
            // Mount the lens to the chassis and compensate part of the pitch.
            eye=xyz(f.model[Body]*V4{0,.963f,-.977f,1});
            look=eye+forward*8.f-up*(.71f-4.1f*p.pitch);
            fov=55.f; break;
        case Camera::front:
            eye=center+forward*6.45f+up*1.94f+right*std::clamp(1.7f*p.yawRate,-1.4f,1.4f);
            look=center-forward*3.6f+up*.63f;
            fov=41.f; break;
        default:
            float speed=saturate(std::abs(p.speed)/65.f);
            // Follow some of the travel direction during a slide. The rear
            // stepping out is visible before the driver has to unwind.
            float slip=std::atan2(p.lateral,std::max(8.f,p.speed));
            float drift=std::copysign(std::max(0.f,std::abs(slip)-degrees(2.5f)),slip)
                        *saturate((p.speed-6.f)/10.f);
            float swing=std::clamp(.84f*drift-p.yawRate*.11f,-.47f,.47f);
            V3 tangent=xz(direction(p.heading+swing)*std::cos(p.roadPitch),std::sin(p.roadPitch));
            eye=center-tangent*(6.53f+.39f*speed)+up*(2.26f+.13f*speed+p.heave*.34f);
            look=center+forward*(3.82f+speed*2.9f)+up*.53f+right*std::clamp(3.2f*drift,-1.3f,1.3f);
            fov=46.f+speed*3.f;
    }
    // Keep a stable horizon on impact and pull back enough to frame
    // a complete roll, including for an in-car camera mounted upside down.
    if(p.tumble.active && req.camera!=Camera::trackside) {
        // A chassis can spin several radians per second. Anchor the lens
        // to the circuit heading and keep the vehicle between it and the
        // wall, even on the inverted side of the turn.
        auto here=track.project(p.position,segment);
        auto anchor=track.at(here.road.distance-7.55f);
        float inset=std::min(.76f*std::abs(here.offset),anchor.width-.65f);
        eye=anchor.world(std::copysign(inset,here.offset),3.4f+.44f*p.heave);
        look=center+up*(.69f+p.heave)+xz(here.road.forward)*.62f;
        fov=48.f;
    }
    if((p.tumble.active && !req.tv.active) || req.camera==Camera::chase || req.camera==Camera::front || req.camera==Camera::quarter)
        keepOnTrack(eye,look,center,track,segment);
    float aspect=float(req.width)/req.height;
    float vertical=degrees(fov);
    if(aspect<1.45f) vertical=2*std::atan(std::tan(vertical*.5f)*1.45f/aspect);
    if(req.photo.active) {
        req.photo.project(f,eye,look,req.time);
        return;
    }
    const auto view=lookAt(eye,look);
    const bool fit=req.hud && req.clip.trace && req.camera==Camera::trackside;
    auto lens=fit?reviewProjection(req,f,view,vertical,aspect):reversePerspective(vertical,aspect,.047f,14500.f);
    f.vp=lens*view;
    f.eyeTime=vec4(eye,req.time);
}
}
void paintCar(FrameData& f,const Pose& pose,unsigned id,Livery paint,bool showroom,unsigned sponsor) {
    f.paintShop=f.customPaint=f.livery={};
    f.patina={0,showroom?0.f:pose.worstWear(),showroom?0.f:pose.dirt,0};
    auto linear=[](unsigned rgb){
        V3 c=V3{float((rgb>>16)&255),float((rgb>>8)&255),float(rgb&255)}/255.f;
        return c*(c*(c*.305306f+.682171f)+.012523f);
    };
    constexpr unsigned accent[]{0,0x06E0C4,0xFF6817,0xDC2749};
    if(id) sponsor=(id-1)%3+1;
    if(sponsor>=sponsors.size()) sponsor=0;
    f.sponsor=vec4(linear(accent[sponsor]),float(sponsor));
    if(id) {
        // Match an entrant by identity, never by grid slot or race order.
        // The TV director swaps the active car and a rival at a cut, so
        // set every paint channel even on a previously player-owned frame.
        constexpr unsigned rims[]{0,0xb3ac91,0x393b42,0x626878,0xe3edf5,0xe3b462};
        static_assert(std::size(rims)==fieldSize);
        f.livery=vec4(linear(entrants[id].paint),float(entrants[id].number));
        f.patina.x=float(id);
        f.paintShop={id==2?1.f:0.f,0,float(rims[id]),float(accent[sponsor])};
        return;
    }
    if(paint.valid()) {
        f.customPaint=vec4(linear(paints[paint.color].rgb),paint.hasNumber(sponsor)?float(paint.number):0.f);
        f.paintShop={float(paint.finish),float(paints[paint.accent].rgb),
                     float(paints[paint.rims].rgb),float(paints[paint.calipers].rgb)};
        f.patina.x=float(paint.design);
        f.patina.w=paint.color?1.f:0.f;
    }
}
FrameData makeFrame(const Request& req,const Atmosphere& atmosphere,V3 probe,unsigned internalW,unsigned internalH,
                    const Track& track,int segment) {
    const auto& p=req.pose;
    FrameData f{};
    f.conditions=rainState(req,req.time);
    if(f.conditions.x>0 && req.race.active() && !req.showroom()) {
        f.spray[0]=req.race.spray.left;
        f.spray[1]=req.race.spray.right;
    }
    positionCamera(f,req,p,track,segment);
    const auto paint=req.garage?req.garage->session.paint:req.session.paint;
    paintCar(f,p,0,paint,req.garage,req.garage?req.garage->session.sponsor:req.session.sponsor);
    auto setup=req.garage?req.garage->session.setup:req.session.timed()?req.session.setup.stock():req.session.setup;
    auto& box=req.race.entries[0];
    f.tireSet={float(req.race.active() && !req.garage?box.compound:setup.compound),
               float(box.fitting),float(setup.pressure),0};
    if(req.service() && f.service.x>=5.85f) {
        f.patina.y=0;
        f.treadWear=Float4{};
        f.tireSet.xy=f.tireSet.yx;
    }
    f.inverseVP=simd_inverse(f.vp);
    if(!req.showroom() && !req.lesson.frozen() && req.motion && (!req.paused || (req.clip.turn && !req.clip.still))) {
        // Slow motion shortens exposure in race time. A still remains sharp
        // and fast-forward never doubles the smear across scene cuts.
        float shutter=(req.tv.active?std::clamp(req.tv.speed,.25f,1.f):1.f)/144.f;
        f.shutterSeconds=shutter;
        Pose open=atShutterOpen(p,shutter);
        FrameData start{};
        start.conditions=rainState(req,req.time-shutter);
        positionCamera(start,req,open,track,segment,shutter);
        for(unsigned i=0;i<PartCount;++i) f.shutterOpen[i]=start.vp*start.model[i];
    }
    V3 focus=xyz(f.vehicle)+xyz(f.forward)*16.f;
    auto sun=atmosphere.sun;
    auto climate=req.climate();
    float clouds=climate.overcast;
    f.climate={climate.rain,clouds,0,0};
    V3 beam=atmosphere.direct,ambient=atmosphere.diffuse;
    float exposure=atmosphere.exposure;
    if(!req.showroom() && (req.dayCycle() || req.selectedLight==Light::night)) {
        // Compress a full day into six minutes. The starting preset sets
        // the hour angle. Change from solar to lunar shadows only after
        // the solar disc has disappeared, with a twilight interval.
        float hour=req.selectedLight==Light::night?pi:req.selectedLight==Light::sunset?1.59f:
                   req.selectedLight==Light::afternoon?1.21f:.47f;
        if(req.dayCycle()) hour+=tau*req.weatherTime()/360.f;
        float h=.08f+.72f*std::cos(hour);
        float daylight=easeBetween(-.14f,.23f,h),night=1-easeBetween(-.21f,.065f,h);
        float sunset=1-easeBetween(.005f,.38f,std::abs(h));
        float elevation=std::max(.027f,std::abs(h));
        float azimuth=hour-1.18f+(h<-.11f?pi:0.f);
        sun=xz(direction(azimuth)*std::sqrt(1.f-elevation*elevation),elevation);
        float path=1.f/std::max(.024f,h);
        beam=V3{1.25f,1.2f,1.17f}*V3{std::exp(-.056f*path),std::exp(-.12f*path),std::exp(-.26f*path)}*
             easeBetween(-.008f,.055f,h);
        beam+=V3{.016f,.024f,.042f}*(1-easeBetween(-.32f,-.11f,h));
        V3 blue{.177f,.265f,.397f},amber{.206f,.122f,.092f},moon{.009f,.014f,.029f};
        ambient=simd_mix(moon,simd_mix(blue,amber,sunset),daylight);
        ambient+=V3{.037f,.022f,.043f}*sunset*(1-night);
        exposure=std::lerp(1.02f,1.85f,1-daylight)+.72f*night;
        f.climate.z=night;
        f.climate.w=h+2.f;
    }
    M4 lightView=lookAt(sun*157.f,V3{0,0,0});
    V4 origin=lightView*vec4(focus,1);
    // Snap the moving sun projection to shadow texels to limit shimmering.
    constexpr float extent=SunRadius, texel=extent*2.f/float(SunPixels);
    lightView.columns[3].x-=std::round(origin.x/texel)*texel;
    lightView.columns[3].y-=std::round(origin.y/texel)*texel;
    lightView.columns[3].z-=origin.z+157.f;
    f.lightVP=ortho(extent,extent,1,1+SunDepth)*lightView;
    // The small map follows its caster continuously. The direction is
    // computed near the origin even on a kilometre-scale circuit.
    constexpr float closeRadius=float(CarSunRadiusCM)*.01f;
    // Centre on the pitched, sprung body. Offsetting the contact point
    // along world Y clips a corner of the caster on steep gradients.
    V3 canopy=xyz(f.model[Body]*V4{0,.69f,0,1});
    // Fit the two light-space axes independently to the projected body.
    // Under a high sun, align one axis with the projected chassis. Low
    // sunlight can coincide with the direction of travel over a crest,
    // so use world up for that entire preset. Both choices avoid a flip
    // during a turn. The spherical bound clips unused box corners.
    const V3 upAxis=sun.y>.49f?xyz(f.model[Body].columns[2]):V3{0,1,0};
    auto casterView=lookAt(sun*4.2f,V3{},upAxis);
    auto shape=casterView*f.model[Body];
    V4 extent4=1.20f*simd_abs(shape.columns[0])+.92f*simd_abs(shape.columns[1])
              +2.49f*simd_abs(shape.columns[2]);
    V2 halfSize{std::min(closeRadius,extent4.x),std::min(closeRadius,extent4.y)};
    // Every receiver and camera shares the same live player shadow map.
    // Scale the two offsets by its mean world-space texel pitch.
    float pitch=(halfSize.x+halfSize.y)*(.5f/closeRadius);
    f.carSunFilter=V4{halfSize.x,halfSize.y,.0016f*pitch,.000057f*pitch};
    f.carLightVP=ortho(halfSize.x,halfSize.y,1,1+CarSunDepth)*casterView*translation(-canopy);
    if(req.showroom()) {
        // There is no circuit in the studio. Reuse both shadow targets for
        // the softboxes, keeping the lamps fixed as the camera orbits.
        auto stage=[&](V3 direction) {
            return ortho(closeRadius,closeRadius,1,1+CarSunDepth)*
                   lookAt(unit(direction)*4.2f,V3{})*translation(-canopy);
        };
        f.lightVP=stage(V3{-.47f,.625f,-.623f});
        f.carLightVP=stage(V3{1,1,1});
    }
    f.sun=vec4(sun,0);
    // Move incident energy from the sun disc to the overcast sky. Keep
    // sunset colour in the thin cloud layer and lose it in the downpour.
    V3 direct=directSun(clouds)?beam*square(1-.94f*clouds):V3{};
    V3 cloud=V3{.76f,.856f,1.f}*(simd_reduce_add(ambient+.268f*beam)/3.f);
    V3 sky=ambient+(cloud-ambient)*clouds;
    f.direct=vec4(direct,0);
    f.sky=vec4(sky,atmosphere.skyShift);
    if(f.climate.w>0) {
        // Point the dense arc of the atmospheric map at the primary
        // lens. All other views share its projection, including mirrors.
        auto ray=f.inverseVP*V4{0,0,0,1};
        V2 horizon=ray.xz-f.eyeTime.xz*ray.w;
        if(simd_length_squared(horizon)>1.e-8f)
            f.sky.w=std::atan2(horizon.y,horizon.x)/tau;
    }
    f.probe=vec4(probe,1);
    f.inCabin=!req.showroom() && req.activeCamera()==Camera::cabin;
    f.column=vec4(pilot::wheel,pilot::column().y/pilot::column().z);
    f.speedKmh=p.kmh();
    f.revFraction=p.rpm/spec(req.car).redline;
    f.readout.z=float(req.session.aids.mask());
    f.gear=p.gear;
    f.heave=p.heave;
    f.timing=V4{float(std::lround(req.trial.elapsed*1000.)),float(req.trial.lap),
                req.trial.phase==TrialPhase::timed?1.f:0.f,float(std::lround(req.trial.last*1000.))};
    f.photometry=V4{req.showroom()?.31f:exposure*(1+.13f*clouds),1,1,1};
    if(req.photo.active) {
        auto& dial=req.photo.value;
        float bias=.014f*dial[Photo::warmth];
        f.photometry*=V4{std::exp2(dial[Photo::exposure]),std::exp2(bias*.72f),1,std::exp2(-bias)};
    }
    f.comparison=V4{float(std::lround(req.trial.delta*1000.)),
                    float(std::lround(req.trial.reference*1000.)),float(req.trial.sector+1),
                    float(unsigned(req.trial.phase))};
    static_assert(rivals==RivalCapacity);
    auto contact=[](const Pose& pose) {
        float load=0.f;
        for(auto& wheel:pose.wheels) load+=wheel.load;
        // The normal lean is relative to the road. In free flight use the
        // quaternion so a sideways chassis will not stamp four wheel blobs.
        float up=pose.tumble.active?simd_act(pose.tumble.orientation,V3{0,1,0}).y:
            std::cos(pose.roll)*std::cos(pose.pitch);
        return V4{pose.heave,saturate(load/5100.f),up,pose.roll};
    };
    f.groundContact[0]=contact(p);
    f.lamps[0]=lampState(p);
    if(req.race.active()) {
        auto& entry=req.race.entries[0];
        f.raceControl={track.length(),req.race.incident,float(req.race.yellow),float(req.race.countdown())};
        f.race={float(req.race.seconds),float(req.race.position),float(req.race.laps),1};
        f.timing={float(std::lround(1000*std::max(0.,req.race.seconds))),float(entry.lap),
                  req.race.countdown()?0.f:1.f,float(std::lround(entry.last*1000))};
        for(unsigned i=0;i<rivals;++i) {
            if(!req.race.onTrack(i+1)) continue;
            auto& pose=req.race.opponents[i];
            auto dir=direction(pose.heading);
            f.traffic[i]={pose.position.x,pose.position.y,dir.x,dir.y};
            f.lamps[i+1]=lampState(pose);
            f.groundContact[i+1]=contact(pose);
        }
        if(f.climate.z>.001f) projectBeams(f,req);
    }
    f.sizes=V4{float(internalW),float(internalH),float(req.width),float(req.height)};
    if(req.contacts) {
        // Recover depth = scale / metres - bias from the actual projection.
        // Project out the off-axis shift used for showroom and review framing.
        auto rows=simd_transpose(f.vp);
        V3 w=xyz(rows.columns[3]);
        float bias=-simd_dot(xyz(rows.columns[2]),w);
        float scale=rows.columns[2].w+bias*rows.columns[3].w;
        float focal=simd_length(simd_cross(xyz(rows.columns[1]),w))*.5f*internalH;
        f.contactLens={bias,scale,focal,req.showroom()?.68f:1.f};
        if(req.photo.active) f.focusLens.z=-float(req.photo.sample);
        else if(req.tv.active && req.tv.lens!=Lens::helicopter && !req.showroom()) {
            auto& target=req.tv.subject?req.race.opponents[req.tv.subject-1]:req.pose;
            auto centre=xz(target.position,target.height+target.heave+.632f);
            float range=simd_dot(w,centre)+rows.columns[3].w;
            float span=std::abs(simd_dot(w,xz(direction(target.heading))));
            float slab=std::min(.29f*range,.79f+1.41f*span+.43f*std::abs(w.y));
            float stop=req.tv.lens==Lens::trackside?2.2f:1.31f;
            if(req.tv.moment==Moment::pass) stop*=1.54f;
            f.focusLens=focusLens(range,stop,slab,focal,float(internalH));
        }
    }
    frustum(f);
    return f;
}
void placeRival(FrameData& out,const FrameData& camera,const Pose& pose,unsigned id,Car car,WheelGround road) {
    out=camera;
    out.spray[0]=out.spray[1]=V4{};
    placeCar(out,pose,car,road);
    if(id && id<=RivalCapacity) {
        // In a rival draw the original player is an external headlight.
        out.traffic[id-1]={camera.vehicle.x,camera.vehicle.z,camera.forward.x,camera.forward.z};
        std::swap(out.lamps[0],out.lamps[id]);
        std::swap(out.beams[0],out.beams[id]);
        std::swap(out.groundContact[0],out.groundContact[id]);
    }
    out.inCabin=0;
    out.heave=pose.heave;
    out.speedKmh=pose.kmh();
    out.gear=pose.gear;
    out.revFraction=pose.rpm/spec(car).redline;
    out.probe.w=-1; // This car is visible in the local cube.
    paintCar(out,pose,id);
    if(camera.shutterSeconds>0) {
        placeParts(out.shutterOpen,atShutterOpen(pose,camera.shutterSeconds),car,camera.conditions.y);
        for(auto& m:out.shutterOpen) m=camera.shutterOpen[Static]*m;
    }
}
// Reflections follow the actual eye. The central ray uses the optical
// normal of the mount, while each lens retains its wide field of view.
static V3 reflectedRay(const FrameData& main,V3 point,V3 normal) {
    V3 n=unit(xyz(main.model[Body]*vec4(normal,0)));
    V3 incident=unit(point-xyz(main.eyeTime));
    return unit(incident-2.f*simd_dot(incident,n)*n);
}
FrameData mirrorFrame(const FrameData& main) {
    FrameData f=main;
    f.roadPlane.w=0;
    f.route={};
    const auto& body=main.model[Body];
    auto back=-xyz(main.forward);
    auto eye=xyz(main.vehicle)+back*.22f+V3{0,1.13f,0};
    V3 up{0,1,0};
    if(main.inCabin) {
        // Mount the virtual eye ahead of the centre glass. Its principal
        // ray follows the body, including pitch and roll under braking.
        up=xyz(body.columns[1]);
        V3 center=xyz(body*vec4(pilot::mirror,1));
        back=reflectedRay(main,center,pilot::mirrorNormal());
        eye=center-back*rearGlass::setback();
    }
    f.eyeTime=vec4(eye,main.eyeTime.w);
    f.inCabin=0;
    f.shutterSeconds=0;
    f.sizes=V4{mirrorWidth,mirrorHeight,mirrorWidth,mirrorHeight};
    static_assert(float(mirrorWidth)/mirrorHeight==rearGlass::aspect());
    float aperture=main.inCabin?rearGlass::slope():.169f;
    f.vp=reversePerspective(2.f*std::atan(aperture),float(mirrorWidth)/mirrorHeight,.1f,14500.f)*lookAt(eye,eye+back,up);
    f.inverseVP=simd_inverse(f.vp);
    frustum(f);
    return f;
}
std::optional<FrameData> doorMirror(const FrameData& main,bool left) {
    if(!main.inCabin) return {};
    const float side=left?-1.f:1.f;
    const float dent=left?main.panels.z:main.panels.w;
    const auto& body=main.model[Body];
    const float rise=unsigned(main.conditions.w)==unsigned(Car::cala)?1.205f:1.f;
    const V3 center{side*1.032f,.76f+(.894f-.76f)*rise,-.494f};
    auto fold=[&](V3 p){return impact::foldedMirror(p,side,dent,main.impulse.w);};
    auto point=[&](float x,float y) {
        return body*vec4(fold(center+V3{.117f*x,.054f*y*rise,.027f*side*x}),1);
    };
    // Test a conservative rectangle around the non-circular, convex lens.
    auto corners=std::array{point(-1,-1),point(-1,1),point(1,-1),point(1,1)};
    for(auto& plane:main.planes) {
        if(std::all_of(corners.begin(),corners.end(),[&](V4 q){return simd_dot(plane,q)<-.012f;})) return {};
    }
    // Set the nominal aim with a sliver of the rear fender in view. Solve
    // for that reflector's centre normal, then turn it AND the centre ray
    // with the real hinge. A broken mount also rolls the reflected horizon.
    float aim=side*.302f;
    V3 ray{std::sin(aim),-.067f,std::cos(aim)};
    V3 offset=fold(V3{});
    V3 normal=unit(unit(ray)-unit(center-pilot::eye));
    V3 vertical=fold(V3{0,1,0})-offset;
    V3 axis=reflectedRay(main,xyz(point(0,0)),fold(normal)-offset);
    V3 up=xyz(body*vec4(vertical,0));
    V3 eye=xyz(point(0,0))-.265f*axis;
    FrameData f=main;
    f.roadPlane.w=0;
    f.route={};
    f.eyeTime=vec4(eye,main.eyeTime.w);
    f.inCabin=0;
    f.shutterSeconds=0;
    f.sizes={doorWidth,doorHeight,doorWidth,doorHeight};
    // Clip the near side of the housing itself, keeping the rest of the
    // host car as a depth-tested occluder for following traffic.
    f.vp=reversePerspective(2.f*std::atan(.174f),float(doorWidth)/doorHeight,.347f,14500.f)*
         lookAt(eye,eye+axis,up);
    f.inverseVP=simd_inverse(f.vp);
    frustum(f);
    return f;
}
Request tvView(const Request& live,const VideoFrame& recording) {
    Request view=live;
    view.tv=recording.camera;
    view.pose=recording.player;
    view.trial={};
    view.race=recording.field;
    view.retired=false;
    view.clip={};
    view.clip.sound=recording.source;
    view.trail=recording.tyre;
    view.traffic=&recording.traffic;
    view.time=recording.time;
    view.sheet=false;
    view.paused=view.tv.still;
    view.camera=Camera::trackside;
    return view;
}
Request turnView(const Request& live,const TurnReplay& replay,const Track& track,Camera camera,bool still) {
    Request view=live;
    view.sheet=false;
    view.paused=true;
    view.clip=replay.clip;
    view.clip.still=still;
    view.camera=camera;
    view.pose=replay.car;
    view.trail=replay.trail;
    view.trial=replay.timing;
    view.time=float(view.trial.elapsed);
    auto apex=track.at(track.turns()[replay.clip.turn-1].apex);
    view.observer=Trackside::at(apex).eye;
    return view;
}
Request cornerView(const Request& req,const Track& track) {
    const auto& inset=*req.trial.inset;
    TurnReplay replay{};
    replay.timing=req.trial;
    replay.timing.hasGhost=true;
    replay.timing.ghost=inset.ghost;
    replay.timing.inset.reset();
    replay.clip.turn=req.trial.corner;
    replay.car=inset.car;
    auto view=turnView(req,replay,track,Camera::trackside,true);
    view.width=cornerWidth;
    view.height=cornerHeight;
    view.motion=view.hud=false;
    return view;
}
std::optional<GhostData> ghostFrame(const FrameData& main,const Pose& ghost,bool reviewing,WheelGround road) {
    auto center=xz(ghost.position,ghost.height+.68f);
    auto distance=simd_distance(xyz(main.eyeTime),center);
    float separation=simd_distance(horizontal(xyz(main.vehicle)),ghost.position);
    float fade=reviewing?.071f:.45f;
    if(distance>320.f || distance<2.6f || separation<fade) return {};
    for(auto& plane:main.planes)
        if(simd_dot(plane,vec4(center,1)) < -2.72f) return {};
    GhostData frame;
    const auto& damage=ghost.damage;
    frame.panels={damage.front,damage.rear,damage.left,damage.right};
    for(int i=0;i<4;++i) frame.tyres[i]=ghost.wheels[i].deflation;
    frame.vp=main.vp;
    placeParts(frame.model,ghost,Car(unsigned(main.conditions.w)),main.conditions.y,&frame.patch,road);
    frame.eyeExposure=vec4(xyz(main.eyeTime),main.photometry.x);
    frame.sunBrake=vec4(xyz(main.sun),ghost.brake);
    // A soft, conservative hull lets the player see their own trajectory
    // when the reference crosses in front of the trackside lens.
    auto scale=simd_diagonal_matrix(V4{1/1.24f,1/.78f,1/2.81f,1});
    frame.playerSpace=scale*translation(V3{0,-.65f,0})*simd_inverse(main.model[Body]);
    float alpha=saturate((distance-2.6f)*.31f)*saturate((320.f-distance)*.018f)*
                saturate((separation-fade)/(reviewing?.62f:3.85f));
    frame.localEyeOpacity=vec4(xyz(frame.playerSpace*vec4(xyz(main.eyeTime),1)),alpha);
    return frame;
}
}
