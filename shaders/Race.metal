#include <metal_stdlib>
#include "render/Irradiance.h"
#include "sim/Flags.h"
using namespace metal;

constant float pi = M_PI_F;
constant float tau = 2.f*M_PI_F;
constant bool writesMotion [[function_constant(0)]];
constant bool usesCoverage [[function_constant(1)]];
constant bool vehicleSurface [[function_constant(2)]];
constant bool cabinSurface [[function_constant(3)]];
constant bool receivesTransfer [[function_constant(4)]];
constant bool staticSurface=!vehicleSurface;
constexpr sampler wrapTex(coord::normalized, address::repeat, filter::linear, mip_filter::linear, max_anisotropy(4));
constexpr sampler clampTex(coord::normalized, address::clamp_to_edge, filter::linear);
constexpr sampler cubeTex(coord::normalized,address::clamp_to_edge,filter::linear,mip_filter::linear);
constexpr sampler skySampler(coord::normalized,s_address::repeat,t_address::clamp_to_edge,filter::linear);
constexpr sampler shadowSampler(coord::normalized,address::clamp_to_edge,filter::linear,compare_func::less_equal);

struct Vertex {
    packed_float3 position, normal;
    float2 uv;
    uint tag, rgb;
};
struct Batch {
    float4 sphere;
    uint first, count;
    float nearLOD, farLOD;
    float4 center,extent;
};
#include "Damage.h"
#include "Cabin.h"
#include "Lamps.h"
float3 componentNormal(Vertex v,constant FrameData& frame) {
    float3 n=v.normal;
    uint part=v.tag>>16;
    if(part==Body && any(frame.panels.zw>.03f) &&
       (v.uv.x==DoorMirror || ((v.tag&65535)==Mirror && abs(v.position.x)>.5f))) {
        // The entire pod is a rigid hinge. Remove the translation to get
        // its exact normal transform even at the folded stop.
        float s=sign(v.position.x);
        float damage=s<0?frame.panels.z:frame.panels.w;
        n=foldedMirror(n,s,damage,frame.impulse.w)-foldedMirror(float3(0),s,damage,frame.impulse.w);
    }
    return (frame.model[part]*float4(n,0)).xyz;
}
float3 sceneryPoint(Vertex v,constant FrameData& frame) {
    float3 p=v.position;
    if(v.tag==Flag) {
        float wave=7.8f*v.uv.x+v.uv.y+p.z*.37f-4.2f*frame.eyeTime.w;
        p.z+=v.uv.x*(.27f*sin(wave)+.066f*sin(wave*2.17f));
        p.y+=.083f*v.uv.x*cos(wave*.83f);
    }
    if(v.tag==PitCrew) {
        // Encoded lean grows from zero at the belt. All the equipment
        // held by this engineer shares the same phase as their hands.
        float phase=floor(v.uv.x)-step(32.f,v.uv.x)*32.f;
        float t=phase*2.387f+frame.eyeTime.w*(1.04f+.113f*fmod(phase,6.f));
        float2 lean=float2(fract(v.uv.x)-.5f,v.uv.y);
        p.xz+=lean*(.81f*sin(t)+.19f*sin(2.3f*t));
        p.y+=.17f*length(lean)*cos(2.1f*t);
    }
    if(v.tag==Bough) {
        float bend=1.f-fract(3.f*v.uv.y);
        p.xz+=float2(.052f,.028f)*bend*bend*sin(p.z*.68f+p.x*.42f+frame.eyeTime.w*2.1f);
    }
    return p;
}
float3 vertexPoint(Vertex v,constant FrameData& frame) {
    if((v.tag>>16)==Static) return sceneryPoint(v,frame);
    return impactVertex(v,frame.panels,frame.tyres,frame.model,frame.patch,frame.impulse.w);
}
struct Indirect {
    uint indexCount, instanceCount, indexStart;
    int baseVertex;
    uint baseInstance;
};
struct DrawGroup {
    Indirect args;
    uint visible;
};
struct CopyRun { uint first,count,dest; };
// At a fixed fraction of the ray from the eye to every point in a box,
// all rays pass through a smaller box. Discard only when even its top is
// below the minimum terrain height over its entire horizontal footprint.
bool behindGround(Batch b,float3 eye,float4 valley,device const float4* heights) {
    float3 d=b.center.xyz-eye;
    float2 halfSize=b.extent.xz;
    float farthest=length(abs(d.xz)+halfSize);
    float probes[]={42.f,85.f,160.f,260.f,valley.w};
    for(float radius:probes) {
        if(farthest<=radius) break;
        float t=radius/farthest;
        float2 cell=(eye.xz-valley.xy+t*d.xz)*valley.z;
        float extent=(t*max(halfSize.x,halfSize.y)+.05f)*valley.z;
        // The 3, 9 and 27 cell windows have at least 1, 4 and 13
        // complete cells on either side, even next to a cell boundary.
        if(extent>=13.f || any(cell<extent) || any(cell+extent>=float2(CellsAcross,CellsAlong))) continue;
        float3 low=heights[uint(cell.y)*CellsAcross+uint(cell.x)].xyz;
        float ground=extent<1.f?low.x:extent<4.f?low.y:low.z;
        if(ground>eye.y+t*(d.y+b.extent.y)+.08f) return true;
    }
    return false;
}
kernel void visibility(uint group [[threadgroup_position_in_grid]],
                       uint threadID [[thread_index_in_threadgroup]],
                       uint groupSize [[threads_per_threadgroup]],
                       uint simdID [[simdgroup_index_in_threadgroup]],
                       uint subgroups [[simdgroups_per_threadgroup]],
                       device const Batch* batches [[buffer(0)]],
                       constant FrameData& frame [[buffer(1)]],
                       device DrawGroup* draws [[buffer(2)]],
                       device CopyRun* runs [[buffer(3)]],
                       constant CoverageLayout& layout [[buffer(4)]],
                       device const float4* heights [[buffer(5)]]) {
    // One threadgroup per material family. Preserve triangle order without
    // a CPU read of the GPU's visible count.
    threadgroup uint2 parts[256];
    uint first=layout.first[group],end=layout.first[group+1];
    uint base=layout.base[group];
    uint2 previous=0;
    for(uint tile=first;tile<end;tile+=groupSize) {
        uint id=tile+threadID;
        Batch b=batches[min(id,end-1)];
        float range=distance(frame.eyeTime.xyz,b.sphere.xyz);
        bool visible=id<end && range>=b.nearLOD && range<b.farLOD;
        for(int i=0;i<6;++i) {
            float4 plane=frame.planes[i];
            visible=visible && dot(plane,b.center)>=-dot(abs(plane.xyz),b.extent.xyz);
        }
        if(visible && frame.valley.w>0.f && behindGround(b,frame.eyeTime.xyz,frame.valley,heights))
            visible=false;
        uint take=uint(visible);
        uint slot=simd_prefix_exclusive_sum(visible?b.count:0u);
        uint2 section=simd_sum(uint2(take,visible?b.count:0));
        if(simd_is_first()) parts[simdID]=section;
        threadgroup_barrier(mem_flags::mem_threadgroup);
        uint2 total=previous;
        for(uint s=0;s<subgroups;++s) {
            if(s==simdID) slot+=total.y;
            total+=parts[s];
        }
        threadgroup_barrier(mem_flags::mem_threadgroup);
        previous=total;
        if(id<end) runs[id]={b.first,visible?b.count:0u,base+slot};
    }
    if(threadID==0) draws[group]={{previous.y,uint(previous.x>0),base,0,0},previous.x};
}
// Gather each family of visible triangles in the original order.
kernel void gather(uint id [[threadgroup_position_in_grid]],
                   uint lane [[thread_index_in_threadgroup]],
                   uint width [[threads_per_threadgroup]],
                   device const uint* source [[buffer(0)]],
                   device const CopyRun* runs [[buffer(1)]],
                   device uint* compact [[buffer(2)]]) {
    CopyRun run=runs[id];
    for(uint i=lane;i<run.count;i+=width) compact[run.dest+i]=source[run.first+i];
}
struct Raster {
    float4 clip [[position]];
    float3 p;
    float3 n;
    float2 uv;
    float2 materialPoint;
    half4 albedo;
    uint tag [[flat]];
    half3 openings [[function_constant(receivesTransfer)]];
    float4 opened [[function_constant(writesMotion)]];
};
struct Shaded {
    half4 color [[color(0)]];
    half2 motion [[color(1), function_constant(writesMotion)]];
};
// Signed 8-bit motion, in display pixels, has a 0.25 px step. Saturation is
// beyond the 26 px sampling span and preserves the direction of very fast edges.
constant float motionRange=32.f;
Shaded outputColor(half4 color,float2 uv,float4 opened,constant FrameData& frame) {
    Shaded result;
    result.color=color;
    if(writesMotion) {
        float2 a=opened.xy/max(.0001f,opened.w)*float2(.5f,-.5f)+.5f;
        float2 pixels=(uv-a)*frame.sizes.zw;
        float divisor=max(motionRange,max(abs(pixels.x),abs(pixels.y)));
        result.motion=opened.w>0 ? half2(pixels/divisor):half2(0);
    }
    return result;
}
float3 unpackColor(uint color) {
    float3 a=float3((color>>16)&255,(color>>8)&255,color&255)*(1.f/255.f);
    return a*(a*(a*.305306f+.682171f)+.012523f);
}
float3 alloyFinish(float3 base,uint tag,constant FrameData& f) {
    uint mat=tag&65535,part=tag>>16;
    if(mat==Rim && part>=FrontLeft && part<=RearRight && f.paintShop.z>0) {
        float light=smoothstep(.006f,.179f,max(base.r,max(base.g,base.b)));
        return unpackColor(uint(f.paintShop.z))*(.114f+.84f*light);
    }
    if(mat==Brake && part>=HubFrontLeft && part<=HubRearRight && f.paintShop.w>0)
        return unpackColor(uint(f.paintShop.w));
    return base;
}
vertex Raster meshVertex(uint id [[vertex_id]],device const Vertex* vertices [[buffer(0)]],
                         constant FrameData& frame [[buffer(1)]],
                         constant Irradiance& bounced [[buffer(2)]],
                         device const uchar4* transfer [[buffer(3),function_constant(staticSurface)]]) {
    Vertex v=vertices[id];
    // Compile out damage and joint transforms for static circuit batches.
    // Flags and foliage still move in the main view and the mirrors.
    uint node=vehicleSurface?v.tag>>16:Static;
    float4 local=float4(vehicleSurface?vertexPoint(v,frame):sceneryPoint(v,frame),1);
    float4 p=vehicleSurface?frame.model[node]*local:local;
    float3 n=vehicleSurface?componentNormal(v,frame):float3(v.normal);
    half ao=half(v.rgb>>24)*(1.h/255.h);
    if(cabinSurface && (node==Steering || (node>=ForeLeft && node<=ThumbRight))) {
        half overlap=half(contactShade(p.xyz,n,node,frame));
        ao=ao+(1.h-ao)*overlap;
    }
    float2 finish=0;
    if(vehicleSurface) {
        // Keep finishes in rest coordinates even on turning wheels and steering.
        finish=local.xyz*finishProjection(node);
        uint material=v.tag&65535;
        // Steering wrap UVs measure both arcs of the rim in metres.
        if(node==Steering && (material==Suede || material==Nappa)) finish=v.uv;
        if(material==Grille) finish=abs(v.normal.x)>.7f?local.zy:local.xy;
        if(material==Deck) finish=local.xz;
        if(cabinSurface && node==Steering && material==Carbon) {
            float3 arm=local.xyz-frame.column.xyz;
            finish=float2(arm.x,dot(arm.yz,normalize(float2(1,-frame.column.w))));
        }
        if(isLamp(material)) finish=float2(lampIntegrity(float3(v.position),frame.panels),
                                          float(lensProfile(v.uv.y)));
    } else if(v.tag==LetteredBarrier) {
        float station=abs(v.uv.x)*(float(WallSteps)/float(WallLength));
        float j=station-round(station/float(WallPeriod))*float(WallPeriod);
        finish=float2(.001f+(v.uv.x>0?3.f-j:j)*.166f,
                      .499f-(v.uv.y-.54f)*((1.f/6.f-.002f)/.48f));
    }
    float3 albedo=v.tag==Road ? float3((v.rgb>>16)&255,(v.rgb>>8)&255,v.rgb&255)/255.f:unpackColor(v.rgb);
    if(vehicleSurface) albedo=alloyFinish(albedo,v.tag,frame);
    if(vehicleSurface && frame.livery.w>0.f && ((v.tag&65535)==Paint || (v.tag&65535)==Deck)) {
        albedo=frame.livery.xyz;
        finish=local.xz;
    }
    Raster result={frame.vp*p,p.xyz,n,v.uv,finish,half4(half3(albedo),ao),v.tag};
    if(cabinSurface) result.openings=half3(cabinTransfer(p.xyz,n,frame,bounced));
    if(staticSurface) {
        half3 reflected=half3(transfer[id].xyz)*(1.h/255.h);
        result.openings=reflected*reflected;
    }
    if(node==Helmet && cabinSurface) result.clip=float4(0,0,-1,1);
    if(writesMotion) result.opened=frame.shutterOpen[node]*local;
    return result;
}

#include "Grandstand.h"

struct Replay {
    float4 clip [[position]];
    float3 normal;
    float3 direction;
    float3 localRay;
    float height;
    half occlusion;
    uint material [[flat]];
};
vertex Replay ghostVertex(uint id [[vertex_id]],device const Vertex* vertices [[buffer(0)]],
                          constant GhostData& frame [[buffer(1)]]) {
    Vertex v=vertices[id];
    float4x4 transform=frame.model[v.tag>>16];
    // Recorded laps cannot carry a terminal impact. Their panels and
    // wheel pressures still reproduce smaller impacts in the reference.
    float4 p=transform*float4(impactVertex(v,frame.panels,frame.tyres,frame.model,frame.patch),1);
    return {frame.vp*p,(transform*float4(float3(v.normal),0)).xyz,frame.eyeExposure.xyz-p.xyz,
            (frame.playerSpace*float4(p.xyz-frame.eyeExposure.xyz,0)).xyz,
            v.position.y,half(v.rgb>>24)/255.h,v.tag&65535};
}
fragment void ghostDepth() {}
fragment half4 ghostColor(Replay in [[stage_in]], constant GhostData& f [[buffer(1)]]) {
    float3 N=normalize(in.normal),V=normalize(in.direction);
    float f0=powr(saturate(1-abs(dot(N,V))),2.7f);
    float diffuse=saturate(dot(N,f.sunBrake.xyz));
    float3 reflection=reflect(-V,N);
    float lamina=smoothstep(-.06f,.12f,reflection.y);
    float3 edge=float3(.085f,.86f,1.52f);
    float3 tint=mix(float3(.004f,.073f,.134f),float3(.026f,.266f,.395f),lamina);
    float alpha=.395f;
    if(in.material==Glass || in.material==Mirror) {
        tint=float3(.003f,.027f,.058f)+edge*lamina*.085f;
        alpha=.38f;
    } else if(in.material==Rubber || in.material==Grille || in.material==Carbon) {
        tint=float3(.002f,.017f,.026f);
        alpha=.64f;
    } else if(in.material==RearLight || in.material==StopLight) {
        tint=float3(.98f,.055f,.019f)*(.24f+f.sunBrake.w*2.55f);
        alpha=.77f;
    } else if(in.material==HeadLight || in.material==Rim) {
        tint=edge*.78f;
    }
    tint*=1.f+diffuse*.33f-float(in.occlusion)*.7f;
    tint+=edge*f0*.86f;
    tint+=float3(.42f,.91f,1.45f)*powr(saturate(dot(reflection,f.sunBrake.xyz)),190.f);
    tint*=.65f+.35f*smoothstep(-.04f,.43f,in.height);
    // Evaluate the closest approach to the real car along this ray.
    // Fade the fill where the two silhouettes overlap. At grazing angles
    // the contour remains a separate cue, even through a close pass.
    float3 eye=f.localEyeOpacity.xyz, ray=in.localRay;
    float along=-dot(eye,ray)/max(.000001f,dot(ray,ray));
    float3 miss=eye+along*ray;
    float overlap=(1.f-smoothstep(.72f,1.34f,dot(miss,miss)))*
                  smoothstep(.58f,.97f,along)*smoothstep(1.1f,2.2f,dot(eye,eye));
    float transmit=1.f-.93f*overlap*(1.f-.85f*f0);
    // Keep the guide readable through a lighting change, including in the mirror.
    return half4(half3(tint/f.eyeExposure.w),half(saturate(alpha+.31f*f0)*transmit*f.localEyeOpacity.w));
}

