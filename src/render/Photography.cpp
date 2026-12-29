#include "Photography.hpp"
#include "View.hpp"

namespace autodromo {
namespace {
float fraction(unsigned n,unsigned base) {
    float scale=1.f/base,value=0;
    while(n) {
        value+=(n%base)*scale;
        n/=base;
        scale/=base;
    }
    return value;
}
V3 subject(const Pose& pose) {
    return xz(pose.position,pose.height+pose.heave+.634f);
}
V3 clearView(V3 eye,V3 target,const Request& request,const Track& circuit) {
    // The low camera stays inside the safety wall and above the tarmac.
    // At crane height allow the orbit to cross the fence, but protect
    // the ray to the car at crests and steep bank transitions.
    int segment=circuit.project(horizontal(target)).segment;
    auto at=circuit.project(horizontal(eye),segment);
    float room=std::max(0.f,at.road.boundary(at.offset)-.48f);
    float inside=std::clamp(at.offset,-room,room);
    float crane=saturate((eye.y-at.height()-4.7f)*.19f);
    eye+=xz(rightOf(at.road.forward))*((inside-at.offset)*(1.f-crane));
    for(int i=1;i<=6;++i) {
        float t=i/6.f;
        auto point=target+(eye-target)*t;
        auto hit=circuit.project(horizontal(point),segment);
        segment=hit.segment;
        eye.y+=std::max(0.f,(hit.height()+.24f-point.y)/t);
    }
    if(request.race.active() && !request.race.qualifying()) {
        for(unsigned i=0;i<fieldSize;++i) {
            if(i==request.tv.subject || !request.race.onTrack(i) || request.race.entries[i].inPit) continue;
            auto& other=i?request.race.opponents[i-1]:request.pose;
            float d=simd_distance(other.position,horizontal(eye));
            float lift=saturate((4.1f-d)/1.6f);
            eye.y+=std::max(0.f,other.height+other.heave+1.92f-eye.y)*lift*lift*(3-2*lift);
        }
    }
    // A barrier right beside the subject may shorten the arm. Rise
    // above the roof instead of entering the vehicle or reversing up.
    float flat=simd_distance_squared(horizontal(eye),horizontal(target));
    if(flat<square(2.98f)) eye.y=std::max(eye.y,target.y+std::sqrt(square(2.98f)-flat));
    return eye;
}
}
void Photo::reset(unsigned shot) {
    preset=shot%5;
    ready=false;
    hold=0;
    sample=0;
    result={};
    requested=false;
}
void Photo::select(int step) {
    selected=unsigned((int(selected)+controls+step)%controls);
    hold=0;
}
void Photo::adjust(unsigned dial,float amount) {
    if(dial>=controls || !amount) return;
    const auto& spec=dials[dial];
    float next=value[dial]+amount*spec.step;
    next=dial==orbit?std::remainder(next,360.f):std::clamp(next,spec.min,spec.max);
    if(next!=value[dial]) {
        value[dial]=next;
        sample=0;
        result={};
    }
}
void Photo::advance(unsigned w,unsigned h,int keys,float seconds) {
    if(w!=width || h!=height) {
        width=w; height=h;
        sample=0;
    }
    if(keys) {
        float dt=std::clamp(seconds,0.f,.066f);
        hold+=dt;
        if(hold>.18f) {
            float speed=std::min(1.f,.22f+(hold-.18f)*.92f);
            auto dial=dials[selected];
            adjust(selected,keys*speed*dt*(dial.max-dial.min)/dial.step*.48f);
        }
    } else hold=0;
    sample=std::min(samples+1,sample+1);
}
double Photo::cursor(double time,double duration) const {
    if(!ready || sample<=1 || sample>samples || !denominator()) return time;
    // Frozen vehicle for a fast shutter or an actual slice of race time
    // for a panning shot. Never advance the interactive tape cursor.
    double sign=sample%2?-1.:1.;
    double t=sign*.5*fraction(sample/2,11)/denominator();
    return std::clamp(time+t,0.,duration);
}
bool Photo::sameTake(const VideoFrame& frame) const {
    if(originDriver!=frame.camera.subject || pit!=frame.field.entries[originDriver].inPit) return false;
    auto& car=originDriver?frame.field.opponents[originDriver-1]:frame.player;
    return simd_distance_squared(origin,subject(car))<square(3.f);
}
void Photo::compose(Request& shot,const Track& circuit) {
    auto& tv=shot.tv;
    const Pose& p=tv.subject?shot.race.opponents[tv.subject-1]:shot.pose;
    bool box=shot.race.entries[tv.subject].inPit;
    V3 centre=box?V3{0,.78f,0}:subject(p);
    float heading=box?0.f:p.heading;
    if(sample==1) {
        origin=subject(p);
        originDriver=tv.subject;
        pit=box;
    }
    bool first=!ready;
    if(first) {
        V3 arm=tv.eye-centre;
        float length=std::max(.1f,simd_length(arm));
        float az=angleDiff(std::atan2(arm.x,-arm.z),heading);
        value={az/degrees(1),std::asin(std::clamp(arm.y/length,-1.f,1.f))/degrees(1),length,
               12.f/std::max(.04f,std::tan(degrees(tv.fov*.5f))),2.8f};
        if(box && !preset) value={-29,12,7,39,3.5f};
        if(preset==1) value={-32,-2,6.4f,41,1.8f,-1,.2f,-4,6,-3,7,5};
        if(preset==2) value={78,8,10,62,2.5f,0,0,0,-3,-4,-7,6};
        if(preset==3) value={148,4,7.4f,54,2.2f,-.65f,0,3,8,-6,4,4};
        if(preset==4) value={-93,67,18,74,5.6f,0,0,0,0,0,0};
        for(unsigned i=0;i<controls;++i) value[i]=std::clamp(value[i],dials[i].min,dials[i].max);
        ready=true;
    }
    float angle=heading+degrees(value[orbit]),pitch=degrees(value[elevation]);
    V3 eye=centre+xz(direction(angle)*std::cos(pitch),std::sin(pitch))*value[range];
    if(box) eye=simd_clamp(eye,V3{-4.6f,.28f,-8.f},V3{4.6f,4.95f,6.f});
    else eye=clearView(eye,centre,shot,circuit);
    if(simd_length_squared(horizontal(eye-centre))<.0001f) eye+=xz(direction(angle)*.015f);
    metres=simd_distance(eye,centre);
    plane=std::max(.6f,metres+value[focus]);
    if(first && preset) {
        // Fit a conservative chassis envelope after the safety lift, in
        // the final aspect ratio. Manual controls can crop it afterwards.
        FrameData f{};
        project(f,eye,centre,0);
        float zoom=1;
        auto fit=[&](float n,float offset) {
            float delta=n-offset;
            if(std::abs(delta)>1.e-4f)
                zoom=std::min(zoom,(.91f-std::copysign(1.f,delta)*offset)/std::abs(delta));
        };
        M4 rotationBody=rotation(-heading,V3{0,1,0});
        if(!box) {
            rotationBody=p.tumble.active?simd_matrix4x4(p.tumble.orientation):
                rotationBody*rotation(p.roadRoll+p.roll,V3{0,0,1})*rotation(p.roadPitch+p.pitch,V3{1,0,0});
        }
        for(float end:{-2.46f,2.46f}) for(float side:{-1.06f,1.06f}) for(float high:{-.65f,.71f}) {
            auto clip=f.vp*(vec4(centre,1)+rotationBody*V4{side,high,end,0});
            fit(clip.x/clip.w,.02f*value[horizontalShift]);
            fit(clip.y/clip.w,.02f*value[verticalShift]);
        }
        value[lens]=std::max(16.f,std::floor(value[lens]*zoom));
    }
    tv.aim=centre;
    tv.eye=eye;
    tv.fov=2*std::atan(12.f/value[lens])/degrees(1);
    tv.still=shot.paused=true;
    shot.motion=false;
    shot.contacts=true;
    shot.hud=!hidden || requested || result!=Result::none;
    shot.scale=1;
    shot.photo=*this;
}
void Photo::project(FrameData& f,V3 eye,V3 target,float time) const {
    float aspect=float(width)/height;
    V3 axis=unit(target-eye);
    V3 up=simd_act(simd_quaternion(degrees(value[tilt]),axis),V3{0,1,0});
    V3 right=unit(simd_cross(axis,up),V3{1,0,0});
    up=simd_cross(right,axis);
    float focal=.001f*value[lens];
    float slope=.012f/focal*std::max(1.f,1.45f/aspect);
    auto projection=reversePerspective(2.f*std::atan(slope),aspect,.047f,14500.f);
    V2 shift{},jitter{};
    if(sample>1 && sample<=samples) {
        // Antipodal pairs keep the centroid stable during convergence.
        // Separate bases decorrelate the pixel filter and entrance pupil.
        unsigned i=sample/2;
        float sign=sample%2?-1.f:1.f;
        float theta=tau*fraction(i,3);
        float radius=focal/(2*value[aperture])*std::sqrt(fraction(i,2));
        shift=V2{std::cos(theta),std::sin(theta)}*(sign*radius);
        jitter=(V2{fraction(i,5),fraction(i,7)}-.5f)*sign;
    }
    V3 offset=right*shift.x+up*shift.y;
    projection.columns[2].x-=projection.columns[0].x*shift.x/plane+2.f*jitter.x/width+.02f*value[horizontalShift];
    projection.columns[2].y-=projection.columns[1].y*shift.y/plane+2.f*jitter.y/height+.02f*value[verticalShift];
    f.vp=projection*lookAt(eye+offset,target+offset,up);
    f.eyeTime=vec4(eye+offset,time);
}
}
