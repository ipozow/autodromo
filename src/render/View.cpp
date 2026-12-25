#include "View.hpp"
#include "DriverRig.hpp"
#include "GarageView.hpp"
namespace autodromo {
namespace {
void frustum(FrameData& frame) {
    auto t=simd_transpose(frame.vp);
    for(int i=0;i<6;++i) {
        V4 plane=t.columns[3]+t.columns[i/2]*(i%2?-1.f:1.f);
        if(i==4) plane=t.columns[2];
        frame.planes[i]=plane/simd_length(xyz(plane));
    }
}
void placeParts(M4 (&model)[PartCount],const Pose& p) {
    V3 center=xz(p.position,p.height);
    constexpr V3 up{0,1,0}, x{1,0,0}, z{0,0,1};
    M4 yaw=rotation(-p.heading,up);
    M4 root=translation(center)*yaw*rotation(p.roadRoll,z)*rotation(p.roadPitch,x);
    M4 chassis=translation(up*(Suspension::cgHeight+p.heave))*rotation(p.roll,z)*rotation(p.pitch,x)*translation(-up*Suspension::cgHeight);
    model[Static]=matrix_identity_float4x4;
    model[Body]=root*chassis;
    for(int i=0;i<4;++i) {
        auto offset=Vehicle::wheelOffset(i);
        V3 pivot{offset.x,Vehicle::radius,-offset.y};
        auto& w=p.wheels[i];
        auto hub=root*translation(pivot+up*w.lift)*rotation(-w.steer,up);
        model[HubFrontLeft+i]=hub*translation(-pivot);
        model[FrontLeft+i]=hub*rotation(-w.angle,x)*translation(-pivot);
    }
    float wheelAngle=-p.steer*8.f;
    M4 body=model[Body];
    model[Steering]=body*translation(pilot::wheel)*rotation(wheelAngle,pilot::column())*translation(-pilot::wheel);
    model[Helmet]=body*translation(pilot::helmet)*rotation(-.24f*p.yawRate,up)*translation(-pilot::helmet);
    for(int j=0;j<2;++j) {
        auto pose=pilot::solve(wheelAngle,j?1.f:-1.f);
        model[UpperLeft+j]=body*pose.upper;
        model[ForeLeft+j]=body*pose.fore;
        model[GloveLeft+j]=body*pose.hand;
    }
}
void placeCar(FrameData& f,const Pose& p) {
    placeParts(f.model,p);
    V3 center=xz(p.position,p.height);
    f.vehicle=vec4(center,1);
    f.forward=vec4(xz(direction(p.heading)*std::cos(p.roadPitch),std::sin(p.roadPitch)),0);
    f.brake=p.brake;
}
Pose atShutterOpen(const Pose& p,float shutter) {
    Pose open=p;
    auto forward=direction(p.heading-.5f*shutter*p.yawRate);
    open.position-=shutter*(p.speed*forward+p.lateral*rightOf(forward));
    open.height-=shutter*(p.speed*std::sin(p.roadPitch)+p.lateral*std::sin(p.roadRoll));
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
void positionCamera(FrameData& f,const Request& req,const Pose& p,const Track& track,int segment) {
    if(req.garage) {
        GarageCanvas layout(req.width,req.height,req.touch.screen);
        const float turn=req.garage->orbit;
        const float blend=req.garage->transition;
        const float angle=degrees(-53.f)+turn+blend*.19f;
        float distance=7.65f+std::abs(blend)*.33f;
        V3 eye{distance*std::sin(angle),1.86f,-distance*std::cos(angle)};
        V3 look{0,.625f,0};
        Pose parked{};
        parked.wheels[0].steer=parked.wheels[1].steer=.105f;
        placeCar(f,parked);
        float aspect=float(req.width)/req.height;
        float slope=std::max(2.49f*req.width/(layout.w*layout.scale*aspect*.622f),
                             1.19f*req.height/(layout.h*layout.scale*.54f))/7.65f;
        auto lens=reversePerspective(2*std::atan(slope),aspect,.1f,80.f);
        lens.columns[2].x=1.f-2.f*(layout.x+layout.w*.647f)*layout.scale/req.width;
        lens.columns[2].y=2.f*(layout.y+layout.h*.436f)*layout.scale/req.height-1.f;
        f.vp=lens*lookAt(eye,look);
        f.eyeTime=vec4(eye,0);
        return;
    }
    placeCar(f,p);
    V3 center=xyz(f.vehicle),forward=xyz(f.forward),right=xz(rightOf(direction(p.heading)));
    constexpr V3 up{0,1,0};
    V3 eye,look;
    float fov;
    switch(req.camera) {
        case Camera::trackside: {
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
            // At the end of a long entry the subject must still be legible
            // in the small live replay, including while the ghost overlaps.
            float radius=2.98f+.015f*range+.32f*gap;
            fov=std::clamp(2.f*std::atan(radius/range)*180.f/pi,5.2f,60.f);
            break;
        }
        case Camera::cabin:
            eye=xyz(f.model[Body]*V4{-.345f,1.039f,.397f,1});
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
    if(req.camera==Camera::chase || req.camera==Camera::front || req.camera==Camera::quarter)
        keepOnTrack(eye,look,center,track,segment);
    float aspect=float(req.width)/req.height;
    float vertical=degrees(fov);
    if(aspect<1.45f) vertical=2*std::atan(std::tan(vertical*.5f)*1.45f/aspect);
    const auto view=lookAt(eye,look);
    const bool fit=req.hud && req.clip.trace && req.camera==Camera::trackside;
    auto lens=fit?reviewProjection(req,f,view,vertical,aspect):reversePerspective(vertical,aspect,.047f,14500.f);
    f.vp=lens*view;
    f.eyeTime=vec4(eye,req.time);
}
}
FrameData makeFrame(const Request& req,const Atmosphere& atmosphere,V3 probe,unsigned internalW,unsigned internalH,
                    const Track& track,int segment) {
    const auto& p=req.pose;
    FrameData f{};
    positionCamera(f,req,p,track,segment);
    f.inverseVP=simd_inverse(f.vp);
    if(!req.garage && req.motion && (!req.paused || (req.clip.turn && !req.clip.still))) {
        // A short, fixed exposure is independent of display cadence. Approximate
        // the twist as constant across this interval, even on a single photo.
        constexpr float shutter=1.f/144;
        f.shutterSeconds=shutter;
        Pose open=atShutterOpen(p,shutter);
        FrameData start{};
        positionCamera(start,req,open,track,segment);
        for(unsigned i=0;i<PartCount;++i) f.shutterOpen[i]=start.vp*start.model[i];
    }
    V3 focus=xyz(f.vehicle)+xyz(f.forward)*16.f;
    auto sun=atmosphere.sun;
    M4 lightView=lookAt(sun*157.f,V3{0,0,0});
    V4 origin=lightView*vec4(focus,1);
    // Snap the moving sun projection to shadow texels to limit shimmering.
    constexpr float extent=SunRadius, texel=extent*2.f/float(SunPixels);
    lightView.columns[3].x-=std::round(origin.x/texel)*texel;
    lightView.columns[3].y-=std::round(origin.y/texel)*texel;
    lightView.columns[3].z-=origin.z+157.f;
    f.lightVP=ortho(extent,extent,1,1+SunDepth)*lightView;
    f.sun=vec4(sun,0);
    f.direct=vec4(atmosphere.direct,0);
    f.sky=vec4(atmosphere.diffuse,atmosphere.skyShift);
    f.probe=vec4(probe,1);
    f.inCabin=req.camera==Camera::cabin;
    f.speedKmh=p.kmh();
    f.revFraction=p.rpm/spec(req.car).redline;
    f.gear=p.gear;
    f.heave=p.heave;
    f.timing=V4{float(std::lround(req.trial.elapsed*1000.)),float(req.trial.lap),
                req.trial.phase==TrialPhase::timed?1.f:0.f,float(std::lround(req.trial.last*1000.))};
    f.photometry=V4{req.garage?.31f:atmosphere.exposure,1,1,1};
    f.comparison=V4{float(std::lround(req.trial.delta*1000.)),
                    float(std::lround(req.trial.reference*1000.)),float(req.trial.sector+1),
                    float(unsigned(req.trial.phase))};
    static_assert(rivals==RivalCapacity);
    if(req.race.active()) {
        auto& entry=req.race.entries[0];
        f.race={float(req.race.seconds),float(req.race.position),float(req.race.laps),1};
        f.timing={float(std::lround(1000*std::max(0.,req.race.seconds))),float(entry.lap),
                  req.race.countdown()?0.f:1.f,float(std::lround(entry.last*1000))};
        for(unsigned i=0;i<rivals;++i) {
            auto& pose=req.race.opponents[i];
            auto dir=direction(pose.heading);
            f.traffic[i]={pose.position.x,pose.position.y,dir.x,dir.y};
        }
    }
    f.sizes=V4{float(internalW),float(internalH),float(req.width),float(req.height)};
    frustum(f);
    return f;
}
void placeRival(FrameData& out,const FrameData& camera,const Pose& pose,unsigned id,Car car) {
    out=camera;
    placeCar(out,pose);
    out.inCabin=0;
    out.heave=pose.heave;
    out.speedKmh=pose.kmh();
    out.gear=pose.gear;
    out.revFraction=pose.rpm/spec(car).redline;
    unsigned rgb=entrants[id].paint;
    V3 c=V3{float((rgb>>16)&255),float((rgb>>8)&255),float(rgb&255)}/255.f;
    out.livery=vec4(c*(c*(c*.305306f+.682171f)+.012523f),float(entrants[id].number));
    if(camera.shutterSeconds>0) {
        placeParts(out.shutterOpen,atShutterOpen(pose,camera.shutterSeconds));
        for(auto& m:out.shutterOpen) m=camera.shutterOpen[Static]*m;
    }
}
FrameData mirrorFrame(const FrameData& main) {
    FrameData f=main;
    const auto back=-xyz(main.forward);
    const auto eye=xyz(main.vehicle)+back*(main.inCabin?1.45f:.22f)+V3{0,1.13f,0};
    f.eyeTime=vec4(eye,main.eyeTime.w);
    f.inCabin=0;
    f.shutterSeconds=0;
    f.sizes=V4{mirrorWidth,mirrorHeight,mirrorWidth,mirrorHeight};
    float aperture=main.inCabin?.32f:.169f;
    f.vp=reversePerspective(2.f*std::atan(aperture),float(mirrorWidth)/mirrorHeight,.1f,14500.f)*lookAt(eye,eye+back);
    f.inverseVP=simd_inverse(f.vp);
    frustum(f);
    return f;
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
std::optional<GhostData> ghostFrame(const FrameData& main,const Pose& ghost,bool reviewing) {
    auto center=xz(ghost.position,ghost.height+.68f);
    auto distance=simd_distance(xyz(main.eyeTime),center);
    float separation=simd_distance(horizontal(xyz(main.vehicle)),ghost.position);
    float fade=reviewing?.071f:.45f;
    if(distance>320.f || distance<2.6f || separation<fade) return {};
    for(auto& plane:main.planes)
        if(simd_dot(plane,vec4(center,1)) < -2.72f) return {};
    GhostData frame;
    frame.vp=main.vp;
    placeParts(frame.model,ghost);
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