struct Segment {float4 a,b,stamp;};
#include "Weather.h"
struct WakeRaster {
    float4 position [[position]];
    float2 uv;
    float4 params [[flat]]; // opacity, noise offset, loose surface, age
    uint airborne [[flat]];
    half3 light [[flat]];
};
#include "Fracture.h"
// Each pair of physical contact samples emits a short ribbon on the surface
// and a soft particle. Motion is analytic in seconds, including after seeking.
vertex WakeRaster wakeVertex(uint id [[vertex_id]],uint instance [[instance_id]],
                             device const Segment* wakes [[buffer(0)]],
                             constant FrameData& f [[buffer(1)]]) {
    const float2 corners[]={float2(-1,-1),float2(1,-1),float2(-1,1),
                            float2(-1,1),float2(1,-1),float2(1,1)};
    float2 xy=corners[id%6];
    if(id>=24) {
        const auto s=wakes[instance];
        float3 path=s.b.xyz-s.a.xyz;
        float3 right=float3(-path.z,0,path.x)*rsqrt(max(.0001f,length_squared(path.xz)));
        float3 p=.5f*(s.a.xyz+s.b.xyz)+.521f*xy.y*path+.5f*s.stamp.z*xy.x*right;
        float opacity=.197f*(s.b.w+s.a.w)*s.stamp.x*(1.f-.73f*f.conditions.x);
        opacity*=1.f-smoothstep(86.f,164.f,length(f.eyeTime.xyz-p));
        return {f.vp*float4(p,1),xy,float4(opacity,s.stamp.y,0,0),0u};
    }
    if(id>=18) return contactDebris(xy,instance,f);
    if(id>=12) {
        // Wrap a world-space rain cell around the eye. The camera slides
        // through it, without dragging the drops. Only the faint streak
        // length includes vehicle velocity during this short exposure.
        // Scramble the three coordinates independently. A linear sequence
        // produces conspicuous parallel rows as the camera approaches rain.
        float3 seed=fract((float(instance)+.5f)*float3(.1031f,.1030f,.0973f));
        seed+=dot(seed,seed.yxz+33.33f);
        seed=fract((seed.xxy+seed.yzz)*seed.zyx);
        float3 span=float3(36,12,36);
        float3 fall=float3(1.73f,-7.4f-3.8f*seed.z,.77f);
        float3 center=(fract(seed+(fall*f.eyeTime.w-f.eyeTime.xyz)/span+.5f)-.5f)*span;
        float depth=length(center);
        float alpha=smoothstep(1.7f,3.1f,depth)*(1-smoothstep(13.f,17.7f,depth));
        float3 velocity=fall-f.forward.xyz*(f.speedKmh/3.6f)*(f.gear<0?-1.f:1.f);
        float3 tangent=cross(velocity,center);
        float3 point=f.eyeTime.xyz+center+velocity*((.0024f+.00175f*seed.y)*xy.y)+
                     tangent*rsqrt(max(.00001f,length_squared(tangent)))*xy.x*(.00083f*depth+.0017f);
        float4 clip=alpha>0?f.vp*float4(point,1):float4(0,0,-1,1);
        return {clip,xy,float4(alpha*(.077f+.248f*seed.x*seed.x)*f.climate.x,0,0,0),2u};
    }
    auto s=wakes[instance];
    float age=s.stamp.x,seed=s.stamp.y;
    bool dust=s.b.w<0;
    bool wet=f.conditions.x>0;
    float intensity=abs(s.b.w+s.a.w)*.5f;
    float3 center=.5f*(s.a.xyz+s.b.xyz);
    float3 path=s.b.xyz-s.a.xyz;
    float3 lateral=float3(-path.z,0,path.x)*rsqrt(max(1e-6f,dot(path.xz,path.xz)));
    float opacity;
    float3 point;
    if(id<6) {
        // A dry gravel contact has no skid ribbon. Reuse those two triangles
        // for a stone until it meets the local road plane. Neither the grass
        // plume nor the much fainter residual dust can reach this threshold.
        if(dust && !wet && intensity>.345f && age<.48f) {
            float3 r=fract((seed+5.f)*float3(7.21f,17.33f,3.87f));
            float lift=age*(min(s.stamp.w*.12f,1.26f+r.x*1.02f)-4.903325f*age);
            float3 along=path*rsqrt(max(.00001f,dot(path.xz,path.xz)));
            center-=along*(age*(1.4f+2.51f*r.y));
            center+=lateral*(.086f+age*2.76f)*(2.f*r.z-1.f);
            center.y+=lift;
            float3 toward=f.eyeTime.xyz-center;
            float3 right=normalize(float3(toward.z,.0001f,-toward.x));
            float3 up=cross(normalize(toward),right);
            float2 axis=float2(cos(47.f*age+seed),sin(47.f*age+seed));
            float2 chip=axis*xy.x+float2(-axis.y,axis.x)*xy.y*(.48f+.13f*xy.x);
            point=center+(.006f+.008f*r.x)*(chip.x*right+chip.y*up);
            opacity=intensity*smoothstep(0.f,.045f,lift)*(1.f-smoothstep(10.f,23.f,length(toward)));
            float3 tint=float3(.098f,.067f,.043f)*(.6f+.83f*r.y);
            return {opacity>.001f?f.vp*float4(point,1):float4(0,0,-1,1),xy,float4(opacity,tint),3u};
        }
        point=center+.526f*xy.y*path+.5f*s.stamp.z*lateral*xy.x;
        opacity=(wet?.072f:dust?0.f:.46f)*intensity*(1-smoothstep(wet?.16f:1.19f,wet?.57f:1.96f,age));
    } else {
        float3 toward=f.eyeTime.xyz-center;
        float3 right=normalize(float3(toward.z,.0001f,-toward.x));
        float3 up=cross(normalize(toward),right);
        float radius=wet?spray::radius(intensity,age):.18f+.38f*intensity+age*(dust?1.23f:.85f);
        float3 wind=float3(.53f+.26f*sin(seed*3.4f),dust?.7f:1.06f,.17f+.23f*cos(seed));
        center+=wind*age+float3(0,.5f*radius,0);
        center+=path*spray::travel(age);
        center+=lateral*(.12f+age*.48f)*sin(seed*6.54f);
        point=center+radius*(xy.x*right*1.26f+xy.y*up);
        opacity=(dust?.26f:.183f)*intensity*(1-smoothstep(.08f,dust?1.76f:1.34f,age));
        // Deposit a finite optical mass per metre. At low speed a particle
        // overlaps many neighbours, while its projected area grows as r².
        float spread=min(1.f,s.stamp.w*.024f/max(.16f,radius*radius));
        opacity*=spread*smoothstep(1.12f,3.61f,length(toward));
        if(wet) opacity*=.398f*spray::suspended(age);
    }
    float4 clip=opacity>.001f?f.vp*float4(point,1):float4(0,0,-1,1);
    half3 light=half3(0);
    // The density varies across a particle. Its material and the tint
    // from nearby brake lamps stay constant across the billboard.
    if(id>=6 && opacity>.001f) {
        light=wet?half3(float3(.136f,.165f,.189f)*(1.f-.88f*f.climate.z)+sprayLight(center,f)):
              dust?half3(.161h,.107h,.058h):half3(.224h,.258h,.289h);
    }
    return {clip,xy,float4(opacity,seed,wet?2.f:dust?1.f:0.f,age),id/6,light};
}
fragment half4 wakeFragment(WakeRaster in [[stage_in]],texture2d<half> noise [[texture(1)]]) {
    float alpha=in.params.x;
    if(in.airborne>=5) {
        float clearance=in.params.y+dot(in.params.zw,in.uv);
        float2 dust=float2(noise.sample(wrapTex,in.uv*.183f+in.params.zw).gb);
        float d=dot(in.uv,in.uv)+.43f*(dust.y-.5f);
        alpha*=smoothstep(.01f,.27f,clearance)*(1.f-smoothstep(.03f,.925f,d))*saturate(1.6f*dust.x);
        half3 tint=in.airborne==6?half3(.136h,.165h,.189h):half3(.158h,.136h,.119h);
        return half4(tint,half(alpha));
    }
    if(in.airborne>=3) {
        if(in.airborne==4) alpha*=saturate((1.f-abs(in.uv.x))*(1.f-.83f*in.uv.y*in.uv.y));
        return half4(half3(in.params.yzw),half(alpha));
    }
    if(in.airborne==2) {
        alpha*=(1.f-abs(in.uv.x))*(1.f-in.uv.y*in.uv.y);
        return half4(.277h,.356h,.438h,half(alpha));
    }
    if(!in.airborne) {
        float tread=.79f+.18f*cos(in.uv.x*17.f);
        alpha*=tread*(1-smoothstep(.67f,1.f,abs(in.uv.x)));
        return half4(.004h,.0045h,.005h,half(alpha));
    }
    float2 uv=in.uv*.137f+float2(in.params.y,in.params.w*.028f);
    // These camera-facing billboards do not need the oblique texture
    // filtering used on the road. Keep the mip chain for distant spray.
    constexpr sampler fog(coord::normalized,address::repeat,filter::linear,mip_filter::linear);
    half2 clouds=noise.sample(fog,uv).gb;
    half2 offset=half2(in.uv);
    half d=dot(offset,offset)+.53h*(clouds.r-.5h);
    half amount=(1.h-smoothstep(.012h,.94h,d))*saturate(1.47h*clouds.r+.19h*clouds.g);
    return half4(in.light*(.78h+.39h*clouds.r),half(alpha)*amount);
}

float4 skySample(float3 dir,constant FrameData& f,texture2d<half> sky) {
    float3 ground=f.sky.rgb*float3(.18f,.176f,.159f);
    if(dir.y<=-.11f) return float4(ground,0);
    float az=atan2(dir.z,dir.x)/tau+.5f;
    float zenith=acos(saturate(dir.y))*2.f/pi;
    float2 uv=float2(az+f.sky.w,zenith);
    if(f.climate.w>0.f || f.climate.y>0.f) {
        float h=saturate(1.f-zenith);
        float u=az;
        if(f.climate.w>0.f) {
            float wide=fract(az-f.sky.w)*2.f-1.f;
            u=.5f+.5f*wide/(.393f+.607f*abs(wide));
        }
        uv=float2(u,.5f*(h+sqrt(h)));
    }
    float4 c=float4(sky.sample(skySampler,uv,level(0)));
    return mix(float4(ground,0),c,smoothstep(-.11f,.006f-.078f*f.climate.y,dir.y));
}
float3 skyRadiance(float3 dir,constant FrameData& f,texture2d<half> sky) {
    float4 sample=skySample(dir,f,sky);
    return sample.rgb+celestial(dir,sample.a,f);
}
struct FullScreen { float4 clip [[position]]; float2 uv; };
vertex FullScreen fullVertex(uint id [[vertex_id]]) {
    float2 uv=float2((id<<1)&2,id&2);
    return {float4(uv*float2(2,-2)+float2(-1,1),0,1),uv};
}
fragment Shaded skyFragment(FullScreen in [[stage_in]],constant FrameData& f [[buffer(1)]],
                           texture2d<half> sky [[texture(0)]]) {
    float4 q=f.inverseVP*float4(in.uv*float2(2,-2)+float2(-1,1),.02f,1);
    float3 ray=normalize(q.xyz-f.eyeTime.xyz*q.w);
    float4 opened=writesMotion?f.shutterOpen[Static]*float4(ray,0):float4(0);
    return outputColor(half4(half3(skyRadiance(ray,f,sky)),1),in.uv,opened,f);
}

constexpr sampler branches(coord::normalized,address::clamp_to_edge,filter::linear,mip_filter::linear);
constexpr sampler leafDetail(coord::normalized,address::clamp_to_edge,filter::linear,mip_filter::linear,max_anisotropy(2));
bool leafMask(float2 uv,texture2d<half> trees) {
    return trees.sample(branches,uv).a>.30h;
}
// A parked car has no shutter velocity. Its palette supplies a two-link
// mechanic rig to both the colour and the shadow pass. High bits of U
// select a wheel station. The bay uses station zero and remains in place.
float3 serviceVertex(Vertex v,constant FrameData& f,bool normal) {
    uint code=uint(v.uv.x);
    uint bay=code/32;
    float4 src=normal?float4(v.normal,0):float4(v.position,1);
    float3 p=(f.shutterOpen[min(code%32,uint(PartCount-1))]*src).xyz;
    if(bay) {
        bool rear=bay>=3;
        p.x*=bay&1u?-1.f:1.f;
        if(rear) p.z=-p.z;
        if(!normal) p.z+=rear?1.39f:-1.29f;
    }
    return p;
}
// The opaque world has neither rigged vertices nor transparent texels.
// Its depth pass needs no fragment stage, even when the forest behind
// the road has alpha-tested branches.
struct LandRaster { float4 clip [[position]]; };
vertex LandRaster landShadowVertex(uint id [[vertex_id]],device const Vertex* vertices [[buffer(0)]],
                                   constant FrameData& f [[buffer(1)]]) {
    return {f.lightVP*float4(sceneryPoint(vertices[id],f),1)};
}
struct LightRaster {
    float4 clip [[position]];
    float2 uv;
    uint mat [[flat]];
};
vertex LightRaster shadowVertex(uint id [[vertex_id]],uint caster [[instance_id]],
                                 device const Vertex* vertices [[buffer(0)]],
                                 constant FrameData& f [[buffer(1)]]) {
    Vertex v=vertices[id];
    float4 pos=caster>=4?float4(serviceVertex(v,f,false),1):f.model[v.tag>>16]*float4(vertexPoint(v,f),1);
    float4 clip=(caster&1u)?f.carLightVP*pos:f.lightVP*pos;
    if(caster>=4 && v.uv.x<32) clip=float4(0,0,-1,1);
    // Both studio lights must see the same empty seat as the camera.
    if(caster>=2 && (v.tag>>16)>=Helmet && (v.tag>>16)<WiperLeft) clip=float4(0,0,-1,1);
    return {clip,v.uv,v.tag&65535};
}
fragment void shadowFragment(LightRaster in [[stage_in]],texture2d<half> trees [[texture(11)]]) {
    if(in.mat==Wire || in.mat==Glass || ((in.mat==Leaves || in.mat==Bough) && !leafMask(in.uv,trees))) discard_fragment();
}

struct CubeVertex {
    float4 clip [[position]];
    uint face [[render_target_array_index]];
    half3 radiance;
    float3 relative;
    uint mat [[flat]];
    float2 uv;
};
inline CubeVertex projectReflection(Vertex v,uint face,constant FrameData& f,bool terrain) {
    uint node=terrain?Static:v.tag>>16,mat=v.tag&65535u;
    float3 d=terrain?sceneryPoint(v,f):vertexPoint(v,f);
    float3 n=float3(v.normal);
    if(node!=Static) {
        d=(f.model[node]*float4(d,1)).xyz;
        n=(f.model[node]*float4(n,0)).xyz;
    }
    d-=f.probe.xyz;
    float3 p;
    switch(face) {
        case 0: p=float3(-d.z,d.y,d.x);break;
        case 1: p=float3(d.z,d.y,-d.x);break;
        case 2: p=float3(d.x,-d.z,d.y);break;
        case 3: p=float3(d.x,d.z,-d.y);break;
        case 4: p=float3(d.x,d.y,d.z);break;
        default:p=float3(-d.x,d.y,-d.z);break;
    }
    // The road carries line and wear parameters in place of a colour.
    float3 surface=mat==Road?float3(.073f,.071f,.075f):unpackColor(v.rgb);
    if(node!=Static && (mat==Paint || mat==Deck)) {
        if(f.livery.w>0) surface=f.livery.rgb;
        else if(f.patina.w>.5f) surface=f.customPaint.rgb;
    }
    float3 irradiance=f.sky.rgb*(1.f-.78f*float(v.rgb>>24)/255.f)+f.direct.rgb*saturate(dot(n,f.sun.xyz));
    float3 color=surface*irradiance/pi;
    if(mat==BuildingGlass) color+=f.sky.rgb*.126f+(.001f+.012f*f.climate.z);
    if(mat==Floodlight) color+=surface*(5.28f*floodPower(f));
    if(mat==Luminaire) color+=surface*(.42f+2.58f*f.climate.z+.67f*f.climate.y);
    if(node!=Static && isLamp(mat)) color+=reflectedLamp(mat,float3(v.position),-normalize(d),f);
    if(f.probe.w==0) {
        float haze=exp(-length(d)*mix(.00053f,.000224f,f.sun.w));
        color=mix(f.sky.rgb*float3(.47f,.61f,.73f),color,haze);
        return {float4(p.xy,p.z*1.0006f-8.f,p.z),face,half3(color),float3(0,1,0),mat,v.uv};
    }
    return {float4(p.xy,p.z*1.0005f-.05f,p.z),face,half3(color),d,mat,v.uv};
}
vertex CubeVertex probeVertex(uint id [[vertex_id]], uint face [[instance_id]],
                               device const Vertex* vertices [[buffer(0)]],
                               constant FrameData& f [[buffer(1)]]) {
    return projectReflection(vertices[id],face,f,false);
}
vertex CubeVertex terrainProbe(uint id [[vertex_id]], uint face [[instance_id]],
                               device const Vertex* vertices [[buffer(0)]],
                               constant FrameData& f [[buffer(1)]]) {
    return projectReflection(vertices[id],face,f,true);
}
inline half4 probeRadiance(CubeVertex in) {
    // Inverse ray length interpolates to zero against an empty sky. On
    // the separate ridge texture the constant unit vector preserves alpha.
    return half4(in.radiance,half(rsqrt(max(.25f,dot(in.relative,in.relative)))));
}
fragment half4 solidProbe(CubeVertex in [[stage_in]]) {
    return probeRadiance(in);
}
fragment half4 probeFragment(CubeVertex in [[stage_in]],texture2d<half> trees [[texture(11)]]) {
    if(in.mat==Wire || ((in.mat==Leaves || in.mat==Bough) && !leafMask(in.uv,trees))) discard_fragment();
    return probeRadiance(in);
}

float distantLight(float3 pos,float3 n,constant FrameData& f,depth2d<float> atlas) {
    if(f.climate.w>0.f) return .91f;
    float4 q=f.staticLightVP*float4(pos+n*.12f,1);
    float edge=max(abs(q.x),abs(q.y));
    if(edge>=1.f) return 1.f;
    float2 uv=q.xy*float2(.5f,-.5f)+.5f;
    float shade=atlas.sample_compare(shadowSampler,uv,q.z-.000047f);
    return mix(shade,1.f,smoothstep(.91f,1.f,edge));
}
float filteredShadow(depth2d<float> depth,float3 q,float2 nLight,float cosine,
                     float2 radius,float span,float bias,float centre) {
    float2 uv=q.xy*float2(.5f,-.5f)+.5f;
    float size=float(depth.get_width());
    float texel=1.f/size;
    // Evaluate depth on the same tangent plane at each tap. At grazing
    // incidence reusing the centre depth prints the shadow texels on the road.
    // lightVP maps normal.xy to 1/radius; the texture's Y axis is reversed.
    float2 slope=nLight*float2(1,-1)*(2.f*radius*radius*texel/span)/max(.071f,cosine);
    // A separable [1, centre, 1] kernel gives a four-texel support
    // after interpolation. The car favours the two innermost texels.
    // Pair neighbouring texels and ask the hardware to interpolate their
    // ratio. Four comparisons cover the original 4x4 footprint. Apply
    // receiver plane correction at each new weighted sample location.
    float2 t=fract(uv*size-.5f);
    float2 w0=1.f+centre*(1.f-t),w1=1.f+centre*t;
    float2 lo=(t-1.f)/w0-t,hi=1.f+t/w1-t;
    float2 a=uv+lo*texel,b=uv+hi*texel;
    float2 nearZ=lo*slope,farZ=hi*slope;
    float z=q.z-bias;
    float upper=w0.x*depth.sample_compare(shadowSampler,a,z+nearZ.x+nearZ.y)
               +w1.x*depth.sample_compare(shadowSampler,float2(b.x,a.y),z+farZ.x+nearZ.y);
    float lower=w0.x*depth.sample_compare(shadowSampler,float2(a.x,b.y),z+nearZ.x+farZ.y)
               +w1.x*depth.sample_compare(shadowSampler,b,z+farZ.x+farZ.y);
    return (upper*w0.y+lower*w1.y)/((2.f+centre)*(2.f+centre));
}
float sunlight(float3 pos,float3 n,constant FrameData& f,depth2d<float> depth,depth2d<float> atlas,
               depth2d<float> body) {
    if(!directSun(f.climate.y)) return 0.f;
    float4 q=f.lightVP*float4(pos+n*.014f,1);
    float edge=max(abs(q.x),abs(q.y));
    float coarse=edge>.835f?distantLight(pos,n,f,atlas):1.f;
    if(edge>=1.f || q.z<=0.f || q.z>=1.f) return coarse;
    float cosine=dot(f.sun.xyz,n);
    float2 axis=(f.lightVP*float4(n,0)).xy;
    float world=filteredShadow(depth,q.xyz,axis,cosine,SunRadius,SunDepth,.00010f,1.f);
    float visibility=mix(world,coarse,smoothstep(.835f,.995f,edge));
    float4 filter=f.carSunFilter;
    float3 small=(f.carLightVP*float4(pos+n*filter.z,1)).xyz;
    if(max(abs(small.x),abs(small.y))<1.f && small.z>0 && small.z<1) {
        float2 local=(f.carLightVP*float4(n,0)).xy;
        float vehicle=filteredShadow(body,small,local,cosine,filter.xy,CarSunDepth,filter.w,2.f);
        visibility=min(visibility,vehicle);
    }
    return visibility;
}
float3 fresnel(float3 f0,float cosine) { return f0+(1.f-f0)*powr(1.f-saturate(cosine),5.f); }
float ggx(float ndh,float ndl,float ndv,float roughness,float variance) {
    float alpha=max(.003f,roughness*roughness);
    float a2=min(1.f,alpha*alpha+variance);
    float t=(a2-1)*ndh*ndh+1;
    float D=a2/max(1e-9f,pi*t*t);
    // Height-correlated Smith masking-shadowing, including the 1/(4 NoL NoV) factor.
    float vis=.5f/max(.0001f,ndl*sqrt(ndv*ndv*(1-a2)+a2)+ndv*sqrt(ndl*ndl*(1-a2)+a2));
    return min(D*vis,180.f);
}
float3 aerial(float3 color,float3 ray,float dist,constant FrameData& f) {
    float water=f.climate.x;
    float falloff=exp(-max(dist-18.f,0.f)*(mix(.00053f,.000224f,f.sun.w)+.0043f*water*water));
    return mix(fogLight(ray,f),color,falloff);
}
// Analytic coverage for both directions of a diamond net. For footprints
// much larger than a period, converge to the mean wire fraction. Use alpha
// blending after the sky instead of quantising coverage to the MSAA count.
fragment half4 wireFragment(Raster in [[stage_in]],constant FrameData& f [[buffer(1)]],
                            depth2d<float> depth [[texture(2)]],
                            depth2d<float> atlas [[texture(14)]],
                            depth2d<float> carShadow [[texture(24)]],
                              texture2d<half> cloudMask [[texture(26)]]) {
    float2 uv=in.uv;
    float2 grid=float2(uv.x+uv.y,uv.x-uv.y)*7.f;
    float2 footprint=max(float2(.001f),fwidth(grid));
    float2 d=abs(fract(grid)-.5f);
    float2 a=max(d-.026f,-.5f*footprint);
    float2 b=min(d+.026f,.5f*footprint);
    float2 c=mix(saturate((b-a)/footprint),float2(.052f),smoothstep(.33f,.89f,footprint));
    float3 delta=in.p-f.eyeTime.xyz;
    float distance=length(delta);
    float coverage=(c.x+c.y-c.x*c.y)*(1.f-smoothstep(42.f,float(WireRange),distance));
    if(coverage<.001f) discard_fragment();
    float3 n=normalize(in.n);
    float light=abs(dot(n,f.sun.xyz))*sunlight(in.p,n,f,depth,atlas,carShadow)*projectedSun(in.p,f,cloudMask);
    float3 color=float3(in.albedo.rgb)*(.55f*f.sky.rgb+light*f.direct.rgb)/pi;
    return half4(half3(aerial(color,delta/max(distance,.01f),distance,f)),half(coverage));
}
float3 horizon(float3 dir,constant FrameData& f,texture2d<half> sky,texturecube<half> mountains,float lod) {
    half4 terrain=mountains.sample(cubeTex,dir,level(lod));
    if(terrain.a>=1.h && f.climate.x>=.66f) return fogLight(dir,f);
    float3 ground=float3(terrain.rgb);
    if(f.climate.w>0.f) {
        float sunshine=smoothstep(-.13f,.56f,f.climate.w-2.f);
        ground*=mix(float3(.027f,.042f,.075f),float3(1.f),sunshine);
    }
    float3 background=ground;
    if(terrain.a<1.h) background+=skySample(dir,f,sky).rgb*(1.f-float(terrain.a));
    if(f.climate.x>0.f)
        background=mix(background,fogLight(dir,f),saturate(1.53f*f.climate.x)*float(terrain.a));
    return background;
}
struct DistantRay {
    float4 clip [[position]];
    uint face [[render_target_array_index]];
    float3 direction;
};
vertex DistantRay horizonVertex(uint id [[vertex_id]],uint face [[instance_id]]) {
    // Inverse of the projection in probeVertex. Only the far plane
    // survives the depth test after rendering the local environment.
    float2 p=4.f*float2(id==1,id==2)-1.f;
    return {float4(p,1,1),face,probeDirection(face,p.x,-p.y).xyz};
}
fragment half4 horizonFragment(DistantRay in [[stage_in]],constant FrameData& f [[buffer(1)]],
                               texture2d<half> sky [[texture(0)]],texturecube<half> mountains [[texture(13)]]) {
    return half4(half3(horizon(normalize(in.direction),f,sky,mountains,0)),0);
}
// A mirror ray starts at the actual paint or glass, away from the point
// where the cube was rendered. Use its inverse-depth mip to move the lookup
// onto the local reflecting ray. Distant ridges and sky stay at infinity.
float3 parallaxRay(float3 dir,float3 origin,constant FrameData& f,texturecube<half> probe,float footprint) {
    float3 offset=origin-f.probe.xyz;
    float falloff=1.f-smoothstep(4.f,15.f,length(offset));
    if(falloff<=0.f) return dir;
    float levelOfDetail=clamp(footprint+.47f,1.26f,3.72f);
    float inverse=float(probe.sample(cubeTex,dir,level(levelOfDetail)).a);
    float3 side=offset-dir*dot(offset,dir);
    float scale=min(inverse,.55f*rsqrt(max(.001f,dot(side,side))));
    return normalize(dir+side*(scale*falloff));
}
float3 reflected(float3 dir,constant FrameData& f,texture2d<half> sky,texturecube<half> probe,
                 texturecube<half> mountains,bool farOnly,float lod) {
    // Follow the active driver, including when the TV director switches
    // cars. Never project another car back onto its own glazing or paint.
    if(f.probe.w<0.f) {
        float3 local=f.vehicle.xyz-f.probe.xyz;
        float t=dot(dir,local);
        farOnly=farOnly || (t>0.f && length_squared(local)-t*t<8.41f);
    }
    if(farOnly) return horizon(dir,f,sky,mountains,lod);
    return float3(probe.sample(cubeTex,dir,level(lod)).rgb);
}
#include "Filtering.h"

// Convolve the car's local radiance with a clamped cosine up to degree 2.
// The sun disk is intentionally absent: its direct contribution and shadow
// are accounted for by the BRDF. Only one threadgroup writes this buffer.
kernel void convolveProbe(uint lane [[thread_index_in_threadgroup]],
                          uint group [[simdgroup_index_in_threadgroup]],
                          uint groups [[simdgroups_per_threadgroup]],
                          constant FrameData& f [[buffer(1)]],
                          device Irradiance& result [[buffer(2)]],
                          texturecube<half> probe [[texture(3)]]) {
    float4 terms[ProbeTerms]={};
    float4 ports[3]={};
    for(unsigned face=0;face<6;++face) {
        float4 d=probeRay(lane,face);
        float3 radiance=float3(probe.sample(cubeTex,d.xyz,level(4.f)).rgb);
        float4 incident=float4(radiance*d.w,0);
        for(unsigned k=0;k<ProbeTerms;++k) terms[k]+=incident*diffuseWeight(k,d);
        terms[0].w+=d.w;
        if(f.inCabin) {
            float z=dot(d.xyz,f.model[Body][2].xyz);
            float x=dot(d.xyz,f.model[Body][0].xyz);
            float y=dot(d.xyz,f.model[Body][1].xyz);
            float4 window=openingWeights(x,y,z);
            for(uint i=0;i<3;++i) ports[i]+=float4(incident.xyz,d.w)*window[i];
        }
    }
    threadgroup float4 partial[ProbeSide*ProbeSide];
    float normalization=1.f;
    for(unsigned k=0;k<ProbeTerms;++k) {
        float4 moment=simd_sum(terms[k]);
        if(simd_is_first()) partial[group]=moment;
        threadgroup_barrier(mem_flags::mem_threadgroup);
        if(lane==0) {
            float4 total=0;
            for(unsigned n=0;n<groups;++n) total+=partial[n];
            if(k==0) normalization=(4.f*pi)/total.w;
            result.coefficient[k]=float4(total.xyz*normalization,0);
        }
        threadgroup_barrier(mem_flags::mem_threadgroup);
    }
    // All lanes see the same camera. Reuse the reduction scratch after
    // the final harmonic and write the three windows into unused lanes.
    if(!f.inCabin) return;
    for(uint i=0;i<3;++i) {
        float4 power=simd_sum(ports[i]);
        if(simd_is_first()) partial[group]=power;
        threadgroup_barrier(mem_flags::mem_threadgroup);
        if(lane==0) {
            float4 total=0;
            for(uint n=0;n<groups;++n) total+=partial[n];
            float3 light=total.xyz*(pi/max(total.w,.0001f));
            for(uint j=0;j<3;++j) result.coefficient[i*3+j].w=light[j];
        }
        threadgroup_barrier(mem_flags::mem_threadgroup);
    }
}
// Air/laminate/air. Include the return from the inner interface and the
// extra optical path through the tinted sheet at grazing incidence.
float glazingReflection(float cosine,bool side,bool rear) {
    float c=saturate(cosine);
    float inside=sqrt(.569f+.431f*c*c);
    float rs=(c-1.523f*inside)/(c+1.523f*inside);
    float rp=(inside-1.523f*c)/(inside+1.523f*c);
    float surface=.5f*(rs*rs+rp*rp);
    float filter=exp2(-(side?1.38f:rear?1.95f:.87f)/inside);
    return surface+surface*filter*(1.f-surface)*(1.f-surface)/(1.f-filter*surface*surface);
}
// The glass is the last layer of the actual car. Glazing uses premultiplied
// radiance so the reflected sky is independent of the film's absorption.
fragment Shaded glassFragment(Raster in [[stage_in]],constant FrameData& f [[buffer(1)]],
                              texture2d<half> sky [[texture(0)]],depth2d<float> depth [[texture(2)]],
                              texturecube<half> probe [[texture(3)]],texturecube<half> mountains [[texture(13)]],
                              depth2d<float> staticShadow [[texture(14)]],
                              depth2d<float> carShadow [[texture(24)]],
                              texture2d<half> cloudMask [[texture(26)]]) {
    float3 N=normalize(in.n),V=normalize(f.eyeTime.xyz-in.p);
    float cosine=dot(N,V);
    if(cosine<=0) discard_fragment();
    float3 R=reflect(-V,N);
    float lod=log2(max(1.26f,.5f*float(probe.get_width())*length(fwidth(R))));
    float2 uv=in.uv;
    bool side=uv.y>1.5f;
    if(side) uv.y-=2.f;
    bool rear=!side && uv.y>.639f;
    float crack=0;
    Glaze liquid={float3(0),0,0,0};
    float footprint=length_squared(fwidth(N));
    if(f.conditions.x>0 || any(f.panels>.2f)) {
        float3 local=bodyCoordinates(in.p,f);
        float2 point=glazing::paneCoordinates(local,side,rear,f.conditions.w==0.f);
        crack=fractureAt(local,point,side,rear,f);
        if(f.conditions.x>0) {
            liquid=glaze(local,point,side,rear,N,f);
            float3 curved=normalize(N+liquid.tilt);
            R=reflect(-V,curved);
            // Estimate curvature separately from the pane footprint.
            // A sharp droplet cannot blur adjacent dry pixels.
            lod=max(lod,2.6f*liquid.cover);
        }
    }
    R=parallaxRay(R,in.p,f,probe,lod);
    float3 env=reflected(R,f,sky,probe,mountains,false,lod);
    float3 H=normalize(V+f.sun.xyz);
    float nl=saturate(dot(N,f.sun.xyz)),nh=saturate(dot(N,H));
    float sun=sunlight(in.p,N,f,depth,staticShadow,carShadow)*nl*projectedSun(in.p,f,cloudMask);
    float spec=ggx(nh,nl,max(cosine,.02f),.073f,.088f*footprint);
    float reflectance=glazingReflection(cosine,side,rear);
    float3 reflection=env*reflectance+spec*f.direct.rgb*sun*fresnel(float3(.044f),dot(V,H));
    float x=abs(uv.x-.5f)*2.f;
    float edge=side?min(min(uv.y,1-uv.y),.852f-uv.x):1.f-x;
    if(rear) {
        edge=rearGlass::edge(x,uv.y);
    } else if(!side) {
        edge=min(edge,min(uv.y-.034f,.342f-uv.y)*2.57f);
    }
    float frit=1-smoothstep(.029f,.042f,edge);
    if(!side && !rear) frit=max(frit,ceramicEdge(uv));
    float heater=heaterLines(uv.y)*(rear?1.f-frit:0.f);
    float transmittance=(side?.31f:(rear?.204f:.416f))*powr(cosine,.29f);
    // Dust accumulates on the rear and the side glass. The front screen
    // stays clear through the swept area; a rain film washes off the haze.
    float grit=f.patina.z*(side?.32f:rear?.53f:frit*.16f)*(1.f-.82f*f.conditions.x);
    transmittance*=1.f-grit;
    float transmission=(1-frit)*(1-reflectance)*transmittance;
    float3 tint=float3(.002f,.0047f,.0061f)*(.61f+.39f*nl);
    float3 color=reflection*float3(.89f,.976f,1.f)+tint+heater*float3(.013f,.008f,.005f);
    color+=grit*float3(.087f,.057f,.031f)*(f.sky.rgb+sun*f.direct.rgb);
    color*=1.f-.42f*liquid.edge;
    color+=f.sky.rgb*(.08f*liquid.bright+.006f*liquid.cover);
    color+=crack*float3(.29f,.34f,.37f);
    transmission*=(1.f-.38f*liquid.edge)*(1.f-crack);
    return outputColor(half4(half3(color),half(1.f-transmission)),in.clip.xy/f.sizes.xy,
                       writesMotion?in.opened:float4(0),f);
}
// A physical, in-car instrument. The independent HUD is composited after upscaling.
constant uint segments[12]={63,6,91,79,102,109,125,7,127,111,80,94};
float digit(float2 q,uint value) {
    if (max(abs(q.x),abs(q.y))>1.10f || value>11) return 0;
    uint mask=segments[value];
    float d=10.f;
    for(uint j=0;j<7;++j) {
        if((mask&(1u<<j))==0) continue;
        bool horizontal=(j%3)==0;
        float2 a=horizontal?float2(0,j==0?.88f:(j==3?-.88f:0)):
            float2(j<3?.7f:-.7f,(j==1||j==5)?.44f:-.44f);
        float2 v=abs(q-a);
        float2 offset=max(v-(horizontal?float2(.54f,0):float2(0,.31f)),float2(0));
        d=min(d,length(offset));
    }
    return 1.f-smoothstep(.086f,.152f,d);
}
#include "Instruments.h"
#include "Guidance.h"
// Paddock displays read the same snapshot as timing and in-car instruments.
// The second panel holds the most recent finish while the first counts up.
float3 trackClock(float2 uv,constant FrameData& frame) {
    bool last=uv.x>1.f;
    float2 p=float2(fract(uv.x)*8.4f,uv.y*2.42f-1.21f);
    uint value=uint(last?frame.timing.w:frame.timing.x);
    uint numbers[]={value/600000,value/60000%10,value/10000%6,value/1000%10,
                    value/100%10,value/10%10,value%10};
    float x[]={.56f,1.57f,3.01f,4.02f,5.52f,6.53f,7.54f};
    float led=0;
    for(uint i=0;i<7;++i)
        led+=digit(float2((p.x-x[i])*1.87f,p.y),numbers[i]);
    float d=min(length(float2(p.x-2.29f,abs(p.y)-.49f)),distance(p,float2(4.75f,-.85f)));
    led+=1.f-smoothstep(.072f,.134f,d);
    float3 color=last?float3(.13f,1.22f,.84f):float3(1.9f,.48f,.039f);
    float brightness=(last?value>0:frame.timing.z>0)?1.f:.38f;
    return float3(.002f,.003f,.004f)+led*color*brightness;
}

// Both images of the pit windows, time boards, marshal signals and
// starting lights use the same emission and the same simulation tick.
float3 venueLight(uint mat,float2 uv,float3 p,constant FrameData& f,thread float3& base) {
    float3 emission=0;
    if(mat==Lamp) {
        bool held=f.race.w>0 && f.race.x<0;
        if(uv.x<.5f) {
            if(held) base=float3(.006f,.012f,.008f);
            else emission=float3(.041f,1.91f,.493f);
        } else if(held && round(uv.x)<=4.f+floor(f.race.x)) emission=float3(3.1f,.042f,.004f);
    } else if(mat==MarshalBoard) {
        // The integer part of U is the marshal's station. A panel behind
        // the incident goes green while the approach flashes double yellow.
        float length=max(f.raceControl.x,1.f), ahead=f.raceControl.y-floor(uv.x);
        ahead-=round(ahead/length)*length;
        float2 panel=float2(fract(uv.x),uv.y);
        float2 dots=fract(panel*float2(25,15))-.5f;
        float fill=mix(1.f,.81f,smoothstep(.125f,.22f,dot(dots,dots)));
        if(f.raceControl.z>.5f) {
            if(cautionZone(ahead)) {
                float pulse=.62f+.38f*cos(f.eyeTime.w*10.f+step(.5f,panel.x)*pi);
                emission=float3(3.1f,1.56f,.014f)*pulse*fill;
            } else if(greenZone(ahead)) emission=float3(.02f,1.76f,.18f)*fill;
        }
    } else if(mat==Floodlight) {
        emission=base*(5.28f*floodPower(f));
    } else if(mat==Luminaire) {
        emission=base*(.42f+2.58f*f.climate.z+.67f*f.climate.y);
    } else if(mat==BuildingGlass && f.climate.z>0.f) {
        float2 cell=float2(dot(p.xz,float2(.719f,.624f)),p.y*.32f);
        float glow=adHash(floor(cell));
        float2 bar=abs(fract(cell)-.5f);
        float lit=1.f-smoothstep(.413f,.491f,max(bar.x,bar.y));
        emission=lit*f.climate.z*mix(float3(.002f,.006f,.011f),float3(.143f,.062f,.024f),smoothstep(.55f,.94f,glow));
    }
    return emission;
}

struct WetVenueSample {
    float4 clip [[position]];
    float3 point;
    float2 uv;
    half3 irradiance;
    uint mat [[flat]];
    uint rgb [[flat]];
};

vertex WetVenueSample wetVenueVertex(uint id [[vertex_id]],device const Vertex* vertices [[buffer(0)]],
                                     constant FrameData& f [[buffer(1)]]) {
    Vertex v=vertices[id];
    float3 p=float3(v.position);
    float3 plane=f.roadPlane.xyz;
    float height=dot(p-f.vehicle.xyz,plane);
    float3 image=p-2.f*plane*height;
    float ao=1.f-.76f*float(v.rgb>>24)/255.f;
    float3 light=f.sky.rgb*(ao*.65f)+f.direct.rgb*saturate(dot(float3(v.normal),f.sun.xyz));
    return {f.vp*float4(image,1),p,v.uv,half3(light/pi),v.tag&65535u,v.rgb};
}
fragment half4 wetVenueFragment(WetVenueSample in [[stage_in]],constant FrameData& f [[buffer(1)]]) {
    float3 offset=in.point-f.vehicle.xyz;
    float height=dot(offset,f.roadPlane.xyz);
    float eye=dot(f.eyeTime.xyz-f.vehicle.xyz,f.roadPlane.xyz);
    if(height<.01f || eye<.025f) discard_fragment();
    float3 surface=unpackColor(in.rgb);
    float3 light=venueLight(in.mat,in.uv,in.point,f,surface);
    float3 color=surface*float3(in.irradiance)+light;
    if(in.mat==TrackClock) color=trackClock(in.uv,f);
    // The local road tangent is reliable close to the camera. Fade out
    // beyond it so a crest or a distant bend falls back to the sky probe.
    float fade=(1.f-smoothstep(49.f,92.f,length(offset)))*smoothstep(.012f,.20f,height);
    return half4(half3(color),1.h)*half(fade);
}

// Wheels carry their rest coordinates in metres. Mask high frequencies
// as the projected footprint approaches the diameter of a drilled hole.
float wheelFinish(float2 xy,bool rotor) {
    float radius=length(xy);
    float pixel=max(fwidth(radius),.0001f);
    float resolved=1.f-smoothstep(.006f,.024f,pixel);
    float angle=atan2(xy.y,xy.x+.000001f);
    if(rotor) {
        float ring=round(clamp((radius-.108f)/.015f,0.f,4.f));
        float stepRadius=.108f+.015f*ring;
        float t=angle*(17.f/tau)+ring*.212f;
        float2 d=float2(radius-stepRadius,(fract(t+.5f)-.5f)*stepRadius*(tau/17.f));
        float perforation=1.f-smoothstep(.0015f,.0052f+pixel*.13f,length(d));
        float steel=cos(radius*2412.f)*(.146f*(1.f-smoothstep(.00045f,.0023f,pixel)));
        float inner=1.f-smoothstep(.089f,.109f,radius);
        return (.75f-.38f*inner+steel-.63f*perforation*resolved);
    }
    float stamp=abs(radius-.291f);
    float bars=1.f-smoothstep(.28f,.46f,abs(fract(angle*(42.f/tau)+.5f)-.5f));
    float arcs=bars*(1.f-smoothstep(.006f,.011f,stamp));
    float ribs=1.f-smoothstep(.0003f,.0026f,abs(stamp-.015f));
    return 1.f+resolved*(.51f*ribs+.218f*arcs);
}
// The two coordinates packed with the tread describe a circle in wheel
// space. Add the lateral coordinate in that same rotating frame so a
// stripe of grit does not span the entire rolling surface.
float3 treadPickup(float3 base,float2 xy,float3 p,constant FrameData& f) {
    if(!any(f.pickup>0.f)) return base;
    float3 local=bodyCoordinates(p,f);
    unsigned index=(local.x>0.f?1u:0u)+(local.z>0.f?2u:0u);
    float amount=f.pickup[index];
    if(amount<=0.f) return base;
    float4x4 wheel=f.model[FrontLeft+index];
    float axial=abs(dot(p-wheel[3].xyz,wheel[0].xyz))-.814f;
    float2 q=xy+float2(.74f,-.59f)*axial+float(index)*.52f;
    float radius=length(xy);
    float pixel=max(length(fwidth(q)),.0001f);
    float grains=1.f-smoothstep(.0016f,.009f,pixel);
    float patch=adNoise(q*31.f);
    float speck=mix(.5f,adNoise(q*186.f),grains);
    float deposit=smoothstep(.283f,.339f,radius+.029f*(patch-.6f));
    float land=smoothstep(.336f,.343f,radius);
    float coverage=deposit*(.23f+.63f*patch+.1f*land+.68f*(speck-.5f));
    float3 mineral=mix(float3(.187f,.123f,.071f),float3(.091f,.062f,.037f),f.conditions.x);
    return mix(base,mineral,saturate(coverage)*amount);
}
// Approximate the visible onset of incandescence at the pad track. The
// mounting bell stays dark and the drilled pattern modulates the hot band.
float3 discGlow(float3 local,float2 uv,constant FrameData& f) {
    unsigned index=(local.x>0.f?1u:0u)+(local.z>0.f?2u:0u);
    float temp=f.rotors[index];
    float heat=smoothstep(484.f,834.f,temp);
    float hot=smoothstep(795.f,1220.f,temp);
    float track=smoothstep(.085f,.115f,length(uv));
    return (float3(1.43f,.091f,.013f)*heat*heat+float3(2.34f,1.16f,.31f)*hot)*track;
}
float letterCoverage(texture2d<half> sheet,float2 uv) {
    // At grazing angles a long strip covers many more texels along its
    // length than across its height. Keep the vertical strokes.
    constexpr sampler letters(coord::normalized,address::clamp_to_edge,
                              filter::linear,mip_filter::linear,max_anisotropy(8));
    float ink=float(sheet.sample(letters,uv*float2(1.f,6.f/7.f),bias(-.32f)).r);
    return mix(ink,smoothstep(.123f,.842f,ink),.52f);
}

// Joint edges, sunk tie holes and tyre transfer share one continuous metre
// scale along the wall, including the chamfer. The silhouette of the paint
// at the joint is kept wider than a pixel only at close range.
void barrierFinish(float2 uv,float4 grain,float3 cement,texture2d<half> noise,
                   thread float3& base,thread float3& n,thread float& rough,thread float& occlusion) {
    constexpr float span=2.f*float(WallLength)/float(WallSteps);
    float seam=(fract(uv.x/span+.5f)-.5f)*span;
    float2 pixel=fwidth(uv);
    float width=max(.0005f,.48f*pixel.x);
    float footprint=max(pixel.x,pixel.y);
    float relief=1.f-smoothstep(.016f,.14f,footprint);
    float radius=abs(seam);
    float join=1.f-smoothstep(.0025f,.0085f+width,radius);
    float bevel=(1.f-smoothstep(.009f,.022f+width,radius))*sign(seam);
    float2 tie=float2(radius-.178f,abs(uv.y-.785f)-.196f);
    float radial=length(tie);
    float hole=1.f-smoothstep(.008f,.014f+.39f*footprint,radial);
    float2 slope=tie*float2(sign(seam),sign(uv.y-.785f))/max(.001f,radial);
    float2 pits=slope*hole*.39f;
    float3 T=normalize(cross(n,float3(0,1,0)));
    float3 B=cross(T,n);
    float2 detail=.087f*(grain.rb-.5f)-float2(.39f*bevel,0)-pits;
    n=normalize(n+relief*(T*detail.x+B*detail.y));

    // Localised wheel scuffs and a diffuse band of road dust. Noise is
    // stretched along the driving direction, independent of vehicle motion.
    float4 wide=float4(noise.sample(wrapTex,float2(uv.x*.0137f,.203f+uv.y*.072f)));
    float y=uv.y-.513f-.118f*(wide.g-.5f)-.066f*(wide.b-.5f);
    float4 tread=float4(noise.sample(wrapTex,float2(uv.x*.023f,y*.811f)));
    float band=abs(y+.058f*(grain.g-.5f));
    float rub=(1.f-smoothstep(.021f,.15f,band))*
              smoothstep(.493f,.749f,wide.g+.265f*(tread.b-.5f)+.13f*(grain.g-.5f));
    float chips=smoothstep(.60f,.88f,grain.g+.19f*(grain.r-.5f)+.16f*abs(bevel)*relief);
    base=mix(base,cement*.8f,chips*.63f);
    base=mix(base,float3(.022f,.021f,.018f),rub*.81f);
    base*=.81f+.19f*smoothstep(.26f,.67f,uv.y)+.091f*(wide.g-.5f);
    occlusion*=1.f-relief*(.72f*join+.48f*hole);
    rough=.646f+.19f*(grain.g-.5f)-.153f*rub;
}
#include "Finishes.h"
#include "Coast.h"
#include "Projectors.h"
fragment Shaded surfaceFragment(Raster in [[stage_in]],
                              device const CircuitLights& lights [[buffer(4)]],
                              constant Irradiance& bounced [[buffer(2)]],
                              constant FrameData& f [[buffer(1)]],
                              texture2d<half> sky [[texture(0)]],
                              texture2d<half> noise [[texture(1)]],
                              depth2d<float> depth [[texture(2)]],
                              texturecube<half> probe [[texture(3)]],
                              texture2d<half> banner [[texture(4)]],
                              texture2d<half> asphalt [[texture(5)]],
                              texture2d<half> asphaltNormal [[texture(6)]],
                              texture2d<half> worn [[texture(7)]],
                              texture2d<half> stones [[texture(8)]],
                              texture2d<half> ground [[texture(9)]],
                              texture2d<half> concrete [[texture(10)]],
                              texture2d<half> trees [[texture(11)]],
                              texture2d<half> rear [[texture(12)]],
                              texturecube<half> mountains [[texture(13)]],
                              depth2d<float> staticShadow [[texture(14)]],
                              texture2d<half> land [[texture(15)]],
                              texture2d<half> rock [[texture(16)]],
                              texture2d<half> rockNormal [[texture(17)]],
                              texture2d<half> plaster [[texture(18)]],
                              texture2d<half> lcd [[texture(19)]],
                              texture2d<half> response [[texture(20)]],
                              texture2d<half> wetCars [[texture(21)]],
                              texture2d<half> leftDoor [[texture(22)]],
                              texture2d<half> rightDoor [[texture(23)]],
                              depth2d<float> carShadow [[texture(24)]],
                              texture2d<half> cloudMask [[texture(26)]],
                              texture2d<half> waterLine [[texture(27)]]) {
    uint mat=in.tag&65535;
    if(vehicleSurface && mat==Deck) {
        float2 local=in.materialPoint;
        if(usesCoverage && local.y>-.64f && local.y<1.345f && abs(local.x)<.735f) discard_fragment();
        mat=Paint;
    }
    if(vehicleSurface && (mat==LapDisplay || mat==Screen)) {
        bool timer=mat==LapDisplay;
        float3 image=timer?lapDisplay(in.uv,f,lcd):instrument(in.uv,f,lcd);
        return outputColor(half4(half3(coverLens(image,in,f,timer)),1),float2(0),float4(0),f);
    }
    if(!vehicleSurface && mat==TrackClock)
        return outputColor(half4(half3(trackClock(in.uv,f)),1),in.clip.xy/f.sizes.xy,
                           writesMotion?in.opened:float4(0),f);
    if(cabinSurface && mat==Mirror) {
        float3 local=bodyCoordinates(in.p,f);
        float side=local.x;
        float3 view;
        if(abs(side)>.5f) {
            // Each convex reflector sees its own rear fender and sightline.
            // Unwrap the polar mesh, including the asymmetric outer corners.
            float2 r=mirrorPolar(in.uv);
            float r2=dot(r,r);
            float2 at=.5f-r*(.427f+.041f*r2);
            float4 bead=0;
            if(f.conditions.x>0) {
                bead=beads(r*mirrorSize(f),68.f,f.eyeTime.w,1.f,f.conditions.x);
                at+=bead.xy*float2(.022f,.057f);
            }
            at=clamp(at,.002f,.998f);
            view=float3(side<0?leftDoor.sample(clampTex,at).rgb:rightDoor.sample(clampTex,at).rgb);
            view*=float3(.696f,.79f,.894f)*(1.f-.094f*r2-.22f*bead.z);
            view+=f.sky.rgb*(.093f*bead.w+.16f*bead.z*saturate(bead.y-bead.x));
            view=mix(view,.41f*f.sky.rgb,mirrorCrack(r,side,f));
        } else {
            float2 at=float2(1.f)-in.uv;
            view=rearWindow(at,f,rear);
            // Soft shadow of the black seal at the edge of the flat glass.
            float2 border=min(at,1.f-at)*float2(3.9f,1.f);
            view*=.63f+.37f*smoothstep(0.f,.041f,min(border.x,border.y));
        }
        return outputColor(half4(half3(view),1),float2(0),float4(0),f);
    }
    float3 normalSurface=normalize(in.n);
    float3 n=normalSurface;
    float3 eyeVec=f.eyeTime.xyz-in.p;
    float distanceToEye=length(eyeVec);
    float3 V=eyeVec/max(.0001f,distanceToEye);
    float3 L=f.sun.xyz;
    float3 base=float3(in.albedo.rgb);
    float rough=.69f,metal=0,occlusion=1.f,coverage=1.f,sheen=0.f;
    float2 uv=in.uv;
    float3 emission=0.f;
    if(!vehicleSurface && mat==Road) {
        float2 frequency=uv*.50f;
        float4 detail=float4(asphaltNormal.sample(wrapTex,frequency));
        float4 aggregate=float4(asphalt.sample(wrapTex,frequency));
        float3 grain=aggregate.rgb;
        float4 macroscopic=float4(worn.sample(wrapTex,uv/30.f));
        float3 macro=macroscopic.rgb;
        float4 variation=float4(noise.sample(wrapTex,uv*.035f));
        float braking=base.b;
        float line=uv.x-(base.r-.502f)*8.25f+.48f*(variation.g-.5f);
        float rubber=(1.f-smoothstep(.11f,.51f,abs(abs(line)-.839f)))*(.44f+.72f*base.g);
        float wear=1.f-smoothstep(.4f,2.9f,abs(line));
        base=mix(grain*float3(1.21f,1.78f,2.21f),macro*float3(.56f,.63f,.79f),.49f)+.008f;
        base*=.98f+.21f*variation.g-.38f*rubber*(.45f+.73f*variation.a)-.16f*wear;
        base*=1.f+.20f*smoothstep(4.55f,5.95f,abs(uv.x));
        // Longitudinal paving seams, resurfaced strips and tyre deposits share
        // the centreline coordinate system. Filter narrower marks by pixel width.
        float4 grooves=float4(noise.sample(wrapTex,uv*float2(.164f,.017f)));
        float width=max(.008f,fwidth(uv.x));
        float joint=3.62f*abs(fract(uv.x/3.62f+.54f+.027f*(variation.g-.5f))-.5f);
        float seam=(1.f-smoothstep(.008f,.021f+width,joint))*min(1.f,.049f/width);
        float soiling=smoothstep(.64f,.85f,variation.g+.27f*grooves.b);
        float mottle=.83f+.23f*grooves.g+.118f*variation.b;
        base*=mottle-.28f*seam-.17f*soiling;
        float brakePath=line+.53f*sin(uv.y*.0207f)+.13f*(variation.g-.5f);
        float track=abs(abs(brakePath)-.823f);
        float lockup=braking*(1.f-smoothstep(.051f,.133f+width,track))*min(1.f,.22f/width);
        float deposits=lockup*(.13f+.37f*grooves.a+.08f*grooves.b);
        base*=1.f-deposits;
        // The sweep of the apex cleans two broad strips, leaving marbles
        // in the shoulders. Pitch of narrow marks fades with the mip level.
        float border=smoothstep(2.33f,4.36f,abs(line)+.61f*(variation.g-.5f));
        float shoulder=smoothstep(3.68f,6.41f,abs(uv.x));
        float patchiness=smoothstep(.43f,.69f,.63f*grooves.g+.37f*variation.g);
        float outside=saturate((border*.61f+shoulder*.73f)*(.42f+1.16f*patchiness));
        float pellets=detail.z*outside;
        float chips=aggregate.a*(.21f+.49f*shoulder);
        float tar=macroscopic.a*(.42f+.58f*smoothstep(.13f,.62f,variation.g));
        float apron=.86f*shoulder*patchiness;
        float polish=(1.f-smoothstep(.12f,.74f,track))*(.12f+.6f*braking);
        base=mix(base,float3(.018f,.017f,.017f),tar*.83f);
        base*=1.f-.36f*chips-.09f*polish-.18f*apron;
        base=mix(base,float3(.0078f,.0074f,.008f),pellets*.94f);
        // Broken streaks from rubber pickup under threshold braking.
        float smear=abs(abs(brakePath+.116f+.29f*variation.g)-.798f);
        float drag=1.f-smoothstep(.038f,.118f+width,smear);
        float pickup=drag*braking*smoothstep(.23f,.76f,grooves.g)*min(1.f,.177f/width);
        base*=1.f-.38f*pickup;
        // Launch marks behind staggered grid boxes. This is part of the road
        // material and adds no overlapping polygons in the depth buffer.
        bool ardennes=f.sun.w>.5f && f.sun.w<.9f;
        if(f.sun.w>.5f && uv.y>(ardennes?6848.f:6070.f)) {
            float gridStep=ardennes?7.25f:5.61f;
            float box=((ardennes?7004.f:6213.f)-8.3f-uv.y)/gridStep;
            float distance=(ceil(box+.19f)-box)*gridStep;
            float center=(fract(ceil(box+.19f)*.5f)>.25f?1.f:-1.f)*(ardennes?2.65f:3.4f);
            float stripe=abs(abs(uv.x-center+.08f*(grooves.g-.5f))-.825f);
            float tire=(1.f-smoothstep(.065f,.166f+width,stripe))*min(1.f,.25f/width);
            float falloff=smoothstep(.31f,1.36f,distance)*(1.f-smoothstep(1.46f,4.48f,distance));
            base*=1.f-tire*falloff*(.17f+.42f*grooves.a);
        }
        // Convert the normal map's U,V directions to the actual orientation of the track.
        float3 dx=dfdx(in.p),dy=dfdy(in.p);
        float2 du=dfdx(uv),dv=dfdy(uv);
        float3 T=normalize(dx*dv.y-dy*du.y);
        float3 B=normalize(dy*du.x-dx*dv.x);
        float side=sign(du.x*dv.y-du.y*dv.x);
        n=normalize(n+(T*(detail.x-.5f)-B*(detail.y-.5f))*.73f*side);
        float paving=.682f+.366f*(detail.w-.545f)+.061f*seam-.076f*rubber-.103f*deposits;
        rough=clamp(paving+.092f*pellets+.135f*chips-.26f*tar-.063f*polish-.052f*pickup,.34f,.94f);
    } else if(!vehicleSurface && (mat==Kerb || mat==Runoff || mat==Stripe)) {
        float4 a=float4(noise.sample(wrapTex,in.p.xz*.148f));
        float dirt=saturate((a.g-.28f)*4.f);
        base*=.706f+.252f*dirt+.252f*(a.r-.5f);
        rough=.6f;
        if(mat==Kerb || mat==Runoff || normalSurface.y>.77f) {
            float4 wear=float4(noise.sample(wrapTex,uv*float2(.34f,.13f)));
            float4 paint=float4(asphalt.sample(wrapTex,uv*.36f));
            float3 scuffs=paint.rgb;
            float bare=smoothstep(.54f,.69f,.57f*wear.g+.24f*wear.b+.19f*a.g);
            float damaged=saturate(bare*.81f+paint.a*(mat==Kerb?.92f:.67f));
            float scrub=uv.x+.223f*uv.y+.074f*(a.g-.5f);
            float distance=abs(fract(scrub*.283f+.5f)-.5f);
            float streak=1.f-smoothstep(.013f,.045f+fwidth(distance),distance);
            float streaks=streak*smoothstep(.38f,.58f,wear.g)*(.35f+.38f*a.b);
            base=mix(base,scuffs*1.26f,damaged)*(1.f-streaks);
            rough=.535f+.193f*damaged+.136f*wear.a;
            if(mat==Kerb) {
                float cuts=uv.y*.6253f;
                float gap=abs(fract(cuts+.5f)-.5f);
                float width=max(.004f,.45f*fwidth(cuts));
                float joint=(1.f-smoothstep(.002f,.007f+width,gap))*min(1.f,.014f/width);
                float edge=1.f-smoothstep(.007f,.027f+width,gap);
                base*=1.f-.639f*joint-.16f*edge;
                // Fluted, worn serrations. Use the same metred spacing
                // along both sides, regardless of the road's world angle.
                float flute=uv.y*3.7518f;
                float amount=1.f-smoothstep(.18f,.65f,fwidth(flute));
                float flank=cos(tau*flute)*amount;
                float3 along=dfdx(in.p)*dfdx(uv.y)+dfdy(in.p)*dfdy(uv.y);
                float3 tangent=along*rsqrt(max(.0000001f,dot(along,along)));
                base*=.91f+.09f*flank;
                n=normalize(n+float3(a.b-.5f,0,wear.b-.5f)*.16f+tangent*.195f*flank);
            }
        }
    } else if(!vehicleSurface && mat==Pasture) {
        float2 p=in.p.xz;
        float4 hills=float4(noise.sample(wrapTex,p*.00081f));
        float4 tuft=float4(noise.sample(wrapTex,p*.0232f));
        float4 scrub=float4(noise.sample(wrapTex,p*.0043f));
        // Spectral measurements are linear reflectance, not sRGB imagery.
        // Blend large-scale land use with the finer grass and mineral detail.
        float2 cell=(p+float2(10240,9600))/float2(20480,15360);
        constexpr sampler valley(coord::normalized,address::clamp_to_edge,filter::linear,mip_filter::linear,
                                 max_anisotropy(4));
        float4 sample=float4(land.sample(valley,cell));
        float3 albedo=sample.rgb/3.5f;
        float ndvi=sample.a*1.2f-.2f;
        float inset=min(min(cell.x,cell.y),min(1-cell.x,1-cell.y));
        float surveyed=smoothstep(.002f,.038f,inset);
        float dry=saturate(1.48f*hills.g+.87f*scrub.g-.64f);
        dry=mix(dry,saturate(1.37f-1.52f*ndvi+.47f*(scrub.g-.5f)),surveyed*.74f);
        float3 groundColor=mix(float3(.342f,.616f,.279f),float3(.94f,.859f,.673f),dry);
        // Two directions of cut across the valley. Restrict the bands to
        // open grass, and remove sub-pixel rows on receding slopes.
        float2 along=float2(dot(p,float2(.949f,.316f)),dot(p,float2(-.49f,.872f)));
        float2 swath=along/float2(9.8f,12.9f)+in.p.y*.042f+(hills.g-.5f)*.45f;
        float2 stripe=cos(tau*swath)*(1.f-smoothstep(.167f,.48f,fwidth(swath)));
        float hay=mix(stripe.x,stripe.y,smoothstep(.41f,.57f,hills.g));
        float field=surveyed*smoothstep(.94f,.99f,n.y)*smoothstep(.153f,.46f,ndvi);
        float cover=field*(1.f-smoothstep(.64f,.83f,ndvi));
        float3 detail=float3(ground.sample(wrapTex,p*.077f).rgb);
        float3 wide=float3(ground.sample(wrapTex,(p+in.p.y*.47f)/99.f).rgb);
        float3 local=mix(detail,wide,.33f)*groundColor;
        local*=1.f+.095f*hay*cover;
        local+=dry*float3(.012f,.013f,.010f)*(.64f+.72f*tuft.g);
        float3 terrain=max(albedo*float3(1.13f,1.04f,.84f)-.007f,.009f);
        float coverage=surveyed*(.18f+.73f*smoothstep(32.f,485.f,distanceToEye));
        base=mix(local,terrain,coverage)*(.73f+.54f*tuft.g+.39f*(scrub.b-.5f));
        base*=1.f-.30f*smoothstep(.06f,.4f,1.f-n.y);
        n=normalize(n+float3(tuft.r-.5f,0,tuft.b-.5f)*.34f);
        rough=.88f;
    } else if(!vehicleSurface && mat==Sandstone) {
        float2 p=float2(uv.x,-in.p.y+sin(uv.x*.23f)*.32f+.031f*uv.x);
        float4 cliff=float4(noise.sample(wrapTex,p*float2(.021f,.046f)));
        float2 small=p*float2(.233f,.271f);
        float2 wide=p*float2(.082f,.114f)+.027f*(cliff.gb-.5f);
        float blend=smoothstep(.24f,.71f,cliff.g);
        float3 scree=mix(float3(rock.sample(wrapTex,small).rgb),float3(rock.sample(wrapTex,wide).rgb),blend);
        float2 detail=mix(float2(rockNormal.sample(wrapTex,small).rg),float2(rockNormal.sample(wrapTex,wide).rg),blend)-.5f;
        base=scree*float3(.78f,.83f,.82f)*(.64f+.72f*cliff.g);
        float3 tangent=normalize(cross(float3(0,1,0),n));
        n=normalize(n+1.64f*(tangent*detail.x+cross(n,tangent)*detail.y));
        occlusion*=.61f+.39f*smoothstep(0.f,.25f,scree.g);
        rough=.84f;
    } else if(!vehicleSurface && (mat==WallPaint || mat==Barrier || mat==LetteredBarrier)) {
        if(mat==LetteredBarrier) {
            float ink=letterCoverage(banner,in.materialPoint);
            if(uv.y>=.54f && uv.y<=1.02f) base=mix(base,float3(.965f),ink);
        }
        float4 stain=float4(noise.sample(wrapTex,uv*float2(.19f,.52f)));
        float3 cement=float3(plaster.sample(wrapTex,uv*float2(.49f,-.57f)).rgb);
        base*=.52f+.26f*stain.g+.12f*stain.r+.96f*cement.g;
        rough=.56f;
        if(mat!=WallPaint) barrierFinish(uv,stain,cement,noise,base,n,rough,occlusion);
    } else if(!vehicleSurface && mat==Rock && uv.x>=3.9f && f.sun.w==0.f) {
        bayRock(in.p,uv,noise,rock,rockNormal,n,base);
        rough=.87f;
    } else if(!vehicleSurface && (mat==Grass || mat==Gravel || mat==Rock || mat==Concrete)) {
        float2 coords=in.p.xz+in.p.y*float2(.21f,.83f);
        float4 nearTex=float4(noise.sample(wrapTex,coords*(mat==Gravel?.084f:.031f)));
        float4 farTex=float4(noise.sample(wrapTex,coords*.0031f));
        base*=max(.33f,.89f+.62f*(nearTex.r-.5f)+.72f*(nearTex.b-.5f)+.96f*(farTex.g-.5f));
        if(mat==Rock) {
            float3 strata=float3(ground.sample(wrapTex,(in.p.xz+in.p.y*float2(1,.34f))/106.f).rgb);
            base=base*.23f+strata*float3(.34f,.52f,.51f);
            float3 scree=float3(stones.sample(wrapTex,(in.p.xz+in.p.y*float2(1,-1))/127.f).rgb);
            base=mix(base,scree*float3(.43f,.47f,.57f),smoothstep(.09f,.62f,1.f-n.y));
            float windward=saturate(1.53f*n.y-.19f*n.x-.45f);
            float snowHeight=in.p.y+farTex.g*55.f+nearTex.b*19.f+windward*42.f;
            float snow=smoothstep(272.f,315.f,snowHeight);
            base*=.79f+.29f*farTex.g;
            base=mix(base,float3(.6f,.67f,.75f),snow*windward);
        }
        if(mat==Gravel) base=float3(stones.sample(wrapTex,uv/2.8f).rgb)*.75f;
        if(mat==Concrete) base=float3(concrete.sample(wrapTex,uv/2.f).rgb)*1.16f;
        if(mat==Grass && f.sun.w>.5f && f.sun.w<.9f) {
            float3 blades=float3(ground.sample(wrapTex,coords/13.7f).rgb);
            base*=.39f+blades*float3(1.96f,2.18f,2.3f);
            base*=.79f+.32f*nearTex.g;
        } else if(mat==Grass) {
            base=float3(ground.sample(wrapTex,coords/13.7f).rgb)*.91f;
            base*=mix(float3(.39f,.6f,.37f),float3(1.19f,1.f,.66f),saturate(farTex.g*2.9f-.87f));
        }
        n=normalize(n+float3(nearTex.r-.5f,0,nearTex.b-.5f)*(mat==Concrete?.09f:.42f));
        rough=.89f;
    } else if(vehicleSurface && mat==Paint) {
        float3 grain=float3(noise.sample(wrapTex,in.materialPoint*1.53f).rbg)-.5f;
        // Microscopic waviness in the clear film broadens long reflections
        // before individual flakes become visible. Anchor all scales to the panel.
        float3 body=bodyCoordinates(in.p,f);
        float2 enamel=body.xz+body.y*float2(.83f,.673f);
        float resolve=1.f-smoothstep(.0018f,.017f,length(fwidth(enamel)));
        float3 peel=float3(noise.sample(wrapTex,enamel*.339f).bgr)-.5f;
        float3 slope=(f.model[Body]*float4(peel*.013f+grain*.005f*resolve,0)).xyz;
        n=normalize(n+slope);
        float angle=saturate(dot(n,V));
        // Pigment-dependent flake tint under a neutral clear film. Preserve
        // the S6's warm reflectance while keeping the R4's blue highlights.
        base=f.livery.w>0.f?entrantPaint(base,body,f):racePaint(base,body,f);
        float cold=smoothstep(.01f,.23f,base.b-base.r);
        float3 edge=mix(float3(.631f,.355f,.281f),float3(.36f,.49f,.64f),cold);
        float3 face=mix(float3(1.065f,.89f,.79f),float3(.81f,.987f,1.044f),cold);
        base*=mix(edge,face,sqrt(angle));
        float flake=smoothstep(.177f,.369f,grain.g+grain.b*.41f)*resolve;
        base*=1.f+.16f*grain.r+.05f*grain.b;
        base=mix(base,sqrt(base),.157f*flake);
        rough=.248f+.042f*grain.g+.018f*peel.r;
        metal=.468f+.139f*grain.r+.036f*flake;
        bodyFinish(base,rough,metal,angle,flake,f);
        // Printed vinyl has no metallic flakes. Let the clear coat pass
        // over both the decal and the paint underneath.
        float vinyl=0;
        base=raceMarkings(saturate(base),body,f,banner,vinyl);
        metal*=1.f-vinyl;
        rough=mix(rough,.352f,vinyl);
        if(f.conditions.x>0 && distanceToEye<10.f) {
            // Beads stay in panel space as the car passes through probe
            // updates. A thin film broadens the flake, leaving a sharp coat.
            float3 carPoint=bodyCoordinates(in.p,f);
            Coating bead=panelBeads(carPoint,n,f);
            float close=1.f-smoothstep(6.4f,10.f,distanceToEye);
            n=normalize(n+close*.31f*bead.slope);
            rough+=.09f*close*bead.cover;
            base*=1.f-.22f*bead.rim*close;
            emission+=close*bead.glint*.19f*f.sky.rgb;
        }
    } else if(vehicleSurface && mat==HelmetShell) {
        rough=.232f;
        metal=.13f;
        base=helmetFinish(in.uv,f,banner);
    } else if(vehicleSurface && mat==Visor) {
        rough=.104f;
        metal=.716f;
        base=shieldFinish(dot(V,n),in.uv,f,banner);
    } else if(vehicleSurface && mat==Glass) {
        // Only the index-reduced opponents reach this path. Full models
        // still use the separate transmissive layer and physical cabin.
        base=float3(.0019f,.0031f,.0042f);
        rough=.116f;
        metal=.07f;
    } else if(vehicleSurface?mat==Mirror:mat==BuildingGlass) {
        rough=mat==BuildingGlass?.135f:.066f;
        if (mat==Mirror) metal=.98f;
        else emission=venueLight(mat,uv,in.p,f,base);
    } else if(vehicleSurface && (fabric(mat) || mat==Anodized)) {
        cabinFinish(mat,in.tag>>16,in.materialPoint,in.p,f,noise,n,base,rough,metal,sheen);
    } else if(cabinSurface && mat==Carbon && (in.tag>>16)==Steering) {
        twill(in.materialPoint,V,f,base,rough);
    } else if(vehicleSurface && (mat==Carbon || mat==Rubber || mat==Cockpit || mat==Seat)) {
        rough=mat==Carbon?.32f:(mat==Rubber?.69f:.78f);
        float grain=float(noise.sample(wrapTex,in.materialPoint*1.36f).r)-.5f;
        base*=1.f+.34f*grain;
        if(mat==Cockpit) occlusion=.69f;
        if(mat==Rubber) {
            rubberFinish(in.uv,in.p,f,base,rough);
        }
        if(mat==Carbon) {
            float2 weave=float2(in.materialPoint.x+in.materialPoint.y,
                                in.materialPoint.x-in.materialPoint.y)*137.f;
            float2 span=fwidth(weave);
            float visible=1.f-smoothstep(.29f,.62f,max(span.x,span.y));
            float strand=cos(tau*weave.x)*cos(tau*weave.y);
            base*=1.f+visible*strand*.47f;
            rough+=visible*strand*.036f;
        }
    } else if(vehicleSurface && isLamp(mat)) {
        lampOptics(mat,bodyCoordinates(in.p,f),n,V,in.uv.y,int(round(in.materialPoint.y)),f,emission,base,rough);
        emission*=in.materialPoint.x;
    } else if(vehicleSurface && mat==Grille) {
        float2 grid=in.materialPoint*float2(49.f,56.5f);
        float2 cell=fract(grid+float2(.5f*fmod(abs(floor(grid.y)),2.f),0.f))-.5f;
        float edge=max(abs(cell.x),.5f*abs(cell.x)+.85f*abs(cell.y));
        float footprint=max(fwidth(grid.x),fwidth(grid.y));
        float holes=mix(smoothstep(.319f,.439f,edge),.44f,smoothstep(.19f,.87f,footprint));
        base*=mix(.046f,2.8f,holes);
        rough=.53f;
        metal=.38f;
    } else if(vehicleSurface && mat==Rotor) {
        float surface=wheelFinish(in.uv,true);
        base*=surface;
        emission=discGlow(bodyCoordinates(in.p,f),in.uv,f)*surface;
        rough=.43f;
        metal=.64f;
    } else if(vehicleSurface && mat==Brake) {
        rough=.49f;
        metal=.33f;
    } else if(!vehicleSurface && mat==Guardrail) {
        railFinish(uv,in.p,f.conditions.x,noise,n,base,rough,metal,occlusion);
    } else if(!vehicleSurface && mat==Reflector) {
        float3 toCar=f.vehicle.xyz-in.p;
        float range=length(toCar);
        float3 toward=toCar/max(range,.001f);
        float cone=smoothstep(.63f,.93f,dot(-toward,f.forward.xyz));
        float gain=cone*powr(saturate(dot(V,toward)),18.f)*saturate(dot(toward,n));
        emission=base*gain*f.lamps[0].z*(.36f+.6f*f.conditions.x+3.1f*f.climate.z)*(1.f-smoothstep(32.f,81.f,range));
        rough=.27f;
    } else if(vehicleSurface?(mat==Polished || mat==Rim):mat==Rail) {
        rough=mat==Polished?.158f:.35f; metal=.85f;
    } else if(!vehicleSurface && mat==Lamp) {
        rough=.24f;
        emission=venueLight(mat,uv,in.p,f,base);
    } else if(!vehicleSurface && (mat==MarshalBoard || mat==Floodlight || mat==Luminaire)) {
        if(mat==Floodlight) rough=.32f;
        emission=venueLight(mat,uv,in.p,f,base);
    } else if(!vehicleSurface && mat==PitCrew) {
        // Diffuse fill from the white ceiling panels. On smoked shields
        // the same rectangular softboxes run along the curved highlight.
        emission=base*(.059f+.12f*saturate(n.y));
        if(uv.x>32.f) {
            float h=reflect(-V,n).y;
            rough=.176f;
            metal=.34f;
            emission+=float3(.53f,.724f,.873f)*(.026f+.11f*saturate(h)
               +.318f*(1.f-smoothstep(.016f,.059f,abs(h-.39f))));
        }
    } else if(!vehicleSurface && mat==WorkshopBadge) {
        float logo=decalMask(banner,float2(fract(uv.x),uv.y)-.5f,960.f+360.f*floor(uv.x),360.f);
        base=mix(base,float3(.86f),logo);
        emission=base*(.38f+.53f*f.climate.z);
    } else if(!vehicleSurface && mat==PitNumber) {
        uint number=uint(uv.x);
        float2 p=float2(4.53f*fract(uv.x),2.76f*uv.y-1.38f);
        float glyph=digit(p-float2(1.19f,0),number/10)+digit(p-float2(3.34f,0),number%10);
        base=mix(base,float3(.86f),glyph);
        emission=base*.12f;
    } else if(!vehicleSurface && mat==DistanceBoard) {
        float tile=floor(uv.x);
        float x=(tile>=2.f?.75f:tile*.125f)+fract(uv.x)*.125f;
        // Give the numerals a taller cap height. Increase contrast only
        // when each stroke has shrunk to about one screen pixel.
        float ink=letterCoverage(banner,float2(x,(1.5f+.875f*(uv.y-.5f))/6.f));
        float small=smoothstep(.05f,.091f,fwidth(uv.y));
        ink=mix(ink,smoothstep(.112f,.72f,ink),small*.62f);
        base=mix(base,float3(.004f),ink);
        emission=base*.029f;
    } else if(!vehicleSurface && mat==Flag) {
        n=normalize(cross(dfdy(in.p),dfdx(in.p)));
        if(dot(n,V)<0) n=-n;
        if(f.sun.w>.5f && f.sun.w<.9f) {
            float edge=max(.0001f,.5f*fwidth(uv.x));
            base=mix(float3(.009f),float3(.965f,.69f,.006f),smoothstep(1.f/3-edge,1.f/3+edge,uv.x));
            base=mix(base,float3(.68f,.013f,.047f),smoothstep(2.f/3-edge,2.f/3+edge,uv.x));
        }
        emission=base*(.09f+.1f*abs(dot(n,L)));
    } else if(vehicleSurface?mat==Plate:(mat==Banner || mat==Sign)) {
        float2 textUV=mat==Sign?uv:(mat==Banner?uv*float2(1,1.f/6.f):float2(.27f+.46f*uv.x,(1.f+uv.y)/6.f));
        float ink=letterCoverage(banner,textUV);
        base=mix(base,float3(.94f),ink);
        if(mat==Plate) {
            if(f.livery.w>0 || f.customPaint.w>0) {
                float2 point=(uv-.5f)*float2(7.f,-2.8f);
                uint number=uint(max(f.livery.w,f.customPaint.w));
                ink=digit(point+float2(1.03f,0),number/10)+digit(point-float2(1.03f,0),number%10);
                base=mix(float3(.008f),float3(.94f),ink);
            }
            emission=ink*.14f;
        }
    } else if(!vehicleSurface && usesCoverage && (mat==Leaves || mat==Bough)) {
        float4 crown=float4(trees.sample(leafDetail,uv));
        coverage=smoothstep(.07f,.77f,crown.a);
        if(coverage<(f.samples>1?.04f:.42f)) discard_fragment();
        crown.rgb/=max(crown.a,.12f);
        float3 leafTint=base*mix(.24f,1.65f,crown.r);
        base=mix(leafTint,float3(.061f,.044f,.029f),crown.b);
        float3 axis=float3(-n.z,0,n.x);
        float tilt=abs(dot(n,V));
        if(mat==Bough) {
            n=normalize(.72f*n+axis*(crown.g-.5f)*1.67f+float3(0,.51f,0));
        } else {
            n=normalize(axis*(crown.g-.5f)*1.52f+float3(0,.68f,0)+n*dot(V,n)*.26f);
            coverage*=smoothstep(.38f,.72f,tilt);
            if(coverage<(f.samples>1?.04f:.42f)) discard_fragment();
        }
        // A thin canopy transmits light on its reverse face. The shadow map
        // already filters its alpha silhouettes, so use a single PCF lookup.
        float3 light=f.sky.rgb*(.32f+crown.r);
        if(directSun(f.climate.y)) {
            float4 q=f.lightVP*float4(in.p+n*.018f,1);
            float2 suv=q.xy*float2(.5f,-.5f)+.5f;
            float shade=depth.sample_compare(shadowSampler,suv,q.z-.00012f);
            float edge=max(abs(q.x),abs(q.y));
            if(edge>.84f) shade=mix(shade,distantLight(in.p,n,f,staticShadow),smoothstep(.84f,1.f,edge));
            float cosine=dot(n,L);
            float back=saturate(-dot(V,L));
            float lobes=saturate(cosine)+.24f*saturate(-cosine)+.13f*back;
            light+=f.direct.rgb*(lobes*(.23f+.77f*shade)+.11f*back);
        }
        float3 lit=aerial(base*light/pi,-V,distanceToEye,f);
        return outputColor(half4(half3(lit),half(coverage)),in.clip.xy/f.sizes.xy,
                           writesMotion?in.opened:float4(0),f);
    } else if(!vehicleSurface && mat==Water) {
        seawater(in.p,f.eyeTime.w,distanceToEye,noise,n,base,rough);
    }
    if(vehicleSurface && (in.tag>>16)!=Helmet && f.patina.z>.0001f && (mat==Paint || mat==Carbon || mat==Rim || mat==Matte)) {
        float dirt=roadGrime(bodyCoordinates(in.p,f),f.patina.z);
        base=mix(base,float3(.144f,.089f,.046f)*(1.f-.43f*f.conditions.x),dirt);
        rough=mix(rough,.83f-.28f*f.conditions.x,dirt);
        metal*=1.f-dirt;
    }
    if(vehicleSurface && (in.tag>>16)!=Helmet && any(f.panels>0.f)) {
        float3 carPoint=bodyCoordinates(in.p,f);
        float stress=panelStress(carPoint,f.panels);
        // The surrounding fascia can scrape away. The recessed exhaust
        // wall moves with the impact but is shielded from paint transfer.
        bool bore=(in.tag>>16)==Body && in.uv.x<float(Tailpipe) && (mat==Rim || mat==Matte);
        if(stress>.005f && !bore && !fabric(mat) && mat!=Seat && mat!=Cockpit && mat!=Rotor && mat!=Brake && mat!=Mirror)
            collisionFinish(in.p,carPoint,stress,mat,noise,n,base,rough,metal);
    }
    float film=0.f;
    if(!vehicleSurface && f.conditions.x>0.f) {
        if(mat==Road || mat==Stripe || mat==Kerb || mat==Runoff) {
            float swept=mat==Road && f.waterLine.y>0.f?sweptWater(uv,f.waterLine,waterLine):0.f;
            film=waterFilm(in.p,uv,normalSurface,distanceToEye,f.eyeTime.w,f.conditions.x,swept,noise,n,base,rough);
        } else if(mat==Concrete || mat==Gravel || mat==Grass || mat==WallPaint || mat==Barrier) {
            base*=1-.28f*f.conditions.x;
            rough*=1-.31f*f.conditions.x;
        }
    }
    if (!vehicleSurface && (mat==Road || mat==Stripe || mat==Kerb || mat==Gravel || mat==Runoff)) {
        float2 offset=in.p.xz-f.vehicle.xz;
        float2 local=float2(dot(offset,float2(-f.forward.z,f.forward.x)),dot(offset,f.forward.xz));
        occlusion*=carContact(local,f.groundContact[0]);
        float3 light=0.f;
        if(film>0.f) light=lampSpill(local,in.p.y,f.lamps[0],false);
        if(f.race.w>0) {
            for(uint i=0;i<RivalCapacity;++i) {
                float4 car=f.traffic[i];
                float2 delta=in.p.xz-car.xy;
                if(dot(car.zw,car.zw)>.1f && dot(delta,delta)<(film>0.f?225.f:15.f)) {
                    float2 pos=float2(dot(delta,float2(-car.w,car.z)),dot(delta,car.zw));
                    occlusion*=carContact(pos,f.groundContact[i+1]);
                    if(film>0.f) light+=lampSpill(pos,in.p.y,f.lamps[i+1],false);
                }
            }
        }
        emission+=light*base*f.conditions.x/pi;
    }
    float3 H=normalize(L+V);
    float nl=saturate(dot(n,L)),nv=max(.022f,dot(n,V)),nh=saturate(dot(n,H)),vh=saturate(dot(V,H));
    float3 f0=mix(float3(.04f),base,metal);
    if(!vehicleSurface && (mat==Water || film>0)) f0=float3(.0204f);
    float3 F=fresnel(f0,vh);
    float3 diffuse=base*(1.f-metal)/pi;
    float shadow=sunlight(in.p,normalSurface,f,depth,staticShadow,carShadow)*projectedSun(in.p,f,cloudMask);
    float3 sun=f.direct.rgb*nl*shadow;
    // Broaden the specular lobe if many normal directions share one pixel.
    float3 ddxN=dfdx(n),ddyN=dfdy(n);
    float variance=min(.13f,.16f*(dot(ddxN,ddxN)+dot(ddyN,ddyN)));
    float3 brdf=(1-F)*diffuse+ggx(nh,nl,nv,rough,variance)*F;
    if(!vehicleSurface && mat==Rock && uv.x>3.9f && f.sun.w==0.f)
        brdf=mix(diffuse,brdf,.11f);
    float3 ambient=mix(float3(.077f,.065f,.056f)*(1.f-.904f*f.climate.z),f.sky.rgb,.5f+.5f*n.y);
    // The world uses a hemisphere plus a baked, cosine-weighted bounce.
    // The car uses local irradiance and integrated directional GGX albedo.
    bool reflective=vehicleSurface?
        (mat==Paint || mat==HelmetShell || mat==Visor || mat==Glass || mat==Mirror || mat==Polished || mat==Rim || mat==Carbon || mat==Rotor || mat==Anodized || isLamp(mat)):
        (mat==BuildingGlass || mat==Water || film>0.f);
    float3 indirect,environmentFactor;
    if(vehicleSurface) {
        ambient=max(float3(0),probeLight(bounced,float4(n,0)).rgb);
        if(cabinSurface && (fabric(mat) || mat==Cockpit || mat==Seat || mat==Carbon || mat==Anodized)) {
            ambient=.65f*ambient+float3(in.openings);
        }
        float filtered=sqrt(sqrt(min(1.f,rough*rough*rough*rough+variance)));
        float2 ab=float2(response.sample(clampTex,float2(nv,filtered),level(0)).rg);
        environmentFactor=f0*ab.x+ab.y;
        // The lookup measures single scattering. Return the remaining
        // microfacet bounces as broad, Fresnel-tinted light. White metal
        // conserves energy in a uniform environment even at high roughness.
        float missing=saturate(1.f-ab.x-ab.y);
        float3 meanF=mix(saturate(f0),float3(1.f),1.f/21.f);
        float3 multiple=environmentFactor*meanF*missing/max(.001f,1.f-meanF*missing);
        indirect=ambient*(diffuse*saturate(1.f-environmentFactor-multiple)+multiple/pi);
        // Wide lobes use hemispherical radiance instead of a sharp reflection.
        if(!reflective) indirect+=ambient*environmentFactor/pi;
    } else {
        float3 spec=fresnel(f0,nv);
        indirect=ambient*diffuse+spec*ambient*(.14f*(1-rough));
        environmentFactor=spec*(1.f-rough*.73f);
    }
    if(reflective) {
        float3 R=reflect(-V,n);
        float3 span=fwidth(R);
        float footprint=max(1.f,.49f*float(probe.get_width())*length(span));
        float lod=log2(footprint);
        float finish=max(lod,log2(1.f+137.f*rough*rough));
        if(vehicleSurface && !cabinSurface)
            R=parallaxRay(R,in.p,f,probe,lod);
        float3 env=reflected(R,f,sky,probe,mountains,mat==BuildingGlass || mat==Water,finish);
        if(cabinSurface && (mat==Rim || mat==Carbon || mat==Polished || mat==Anodized)) {
            // Test the reflected ray in chassis space so only directions
            // through glazing see the full brightness of the environment.
            float3x3 body=float3x3(f.model[Body][0].xyz,f.model[Body][1].xyz,f.model[Body][2].xyz);
            half3 p=half3((in.p-f.model[Body][3].xyz)*body);
            half3 r=half3(R*body);
            half lift=uint(f.conditions.w)==0?.047h:0.h;
            half blur=half(.028f+.91f*rough*rough);
            half front=portal(p,r,half3(0,1.023h+lift,-.607h),half3(0,.86h,-.51h),
                              half3(1,0,0),half2(.65h,.452h),blur);
            half side=r.x<0?-1.h:1.h;
            half door=portal(p,r,half3(side*.707h,.955h+lift,-.095h),half3(.919h*side,.395h,0),
                             half3(0,0,1),half2(.677h,.214h),blur);
            float3 trim=ambient*float3(.086f,.079f,.073f)+.0038f;
            float3 outside=.93f*env+.069f*f.sky.rgb;
            env=mix(trim,outside,float(max(front,door)));
        }
        if(!vehicleSurface && mat==Water) env*=float3(.43f,.62f,.71f);
        if(!vehicleSurface && film>0) {
            if(f.roadPlane.w>0 && distanceToEye<112.f)
                env=wetImage(wetCars,in.clip.xy/f.sizes.xy,n,normalSurface,rough,distanceToEye,env);
            float reflectance=fresnel(float3(.0204f),nv).x;
            environmentFactor=float3(film*reflectance*(1-rough*.59f));
            indirect*=1.f-environmentFactor;
        }
        indirect+=environmentFactor*env;
        if(vehicleSurface && mat==Paint) {
            float coat=fresnel(float3(.047f),vh).x;
            float coating=topcoatWidth(f);
            float coatRough=sqrt(sqrt(coating*coating*coating*coating+variance));
            float2 coatAB=float2(response.sample(clampTex,float2(nv,coatRough),level(0)).rg);
            float envCoat=.047f*coatAB.x+coatAB.y;
            float attenuation=(1.f-envCoat)*(1.f-fresnel(float3(.047f),nl).x);
            brdf=brdf*attenuation+ggx(nh,nl,nv,coating,variance)*coat;
            float level=max(lod,coating>.15f?log2(1.f+137.f*coating*coating):.48f);
            float3 clear=reflected(R,f,sky,probe,mountains,false,level);
            indirect=mix(indirect*(1.f-.047f),clear,envCoat);
        }
    }
    occlusion*=1.f-.87f*float(in.albedo.a);
    float3 color=brdf*sun+indirect*occlusion+emission;
    if(!vehicleSurface) {
        float3 bounce=f.sky.rgb*.72f+f.direct.rgb*(.29f*saturate(L.y));
        color+=diffuse*float3(in.openings)*bounce;
    }
    float flood=floodPower(f);
    if(flood>.001f && distanceToEye<275.f && !cabinSurface) {
        float falloff=1.f-smoothstep(174.f,275.f,distanceToEye);
        color+=trackLighting(in.p,n,V,nv,rough,variance,diffuse,f0,lights)*(flood*falloff*occlusion);
    }
    if(f.climate.z>.001f && distanceToEye<142.f && !cabinSurface) {
        float3 headlight=roadNight(in.p,n,f);
        // Multiple beams can hit a white car at close range. Compress
        // the highlights before the output transform clips its paint.
        headlight*=vehicleSurface?.186f:.68f;
        headlight/=1.f+headlight*(vehicleSurface?4.29f:.73f);
        float3 response=vehicleSurface?base*(1.f-.68f*metal)+.0023f:base+.006f;
        color+=headlight*f.climate.z*response*(occlusion/pi);
    }
    if(vehicleSurface && mat==Mirror && any(f.panels.zw>.2f)) {
        float crack=mirrorCrack(mirrorPolar(in.uv),bodyCoordinates(in.p,f).x,f);
        color=mix(color,.41f*f.sky.rgb,crack);
    }
    if(vehicleSurface && (mat==Paint || mat==Carbon) && any(f.tyres>.18f)) {
        float deposit=tyreDeposit(bodyCoordinates(in.p,f),f);
        color=mix(color,wornRubber*(sun+ambient*occlusion)/pi,deposit);
    }
    if(vehicleSurface && sheen>0.f) {
        float grazing=powr(1.f-saturate(nv),2.48f);
        if(mat==Braid || mat==Suede) {
            // Backlit fibres retain a broad highlight away from the mirror
            // direction. Keep it in linear light and mask it with the sun.
            float fiber=.5f*(1.f-nh*nh)/max(.086f,nl+nv-nl*nv);
            color+=sheen*(.12f+sqrt(base)*.55f)*occlusion*((.033f+grazing)*ambient+fiber*sun);
        } else {
            color+=sheen*(.052f+grazing)*(.18f+base*.47f)*occlusion*(ambient+.46f*sun);
        }
    }
    if(!vehicleSurface && mat==Road && f.route.y>0) color=advisory(color,in.uv,f,lcd);
    if(cabinSurface && mat==Cockpit) color+=base*.32f;
    if(writesMotion && vehicleSurface) {
        uint part=in.tag>>16;
        if(part>=FrontLeft && part<=RearRight) coverage=f.tireSet.w+float(part-FrontLeft);
    }
    return outputColor(half4(half3(aerial(color,-V,distanceToEye,f)),half(coverage)),
                       in.clip.xy/f.sizes.xy,writesMotion?in.opened:float4(0),f);
}

// Work in linear radiance, before motion resolve and the display transfer.
// Four bilinear taps cover a 4x4 source patch. A soft knee and a bounded
// shoulder reduce flickering from very small highlights.
half3 highlightTap(half3 c) {
    half peak=max(max(c.r,c.g),c.b);
    half gain=smoothstep(.30h,.74h,peak)*max(.0h,peak-.24h)/max(.0001h,peak);
    return c*(gain/(1.h+.095h*peak));
}
kernel void highlights(uint2 id [[thread_position_in_grid]],
                       texture2d<half> hdr [[texture(0)]],
                       texture2d<half,access::write> out [[texture(1)]]) {
    float2 uv=(float2(id)+.5f)/float2(out.get_width(),out.get_height());
    float2 pixel=1.f/float2(hdr.get_width(),hdr.get_height());
    half3 sum=0;
    for(int j=-1;j<=1;j+=2) for(int i=-1;i<=1;i+=2)
        sum+=highlightTap(hdr.sample(clampTex,uv+pixel*float2(i,j),level(0)).rgb);
    out.write(half4(sum*.25h,1),id);
}
half4 lensScatter(texture2d<half> image,uint2 id,float2 axis) {
    float2 size=float2(image.get_width(),image.get_height());
    float2 uv=(float2(id)+.5f)/size;
    float2 tap=axis*clamp(size.y/286.f,.68f,2.47f)/size;
    half3 sum=image.sample(clampTex,uv,level(0)).rgb*.212h;
    constexpr half weights[4]={.257h,.098h,.029h,.010h};
    constexpr float offset[4]={1.36f,3.31f,5.47f,8.18f};
    for(int i=0;i<4;++i) {
        float2 p=tap*offset[i];
        sum+=weights[i]*(image.sample(clampTex,uv+p,level(0)).rgb+
                         image.sample(clampTex,uv-p,level(0)).rgb);
    }
    return half4(sum,1);
}
kernel void bloomX(uint2 id [[thread_position_in_grid]],texture2d<half> image [[texture(0)]],
                   texture2d<half,access::write> out [[texture(1)]]) {
    out.write(lensScatter(image,id,float2(1,0)),id);
}
kernel void bloomY(uint2 id [[thread_position_in_grid]],texture2d<half> image [[texture(0)]],
                   texture2d<half,access::write> out [[texture(1)]]) {
    out.write(lensScatter(image,id,float2(0,1)),id);
}

float luminance(float3 rgb) { return dot(rgb,float3(.2126f,.7152f,.0722f)); }
float3 mapColor(float3 hdr) {
    float3 x=max(hdr*3.24f,0.f);
    // Open the toe of the response for dark cockpit trim. A reciprocal
    // falloff keeps midtones and bright clouds on the original shoulder.
    float3 fade=1.f/(1.f+21.f*x);
    float3 toe=.03f+.115f*fade*fade;
    // Match the existing response through x=.73, including its slope.
    // Equal leading coefficients give a smooth limit of one at solar
    // intensities. A hard clip flattens the entire front of a silver car.
    float3 high=max(x-.73f,0.f);
    float3 mapped=(x*(2.51f*x+toe))/(x*(2.43f*x+.59f)+.14f+(.08f*high)*high);
    return select(12.92f*mapped,1.055f*powr(mapped,1.f/2.4f)-.055f,mapped>.0031308f);
}
#include "Contact.h"
#include "Aperture.h"
#include "Shutter.h"
fragment half4 resolveFragment(FullScreen in [[stage_in]],constant FrameData& frame [[buffer(1)]],
                               constant WheelExposure& arcs [[buffer(2), function_constant(writesMotion)]],
                               texture2d<half> image [[texture(0)]],
                               texture2d<half> bloom [[texture(2)]],
                               depth2d<float> contactZ [[texture(3)]],
                               texture2d<half> velocity [[texture(1), function_constant(writesMotion)]]) {
    float2 uv=in.uv;
    float2 step=1.f/float2(image.get_width(),image.get_height());
    half4 centerTap=image.sample(clampTex,uv);
    half4 leftTap=image.sample(clampTex,uv-float2(step.x,0));
    half4 rightTap=image.sample(clampTex,uv+float2(step.x,0));
    half4 upperTap=image.sample(clampTex,uv-float2(0,step.y));
    half4 lowerTap=image.sample(clampTex,uv+float2(0,step.y));
    float3 c=float3(centerTap.rgb),l=float3(leftTap.rgb),r=float3(rightTap.rgb);
    float3 a=float3(upperTap.rgb),b=float3(lowerTap.rgb);
    float gx=abs(luminance(l-r)),gy=abs(luminance(a-b));
    float w=smoothstep(.12f,.75f,(gx+gy)/max(.04f,luminance(c)));
    c=mix(c,(a+b+l+r)*.25f,w*.26f);
    float ao=frame.contactLens.w>0 && frame.focusLens.z>=0 ? nearbyShade(contactZ,uv,step,frame.contactLens):1.f;
    float coc=0.f;
    if(frame.focusLens.z>0 && centerTap.a<1.5h) {
        constexpr sampler point(coord::normalized,filter::nearest,address::clamp_to_edge);
        coc=defocus(contactZ.sample(point,uv,level(0)),frame.contactLens,frame.focusLens);
    }
    float2 shutter=0;
    if(writesMotion) {
        float2 motion=float2(velocity.sample(clampTex,uv).xy)*motionRange;
        float magnitude=length(motion);
        ao=mix(ao,1.f,.77f*smoothstep(1.5f,14.f,magnitude));
        float instability=max(length(dfdx(motion)),length(dfdy(motion)))/max(1.f,magnitude);
        if(abs(coc)>1.48f) {
            shutter=motion*(1.f-smoothstep(.12f,.41f,instability));
        } else if(centerTap.a>1.5h) {
            c=spinExposure(image,c,uv,frame.sizes.xy,float(centerTap.a),arcs);
        } else if(magnitude>1.15f) {
            float2 span=motion/frame.sizes.zw*min(1.f,26.f/magnitude);
            float3 sum=c;
            float weight=1;
            for(int k=-3;k<=3;++k) {
                if(!k) continue;
                float2 p=uv+span*(k/7.f);
                float2 other=float2(velocity.sample(clampTex,p).xy)*motionRange;
                // Reject surfaces that do not share this pixel's movement.
                float reliability=1.f-smoothstep(.065f,.24f,length(other-motion)/magnitude);
                sum+=float3(image.sample(clampTex,p).rgb)*reliability;
                weight+=reliability;
            }
            c=mix(c,sum/weight,smoothstep(1.15f,2.45f,magnitude)*(1-smoothstep(.12f,.41f,instability)));
        }
    }
    if(abs(coc)>.62f) {
        c=apertureSample(image,contactZ,frame,uv,step,c,coc,shutter);
        ao=mix(ao,1.f,smoothstep(.62f,4.f,abs(coc)));
    }
    c*=ao;
    if(frame.inCabin && centerTap.a<-.01h) c*=float3(.948f,.967f,.964f);
    if(frame.inCabin && frame.conditions.x>0 && centerTap.a<half(-glassTag-.002f)) {
        half4 field=min(half4(leftTap.a,rightTap.a,upperTap.a,lowerTap.a)+half(glassTag),0.h);
        float2 slope=float2(field.x-field.y,field.z-field.w);
        float2 refracted=uv+slope*float2(.006f,.011f);
        float3 through=float3(image.sample(clampTex,refracted,level(0)).rgb);
        float intensity=length(slope);
        float glint=powr(saturate(dot(slope,float2(-.42f,.91f))*1.23f),3.f);
        float3 lens=through*(.95f-.48f*intensity)+(.009f+.41f*glint)*frame.sky.rgb;
        float attenuation=saturate((-float(centerTap.a)-glassTag)*3.6f);
        c=mix(c,lens,.84f*attenuation);
    }
    float2 center=uv-.5f;
    if(frame.direct.w>0) c+=frame.direct.w*float3(bloom.sample(clampTex,uv).rgb);
    c*=1-.51f*dot(center,center);
    return half4(half3(mapColor(c*frame.photometry.x*frame.photometry.yzw)),1);
}
fragment half4 presentFragment(FullScreen in [[stage_in]],texture2d<half,access::read> image [[texture(0)]]) {
    return half4(image.read(uint2(in.clip.xy)).rgb,1);
}
struct UIOut {
    float4 clip [[position]];
    float2 uv;
    half4 color;
};
vertex UIOut overlayVertex(uint id [[vertex_id]],device const OverlayVertex* v [[buffer(0)]],
                            constant FrameData& f [[buffer(1)]]) {
    OverlayVertex item=v[id];
    float2 p=item.position/f.sizes.zw*float2(2,-2)+float2(-1,1);
    return {float4(p,0,1),item.uv,half4(item.color)};
}
fragment half4 overlayFragment(UIOut in [[stage_in]],constant FrameData& f [[buffer(1)]],
                               texture2d<half> atlas [[texture(0)]],
                               texture2d<half> inset [[texture(1)]],
                               texture2d<half> rear [[texture(12)]]) {
    half4 c=in.color;
    if(in.uv.x<=float(OverlayStroke)) {
        float radius=float(OverlayStroke)-in.uv.x;
        float coverage=min(2.f*radius,radius+.5f-abs(in.uv.y));
        c.a*=half(saturate(coverage));
    } else if(in.uv.x<float(OverlayDisc)+2.5f) {
        float2 p=in.uv-float2(OverlayDisc,0);
        float pixel=max(abs(dfdx(p.x)),.00001f);
        c.a*=half(saturate(.5f+(1.f-length(p))/pixel));
    } else if(in.uv.x>=0) c.a*=atlas.sample(clampTex,in.uv).r;
    else if(in.uv.x< -4.5f) {
        c.rgb=half3(mapColor(f.photometry.x*f.photometry.yzw*float3(inset.sample(clampTex,in.uv+float2(6,0)).rgb)));
    } else if(in.uv.x< -2.f) {
        float3 hdr=float3(rear.sample(clampTex,in.uv+float2(4,0)).rgb);
        c.rgb=half3(mapColor(hdr*f.photometry.x*f.photometry.yzw*float3(.78f,.85f,.91f)));
    }
    return c;
}

#include "Studio.h"
#include "Podium.h"
