#include <metal_stdlib>
#include "render/Irradiance.h"
using namespace metal;

constant float pi = M_PI_F;
constant float tau = 2.f*M_PI_F;
constant bool writesMotion [[function_constant(0)]];
constant bool usesCoverage [[function_constant(1)]];
constant bool vehicleSurface [[function_constant(2)]];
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
};
float3 vertexPoint(Vertex v, constant FrameData& frame) {
    float3 p=v.position;
    if(v.tag==Flag) {
        float wave=7.8f*v.uv.x+v.uv.y+p.z*.37f-4.2f*frame.eyeTime.w;
        p.z+=v.uv.x*(.27f*sin(wave)+.066f*sin(wave*2.17f));
        p.y+=.083f*v.uv.x*cos(wave*.83f);
    }
    if(v.tag==Bough) {
        float bend=1.f-fract(3.f*v.uv.y);
        p.xz+=float2(.052f,.028f)*bend*bend*sin(p.z*.68f+p.x*.42f+frame.eyeTime.w*2.1f);
    }
    return p;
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
kernel void visibility(uint group [[threadgroup_position_in_grid]],
                       uint threadID [[thread_index_in_threadgroup]],
                       uint groupSize [[threads_per_threadgroup]],
                       uint simdID [[simdgroup_index_in_threadgroup]],
                       uint subgroups [[simdgroups_per_threadgroup]],
                       device const Batch* batches [[buffer(0)]],
                       constant FrameData& frame [[buffer(1)]],
                       device DrawGroup* draws [[buffer(2)]],
                       device CopyRun* runs [[buffer(3)]],
                       constant CoverageLayout& layout [[buffer(4)]]) {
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
        for(int i=0;i<6;++i) visible=visible && dot(frame.planes[i],float4(b.sphere.xyz,1))>=-b.sphere.w;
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
    uint material [[flat]];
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
vertex Raster meshVertex(uint id [[vertex_id]],device const Vertex* vertices [[buffer(0)]],
                         constant FrameData& frame [[buffer(1)]]) {
    Vertex v=vertices[id];
    uint node=v.tag>>16;
    float4 local=float4(vertexPoint(v,frame),1);
    float4 p=frame.model[node]*local;
    float3 n=(frame.model[node]*float4(v.normal,0)).xyz;
    half ao=half(v.rgb>>24)*(1.h/255.h);
    // Keep finish details in rest coordinates even on turning wheels and steering.
    float2 finish=local.xz+local.y*float2(.59f,.91f);
    if((v.tag&65535)==Grille) finish=abs(v.normal.x)>.7f?local.zy:local.xy;
    if((v.tag&65535)==Deck) finish=local.xz;
    if(v.tag==LetteredBarrier) {
        float station=abs(v.uv.x)*(float(WallSteps)/float(WallLength));
        float j=station-round(station/float(WallPeriod))*float(WallPeriod);
        finish=float2(.001f+(v.uv.x>0?3.f-j:j)*.166f,
                      .499f-(v.uv.y-.54f)*((1.f/6.f-.002f)/.48f));
    }
    float3 albedo=v.tag==Road ? float3((v.rgb>>16)&255,(v.rgb>>8)&255,v.rgb&255)/255.f:unpackColor(v.rgb);
    if(frame.livery.w>0.f && ((v.tag&65535)==Paint || (v.tag&65535)==Deck)) {
        albedo=frame.livery.xyz;
        finish=local.xz;
    }
    Raster result={frame.vp*p,p.xyz,n,v.uv,finish,half4(half3(albedo),ao),v.tag&65535};
    if(node==Helmet && frame.inCabin) result.clip=float4(0,0,-1,1);
    if(writesMotion) result.opened=frame.shutterOpen[node]*local;
    return result;
}

// One mesh per level of detail and one read-only seat record per spectator.
// A seated pose faces local +Z. Articulate the head and forearm independently
// of the rest of the body. The far mesh omits arms and the cap bill.
vertex Raster spectatorVertex(uint id [[vertex_id]],uint index [[instance_id]],
                              device const Vertex* vertices [[buffer(0)]],
                              constant FrameData& frame [[buffer(1)]],
                              device const Spectator* seats [[buffer(3)]]) {
    Vertex v=vertices[id];
    Spectator fan=seats[index];
    float3 local=v.position,n=v.normal;
    float phase=fan.facing.z,time=frame.eyeTime.w;
    float amount=abs(fan.facing.w);
    if(v.uv.y>.5f) {
        if(v.uv.y>1.5f && fan.facing.w<0) local.z-=.122f;
        float nod=sin(phase+time*(1.3f+amount))*.045f;
        local.z+=nod;
        local.x+=.021f*cos(phase+time*1.6f);
    }
    if(v.uv.x>0.f) {
        // Bend the elbow to bring the hands towards the chest. The
        // shoulders stay fixed to the torso and the arm lengths stay fixed.
        float angle=amount*(1.08f+.45f*sin(time*6.f+phase));
        float2x2 turn=float2x2(float2(cos(angle),-sin(angle)),float2(sin(angle),cos(angle)));
        float2 elbow=float2(.205f,.129f);
        local.yz=elbow+turn*(local.yz-elbow);
        n.yz=turn*n.yz;
    }
    float3 forward=float3(fan.facing.x,0,fan.facing.y);
    float3x3 basis=float3x3(float3(forward.z,0,-forward.x),float3(0,1,0),forward);
    float4 world=float4(fan.seat.xyz+basis*(local*fan.seat.w),1.f);
    float3 albedo=unpackColor(fan.palette[v.rgb]);
    float shade=.72f-.52f*saturate(1.53f*local.y);
    Raster result={frame.vp*world,world.xyz,basis*n,float2(0),float2(0),half4(half3(albedo),half(shade)),Matte};
    if(writesMotion) result.opened=frame.shutterOpen[Static]*world;
    return result;
}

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
    float4 p=transform*float4(float3(v.position),1);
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
struct WakeRaster {
    float4 position [[position]];
    float2 uv;
    float4 params [[flat]]; // opacity, noise offset, loose surface, age
    uint airborne [[flat]];
};
// Each pair of physical contact samples emits a short ribbon on the surface
// and a soft particle. Motion is analytic in seconds, including after seeking.
vertex WakeRaster wakeVertex(uint id [[vertex_id]],uint instance [[instance_id]],
                             device const Segment* wakes [[buffer(0)]],
                             constant FrameData& f [[buffer(1)]]) {
    const float2 corners[]={float2(-1,-1),float2(1,-1),float2(-1,1),
                            float2(-1,1),float2(1,-1),float2(1,1)};
    auto s=wakes[instance];
    float2 xy=corners[id%6];
    float age=s.stamp.x,seed=s.stamp.y;
    bool dust=s.b.w<0;
    float intensity=abs(s.b.w+s.a.w)*.5f;
    float3 center=.5f*(s.a.xyz+s.b.xyz);
    float3 path=s.b.xyz-s.a.xyz;
    float3 lateral=float3(-path.z,0,path.x)*rsqrt(max(1e-6f,dot(path.xz,path.xz)));
    float opacity;
    float3 point;
    if(id<6) {
        point=center+.526f*xy.y*path+.5f*s.stamp.z*lateral*xy.x;
        opacity=(dust?0.f:.46f)*intensity*(1-smoothstep(1.19f,1.96f,age));
    } else {
        float3 toward=f.eyeTime.xyz-center;
        float3 right=normalize(float3(toward.z,.0001f,-toward.x));
        float3 up=cross(normalize(toward),right);
        float radius=.18f+.38f*intensity+age*(dust?1.23f:.85f);
        float3 wind=float3(.53f+.26f*sin(seed*3.4f),dust?.7f:1.06f,.17f+.23f*cos(seed));
        center+=wind*age+float3(0,.5f*radius,0);
        center+=path*min(2.9f,age*7.71f);
        center+=lateral*(.12f+age*.48f)*sin(seed*6.54f);
        point=center+radius*(xy.x*right*1.26f+xy.y*up);
        opacity=(dust?.26f:.183f)*intensity*(1-smoothstep(.08f,dust?1.76f:1.34f,age));
        // Deposit a finite optical mass per metre. At low speed a particle
        // overlaps many neighbours, while its projected area grows as r².
        float spread=min(1.f,s.stamp.w*.024f/max(.16f,radius*radius));
        opacity*=spread*smoothstep(1.12f,3.61f,length(toward));
    }
    float4 clip=opacity>.001f?f.vp*float4(point,1):float4(0,0,-1,1);
    return {clip,xy,float4(opacity,seed,dust?1.f:0.f,age),id/6};
}
fragment half4 wakeFragment(WakeRaster in [[stage_in]],texture2d<half> noise [[texture(1)]]) {
    float alpha=in.params.x;
    if(!in.airborne) {
        float tread=.79f+.18f*cos(in.uv.x*17.f);
        alpha*=tread*(1-smoothstep(.67f,1.f,abs(in.uv.x)));
        return half4(.004h,.0045h,.005h,half(alpha));
    }
    float2 uv=in.uv*.137f+float2(in.params.y,in.params.w*.028f);
    float2 clouds=float2(noise.sample(wrapTex,uv).gb);
    float d=dot(in.uv,in.uv)+.53f*(clouds.r-.5f);
    alpha*=(1-smoothstep(.012f,.94f,d))*saturate(1.47f*clouds.r+.19f*clouds.g);
    float3 tint=mix(float3(.224f,.258f,.289f),float3(.161f,.107f,.058f),in.params.z);
    return half4(half3(tint*(.78f+.39f*clouds.r)),half(alpha));
}

float3 dome(float3 dir,constant FrameData& f,texture2d<half> sky) {
    float2 uv=float2(atan2(dir.z,dir.x)/tau+.5f+f.sky.w,acos(saturate(dir.y))*2.f/pi);
    float3 skyColor=float3(sky.sample(skySampler,uv,level(0)).rgb);
    return mix(f.sky.rgb*float3(.18f,.176f,.159f),skyColor,smoothstep(-.11f,.006f,dir.y));
}
float3 skyRadiance(float3 dir,constant FrameData& f,texture2d<half> sky) {
    float3 skyColor=dome(dir,f,sky);
    float sunDot=saturate(dot(dir,f.sun.xyz));
    {
        // Treat the sun as a finite disk subtending about 6.8e-5 steradians.
        float radial=length(dir-f.sun.xyz);
        float pixel=max(fwidth(radial)*.5f,.00001f);
        float core=1-smoothstep(.00465f-pixel,.00465f+pixel,radial);
        float glow=pow(sunDot,650.f)*.19f+pow(sunDot,9600.f)*.37f;
        skyColor+=f.direct.xyz*(glow+core/6.80e-5f)*smoothstep(-.11f,.006f,dir.y);
    }
    return skyColor;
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
bool leafMask(float2 uv,texture2d<half> trees) {
    return trees.sample(branches,uv).a>.30h;
}
struct LightRaster {
    float4 clip [[position]];
    float2 uv;
    uint mat [[flat]];
};
vertex LightRaster shadowVertex(uint id [[vertex_id]],device const Vertex* vertices [[buffer(0)]],
                                 constant FrameData& f [[buffer(1)]]) {
    Vertex v=vertices[id];
    float4 pos=f.model[v.tag>>16]*float4(vertexPoint(v,f),1);
    return {f.lightVP*pos,v.uv,v.tag&65535};
}
fragment void shadowFragment(LightRaster in [[stage_in]],texture2d<half> trees [[texture(11)]]) {
    if(in.mat==Wire || in.mat==Glass || ((in.mat==Leaves || in.mat==Bough) && !leafMask(in.uv,trees))) discard_fragment();
}

struct CubeVertex {
    float4 clip [[position]];
    uint face [[render_target_array_index]];
    half3 radiance;
    uint mat [[flat]];
    float2 uv;
};
vertex CubeVertex probeVertex(uint id [[vertex_id]], uint face [[instance_id]],
                               device const Vertex* vertices [[buffer(0)]],
                               constant FrameData& f [[buffer(1)]]) {
    Vertex v=vertices[id];
    uint node=v.tag>>16,mat=v.tag&65535u;
    float3 d=vertexPoint(v,f);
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
    if(node!=Static && (mat==Paint || mat==Deck)) surface=f.livery.rgb;
    float3 irradiance=f.sky.rgb*(1.f-.78f*float(v.rgb>>24)/255.f)+f.direct.rgb*saturate(dot(n,f.sun.xyz));
    float3 color=surface*irradiance/pi;
    if(mat==BuildingGlass) color+=.09f;
    if(node!=Static) {
        if(mat==RearLight || mat==StopLight)
            color+=float3(1.f,.013f,.001f)*((mat==RearLight?.31f:0.f)+(f.brake>.08f?1.7f:0.f));
        if(mat==HeadLight) color+=float3(.72f,.83f,.97f);
    }
    if(f.probe.w==0) {
        float haze=exp(-length(d)*mix(.00053f,.000224f,f.sun.w));
        color=mix(f.sky.rgb*float3(.47f,.61f,.73f),color,haze);
        return {float4(p.xy,p.z*1.0006f-8.f,p.z),face,half3(color),mat,v.uv};
    }
    return {float4(p.xy,p.z*1.0005f-.05f,p.z),face,half3(color),mat,v.uv};
}
fragment half4 probeFragment(CubeVertex in [[stage_in]],texture2d<half> trees [[texture(11)]]) {
    if(in.mat==Wire || ((in.mat==Leaves || in.mat==Bough) && !leafMask(in.uv,trees))) discard_fragment();
    return half4(in.radiance,1);
}

float distantLight(float3 pos,float3 n,constant FrameData& f,depth2d<float> atlas) {
    float4 q=f.staticLightVP*float4(pos+n*.12f,1);
    float edge=max(abs(q.x),abs(q.y));
    if(edge>=1.f) return 1.f;
    float2 uv=q.xy*float2(.5f,-.5f)+.5f;
    float shade=atlas.sample_compare(shadowSampler,uv,q.z-.000047f);
    return mix(shade,1.f,smoothstep(.91f,1.f,edge));
}
float sunlight(float3 pos,float3 n,constant FrameData& f,depth2d<float> depth,depth2d<float> atlas) {
    float4 q=f.lightVP*float4(pos+n*.014f,1);
    float2 uv=q.xy*float2(.5f,-.5f)+.5f;
    float edge=max(abs(q.x),abs(q.y));
    float coarse=edge>.835f?distantLight(pos,n,f,atlas):1.f;
    if(edge>=1.f || q.z<=0.f || q.z>=1.f) return coarse;
    float size=float(depth.get_width());
    float texel=1.f/size;
    // Evaluate depth on the same tangent plane at each tap. At grazing
    // incidence reusing the centre depth prints the shadow texels on the road.
    // lightVP maps normal.xy to 1/radius; the texture's Y axis is reversed.
    float2 nLight=(f.lightVP*float4(n,0)).xy;
    float2 slope=nLight*float2(1,-1)*(2.f*float(SunRadius)*float(SunRadius)*texel/float(SunDepth))
                / max(.071f,dot(f.sun.xyz,n));
    // Three linear comparisons per axis give weights [1-t, 1, 1, t].
    // Pair neighbouring texels and ask the hardware to interpolate their
    // ratio. Four comparisons cover the original 4x4 footprint. Apply
    // receiver plane correction at each new weighted sample location.
    float2 t=fract(uv*size-.5f);
    float2 w0=2.f-t,w1=1.f+t;
    float2 lo=1.f/w0-1.f-t,hi=1.f+t/w1-t;
    float2 a=uv+lo*texel,b=uv+hi*texel;
    float2 nearZ=lo*slope,farZ=hi*slope;
    float z=q.z-.00010f;
    float upper=w0.x*depth.sample_compare(shadowSampler,a,z+nearZ.x+nearZ.y)
               +w1.x*depth.sample_compare(shadowSampler,float2(b.x,a.y),z+farZ.x+nearZ.y);
    float lower=w0.x*depth.sample_compare(shadowSampler,float2(a.x,b.y),z+nearZ.x+farZ.y)
               +w1.x*depth.sample_compare(shadowSampler,b,z+farZ.x+farZ.y);
    return mix((upper*w0.y+lower*w1.y)/9.f,coarse,smoothstep(.835f,.995f,edge));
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
    float falloff=exp(-max(dist-18.f,0.f)*mix(.00053f,.000224f,f.sun.w));
    float halo=pow(saturate(dot(ray,f.sun.xyz)),8.f);
    float3 haze=f.sky.rgb*float3(.47f,.61f,.73f)+halo*.088f*f.direct.rgb;
    return mix(haze,color,falloff);
}
// Analytic coverage for both directions of a diamond net. For footprints
// much larger than a period, converge to the mean wire fraction. Use alpha
// blending after the sky instead of quantising coverage to the MSAA count.
fragment half4 wireFragment(Raster in [[stage_in]],constant FrameData& f [[buffer(1)]],
                            depth2d<float> depth [[texture(2)]],
                            depth2d<float> atlas [[texture(14)]]) {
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
    float light=abs(dot(n,f.sun.xyz))*sunlight(in.p,n,f,depth,atlas);
    float3 color=float3(in.albedo.rgb)*(.55f*f.sky.rgb+light*f.direct.rgb)/pi;
    return half4(half3(aerial(color,delta/max(distance,.01f),distance,f)),half(coverage));
}
float3 reflected(float3 dir,constant FrameData& f,texture2d<half> sky,texturecube<half> probe,
                 texturecube<half> mountains,bool farOnly,float lod) {
    // The cube is centred on the player. Mask directions that would
    // project a competitor back onto its own glazing or paint.
    if(f.livery.w>0.f) {
        float3 local=f.vehicle.xyz-f.probe.xyz;
        float t=dot(dir,local);
        farOnly=farOnly || (t>0.f && length_squared(local)-t*t<8.41f);
    }
    half4 sample=farOnly?half4(0):probe.sample(cubeTex,dir,level(lod));
    half4 terrain=mountains.sample(cubeTex,dir,level(lod));
    float3 background=float3(terrain.rgb)+dome(dir,f,sky)*(1.f-float(terrain.a));
    return float3(sample.rgb)+background*(1.f-float(sample.a));
}
// Convolve the car's local radiance with a clamped cosine up to degree 2.
// The sun disk is intentionally absent: its direct contribution and shadow
// are accounted for by the BRDF. Only one threadgroup writes this buffer.
kernel void convolveProbe(uint lane [[thread_index_in_threadgroup]],
                          uint group [[simdgroup_index_in_threadgroup]],
                          uint groups [[simdgroups_per_threadgroup]],
                          constant FrameData& f [[buffer(1)]],
                          device Irradiance& result [[buffer(2)]],
                          texture2d<half> sky [[texture(0)]],
                          texturecube<half> probe [[texture(3)]],
                          texturecube<half> mountains [[texture(13)]]) {
    float4 terms[ProbeTerms]={};
    for(unsigned face=0;face<6;++face) {
        float4 d=probeRay(lane,face);
        float3 radiance=reflected(d.xyz,f,sky,probe,mountains,false,4.f);
        float4 incident=float4(radiance*d.w,0);
        for(unsigned k=0;k<ProbeTerms;++k) terms[k]+=incident*diffuseWeight(k,d);
        terms[0].w+=d.w;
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
}
// The glass is the last layer of the actual car. Glazing uses premultiplied
// radiance so the reflected sky is independent of the film's absorption.
fragment Shaded glassFragment(Raster in [[stage_in]],constant FrameData& f [[buffer(1)]],
                              texture2d<half> sky [[texture(0)]],depth2d<float> depth [[texture(2)]],
                              texturecube<half> probe [[texture(3)]],texturecube<half> mountains [[texture(13)]],
                              depth2d<float> staticShadow [[texture(14)]]) {
    float3 N=normalize(in.n),V=normalize(f.eyeTime.xyz-in.p);
    float cosine=dot(N,V);
    if(cosine<=0) discard_fragment();
    float3 R=reflect(-V,N);
    float lod=log2(max(1.26f,.5f*float(probe.get_width())*length(fwidth(R))));
    float3 env=reflected(R,f,sky,probe,mountains,false,lod);
    float3 H=normalize(V+f.sun.xyz);
    float nl=saturate(dot(N,f.sun.xyz)),nh=saturate(dot(N,H));
    float sun=sunlight(in.p,N,f,depth,staticShadow)*nl;
    float spec=ggx(nh,nl,max(cosine,.02f),.073f,.088f*length_squared(fwidth(N)));
    float reflectance=fresnel(float3(.058f),cosine).r;
    float3 reflection=env*reflectance+spec*f.direct.rgb*sun*fresnel(float3(.044f),dot(V,H));
    float2 uv=in.uv;
    bool side=uv.y>1.5f;
    if(side) uv.y-=2.f;
    bool rear=!side && uv.y>.639f;
    float x=abs(uv.x-.5f)*2.f;
    float edge=side?min(min(uv.y,1-uv.y),.852f-uv.x):1.f-x;
    if(rear) {
        edge=min(edge,min(uv.y-.662f,.959f-uv.y-.057f*x*x)*2.21f);
    } else if(!side) {
        edge=min(edge,min(uv.y-.034f,.342f-uv.y)*2.57f);
    }
    float frit=1-smoothstep(.029f,.042f,edge);
    float line=uv.y*43.f;
    float dw=max(.01f,fwidth(line));
    float filament=(1.f-smoothstep(.007f,.019f+.78f*dw,abs(fract(line)-.5f)))*min(1.f,.069f/dw);
    float heater=rear?filament*(1.f-frit):0.f;
    float transmittance=(side?.27f:(rear?.17f:.36f))*powr(cosine,.29f);
    float transmission=(1-frit)*(1-reflectance)*transmittance;
    float3 tint=float3(.002f,.0047f,.0061f)*(.61f+.39f*nl);
    float3 color=reflection*float3(.85f,.974f,1.f)+tint+heater*float3(.013f,.008f,.005f);
    return outputColor(half4(half3(color),half(1.f-transmission)),in.clip.xy/f.sizes.xy,
                       writesMotion?in.opened:float4(0),f);
}
// A physical, in-car instrument. The independent HUD is composited after upscaling.
constant uint segments[11]={63,6,91,79,102,109,125,7,127,111,80};
float digit(float2 q,uint value) {
    if (max(abs(q.x),abs(q.y))>1.10f || value>10) return 0;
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
float3 instrument(float2 uv,constant FrameData& f) {
    float3 color=float3(.001f,.0025f,.005f);
    float2 p=uv*float2(2.49f,1.f);
    if(uv.y>.73f && uv.y<.88f && uv.x>.052f && uv.x<.948f) {
        float x=(uv.x-.052f)/.896f;
        if(fract(x*28.f)>.16f) color+=(x>.82f?float3(2,.054f,.004f):float3(.045f,.62f,.66f))*
                                    (x<f.revFraction?1.f:.038f);
    }
    uint speed=uint(round(min(999.f,f.speedKmh)));
    float2 sz=float2(.118f,.198f);
    float digits=digit((p-float2(1.266f,.427f))/sz,speed%10);
    if(speed>=10) digits+=digit((p-float2(.996f,.427f))/sz,(speed/10)%10);
    if(speed>=100) digits+=digit((p-float2(.726f,.427f))/sz,speed/100);
    float gear=digit((p-float2(1.871f,.427f))/float2(.126f,.202f),f.gear<0 ? 10u:uint(f.gear));
    color+=float3(.72f,.86f,1.f)*digits+float3(1.35f,.185f,.029f)*gear;
    if(abs(uv.x-.621f)<.002f && abs(uv.y-.43f)<.187f) color+=.074f;
    return color;
}
float3 lapDisplay(float2 uv,constant FrameData& f,texture2d<half> face) {
    // Digits come from one immutable atlas. All times are integer ms rounded
    // once from the same state as the HUD. The line is visible in the cabin.
    float3 bright=float3(.49f,.71f,.91f),mint=float3(.018f,.58f,.433f);
    float3 black=float3(.0013f,.0032f,.0048f);
    uint phase=uint(f.comparison.w),lap=uint(f.timing.y);
    uint value=uint(f.timing.x);
    if(phase==0 && !f.race.w) value=uint(fmod(max(0.f,f.eyeTime.w),3600.f)*1000.f);
    float3 color=black;
    float2 p=uv;
    float2 dx=dfdx(uv),dy=dfdy(uv);
    uint glyph=16;
    float3 tint=bright;
    float2 spread=float2(1);
    if(uv.y<.258f) {
        bool left=uv.x<.5f;
        uint turn=uint(f.comparison.z);
        if(!left) {
            for(uint j=0;j<3;++j) {
                float2 q=abs(uv-float2(.717f+j*.102f,.139f));
                if(q.x<.043f && q.y<.041f) color+=phase==2 && j<turn?mint*.92f:bright*.022f;
            }
        }
        spread=float2(.082f,.213f);
        p=(uv-float2(left?.042f:.504f,.028f))/spread;
        int col=int(floor(p.x));
        if(left && col>=0 && col<3) glyph=col==0?14:(col==1?(lap/10)%10:lap%10);
        else if(!left && col>=0 && col<2 && phase==2) glyph=col?turn:15;
        tint=left?mint:bright;
        if(uv.y>.241f) color+=bright*.027f;
    } else if(uv.y<.679f) {
        spread=float2(.103f,.398f);
        p=(uv-float2(.0365f,.269f))/spread;
        int col=int(floor(p.x));
        if(col>=0 && col<9) {
            uint chars[]={value/600000,value/60000%10,10u,value/10000%6,value/1000%10,11u,
                          value/100%10,value/10%10,value%10};
            glyph=chars[col];
        }
    } else if(f.race.w>0) {
        // Race position and field size replace the ghost delta.
        float2 q=(uv-float2(.5f,.834f))/float2(.053f,-.102f);
        float division=1.f-smoothstep(.046f,.19f,abs(q.x-q.y*.43f));
        color+=mint*(digit(q+float2(1.67f,0),uint(f.race.y))+division*.54f+
                     digit(q-float2(1.67f,0),uint(RivalCapacity+1)));
    } else if(phase==2 && f.comparison.y>0) {
        int diff=int(f.comparison.x);
        uint t=uint(abs(diff));
        tint=diff>0?float3(.92f,.114f,.016f):(diff<0?mint:bright);
        color+=tint*.034f;
        spread=float2(.088f,.284f);
        p=(uv-float2(.104f,.692f))/spread;
        int col=int(floor(p.x));
        if(col>=0 && col<9) {
            uint n=uint(diff<0?13:12);
            uint digits[]={t>=1000000?n:16u,t>=1000000?t/1000000:(t>=100000?n:16u),
                t>=100000?t/100000%10:(t>=10000?n:16u),t>=10000?t/10000%10:n,
                t/1000%10,11u,t/100%10,t/10%10,t%10};
            glyph=digits[col];
        }
    } else {
        float2 a=(uv-float2(.161f,.666f))/float2(.678f,.345f);
        if(a.x>0 && a.x<1) {
            float2 at=float2((a.x+phase)*.25f,.5f+.5f*a.y);
            color+=float(face.sample(branches,at,level(1.f)).r)*(phase==3?float3(1,.08f,.007f):mint);
        }
    }
    if(glyph<16 && p.y>0 && p.y<1) {
        float2 at=(float2(glyph,0)+float2(fract(p.x),p.y))/float2(16,2);
        float2 scale=1.f/(spread*float2(16,2));
        color+=float(face.sample(branches,at,gradient2d(dx*scale*.77f,dy*scale*.77f)).r)*tint;
    }
    return color;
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
float letterCoverage(texture2d<half> sheet,float2 uv) {
    // At grazing angles a long strip covers many more texels along its
    // length than across its height. Keep the vertical strokes.
    constexpr sampler letters(coord::normalized,address::clamp_to_edge,
                              filter::linear,mip_filter::linear,max_anisotropy(8));
    float ink=float(sheet.sample(letters,uv,bias(-.32f)).r);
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
fragment Shaded surfaceFragment(Raster in [[stage_in]],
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
                              texture2d<half> response [[texture(20)]]) {
    uint mat=in.material;
    if(vehicleSurface && mat==Deck) {
        float2 local=in.materialPoint;
        if(usesCoverage && local.y>-.64f && local.y<1.345f && abs(local.x)<.735f) discard_fragment();
        mat=Paint;
    }
    if(vehicleSurface && mat==LapDisplay) return outputColor(half4(half3(lapDisplay(in.uv,f,lcd)),1),float2(0),float4(0),f);
    if(vehicleSurface && mat==Screen) return outputColor(half4(half3(instrument(in.uv,f)),1),float2(0),float4(0),f);
    if(!vehicleSurface && mat==TrackClock)
        return outputColor(half4(half3(trackClock(in.uv,f)),1),in.clip.xy/f.sizes.xy,
                           writesMotion?in.opened:float4(0),f);
    if(vehicleSurface && mat==Mirror && f.inCabin) {
        float3 right=float3(-f.forward.z,0,f.forward.x);
        float side=dot(in.p-f.vehicle.xyz,right);
        float2 r=(in.uv-.5f)*float2(.895f,.23f);
        if(abs(side)>.5f) {
            float angle=in.uv.x*tau;
            r=float2(cos(angle),sin(angle))*in.uv.y*float2(.49f,.19f);
            r.x+=copysign(.385f,side);
        }
        // One rearward view covers all mirrors. Reverse horizontal perspective.
        r.y-=.037f;
        half3 view=rear.sample(clampTex,.5f-r/float2(2.24f,.64f)).rgb*half3(.75h,.83h,.9h);
        return outputColor(half4(view,1),float2(0),float4(0),f);
    }
    float3 normalSurface=normalize(in.n);
    float3 n=normalSurface;
    float3 eyeVec=f.eyeTime.xyz-in.p;
    float distanceToEye=length(eyeVec);
    float3 V=eyeVec/max(.0001f,distanceToEye);
    float3 L=f.sun.xyz;
    float3 base=float3(in.albedo.rgb);
    float rough=.69f,metal=0,occlusion=1.f,coverage=1.f;
    float2 uv=in.uv;
    float3 emission=0.f;
    if(!vehicleSurface && mat==Road) {
        float2 frequency=uv*.50f;
        float4 detail=float4(asphaltNormal.sample(wrapTex,frequency));
        float3 grain=float3(asphalt.sample(wrapTex,frequency).rgb);
        float3 macro=float3(worn.sample(wrapTex,uv/30.f).rgb);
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
        rough=clamp(.54f+detail.w*.302f-.059f*rubber-.081f*deposits+.063f*seam,.38f,.94f);
    } else if(!vehicleSurface && (mat==Kerb || mat==Runoff || mat==Stripe)) {
        float4 a=float4(noise.sample(wrapTex,in.p.xz*.148f));
        float dirt=saturate((a.g-.28f)*4.f);
        base*=.73f+.24f*dirt+.21f*(a.r-.5f);
        rough=.6f;
        if(mat==Kerb || mat==Runoff) {
            float4 wear=float4(noise.sample(wrapTex,uv*float2(.34f,.13f)));
            float3 scuffs=float3(asphalt.sample(wrapTex,uv*.36f).rgb);
            float bare=smoothstep(.54f,.71f,.57f*wear.g+.24f*wear.b+.19f*a.g);
            base=mix(base,scuffs*1.22f,bare*.76f);
            if(mat==Kerb) {
                float cuts=uv.y*.6253f;
                float gap=abs(fract(cuts+.5f)-.5f);
                float width=max(.004f,.45f*fwidth(cuts));
                base*=1.f-.54f*(1.f-smoothstep(.002f,.005f+width,gap))*min(1.f,.011f/width);
                n=normalize(n+float3(a.b-.5f,0,wear.b-.5f)*.13f);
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
        float angle=saturate(dot(n,V));
        // Pigment-dependent flake tint under a neutral clear film. Preserve
        // the S6's warm reflectance while keeping the R4's blue highlights.
        if(f.livery.w>0) {
            float x=in.materialPoint.x;
            float width=max(.001f,fwidth(x));
            float stripe=abs(x-(f.livery.w<40.f?-.41f:.41f));
            float line=1.f-smoothstep(.056f,.063f+width,stripe);
            line+=1.f-smoothstep(.008f,.011f+width,abs(stripe-.092f));
            float visibility=1.f-smoothstep(.024f,.094f,width);
            base=mix(base,base.g>.48f?float3(.019f,.024f,.04f):float3(.77f,.82f,.88f),
                     saturate(line)*visibility*.94f);
        }
        float cold=smoothstep(.01f,.23f,base.b-base.r);
        float3 edge=mix(float3(.45f,.31f,.56f),float3(.36f,.49f,.64f),cold);
        float3 face=mix(float3(1.065f,.89f,.79f),float3(.81f,.987f,1.044f),cold);
        base*=mix(edge,face,sqrt(angle));
        base*=1.f+.26f*grain.r+.079f*grain.b;
        rough=.258f+.051f*grain.g;
        metal=.46f+.19f*grain.r;
    } else if(vehicleSurface && mat==Glass) {
        // Only the index-reduced opponents reach this path. Full models
        // still use the separate transmissive layer and physical cabin.
        base=float3(.0019f,.0031f,.0042f);
        rough=.116f;
        metal=.07f;
    } else if(vehicleSurface?mat==Mirror:mat==BuildingGlass) {
        rough=mat==BuildingGlass?.135f:.066f;
        if (mat==Mirror) metal=.98f;
    } else if(vehicleSurface && (mat==Carbon || mat==Rubber || mat==Cockpit || mat==Seat)) {
        rough=mat==Carbon?.32f:(mat==Rubber?.69f:.78f);
        float grain=float(noise.sample(wrapTex,in.materialPoint*1.36f).r)-.5f;
        base*=1.f+.34f*grain;
        if(mat==Cockpit) occlusion=.69f;
        if(mat==Rubber) base*=wheelFinish(in.uv,false);
        if(mat==Carbon) {
            float2 weave=float2(in.materialPoint.x+in.materialPoint.y,
                                in.materialPoint.x-in.materialPoint.y)*137.f;
            float2 span=fwidth(weave);
            float visible=1.f-smoothstep(.29f,.62f,max(span.x,span.y));
            float strand=cos(tau*weave.x)*cos(tau*weave.y);
            base*=1.f+visible*strand*.47f;
            rough+=visible*strand*.036f;
        }
    } else if(vehicleSurface && (mat==RearLight || mat==StopLight || mat==ReverseLight)) {
        float x=dot(in.p-f.vehicle.xyz,float3(-f.forward.z,0,f.forward.x));
        float face=saturate(dot(n,V));
        float u=x*61.f;
        float pattern=1.f+(.23f*cos(tau*u))*(1.f-smoothstep(.26f,.55f,fwidth(u)));
        float running=mat==RearLight?.44f:.012f;
        float3 leds=mat==ReverseLight?float3(.89f,.94f,1.f)*(f.gear<0?2.2f:0.f):
                    (running+1.8f*f.brake)*float3(1.f,.0056f,.0023f);
        emission=leds*pattern*(.16f+.84f*face*face);
        base*=.32f;
        rough=.184f;
    } else if(vehicleSurface && mat==HeadLight) {
        // The emitter faces down the track, with an opaque backing towards
        // the driver. A reverse view should never see full forward radiance.
        float cone=smoothstep(.1f,.94f,dot(V,f.forward.xyz));
        emission=base*(1.9f*cone);
        base*=.007f+.092f*cone;
        rough=.15f;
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
        base*=wheelFinish(in.uv,true);
        rough=.43f;
        metal=.64f;
    } else if(vehicleSurface && mat==Brake) {
        rough=.49f;
        metal=.33f;
    } else if(vehicleSurface?(mat==Polished || mat==Rim):mat==Rail) {
        rough=mat==Polished?.158f:.35f; metal=.85f;
    } else if(!vehicleSurface && mat==Lamp) {
        rough=.24f;
        bool held=f.race.w>0 && f.race.x<0;
        if(uv.x<.5f) {
            if(held) base=float3(.006f,.012f,.008f);
            else emission=float3(.041f,1.91f,.493f);
        } else if(held && round(uv.x)<=4.f+floor(f.race.x)) emission=float3(3.1f,.042f,.004f);
    } else if(!vehicleSurface && mat==PitNumber) {
        uint number=uint(uv.x);
        float2 p=float2(4.53f*fract(uv.x),2.76f*uv.y-1.38f);
        float glyph=digit(p-float2(1.19f,0),number/10)+digit(p-float2(3.34f,0),number%10);
        base=mix(base,float3(.86f),glyph);
        emission=base*.12f;
    } else if(!vehicleSurface && mat==DistanceBoard) {
        float tile=floor(uv.x);
        float x=(tile>=2.f?.75f:tile*.125f)+fract(uv.x)*.125f;
        float ink=float(banner.sample(branches,float2(x,(1.f+uv.y)/6.f)).r);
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
            if(f.livery.w>0) {
                float2 point=(uv-.5f)*float2(7.f,-2.8f);
                uint number=uint(f.livery.w);
                ink=digit(point+float2(1.03f,0),number/10)+digit(point-float2(1.03f,0),number%10);
                base=mix(float3(.008f),float3(.94f),ink);
            }
            emission=ink*.14f;
        }
    } else if(!vehicleSurface && usesCoverage && (mat==Leaves || mat==Bough)) {
        float4 crown=float4(trees.sample(branches,uv));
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
        float4 q=f.lightVP*float4(in.p+n*.018f,1);
        float2 suv=q.xy*float2(.5f,-.5f)+.5f;
        float shade=depth.sample_compare(shadowSampler,suv,q.z-.00012f);
        float edge=max(abs(q.x),abs(q.y));
        if(edge>.84f) shade=mix(shade,distantLight(in.p,n,f,staticShadow),smoothstep(.84f,1.f,edge));
        float cosine=dot(n,L);
        float back=saturate(-dot(V,L));
        float lobes=saturate(cosine)+.24f*saturate(-cosine)+.13f*back;
        float3 light=f.sky.rgb*(.32f+crown.r)+f.direct.rgb*(lobes*(.23f+.77f*shade)+.11f*back);
        float3 lit=aerial(base*light/pi,-V,distanceToEye,f);
        return outputColor(half4(half3(lit),half(coverage)),in.clip.xy/f.sizes.xy,
                           writesMotion?in.opened:float4(0),f);
    } else if(!vehicleSurface && mat==Water) {
        float2 p=in.p.xz;
        float2 uvA=float2(p.x+.47f*p.y,p.y-.47f*p.x)*float2(.018f,.058f);
        float2 uvB=float2(p.x-.62f*p.y,p.y+.62f*p.x)*float2(.034f,.016f);
        float2 swell=float2(noise.sample(wrapTex,uvA+f.eyeTime.w*.009f).gb)-.5f;
        float2 wave=float2(noise.sample(wrapTex,uvB-f.eyeTime.w*.011f).bg)-.5f;
        float2 slope=(swell*.185f+wave*.16f)*mix(1.f,.3f,smoothstep(66.f,570.f,distanceToEye));
        n=normalize(float3(slope.x,1.f,slope.y));
        rough=.215f;
    }
    if (!vehicleSurface && (mat==Road || mat==Stripe || mat==Kerb || mat==Gravel || mat==Runoff)) {
        float2 offset=in.p.xz-f.vehicle.xz;
        float2 local=float2(dot(offset,float2(-f.forward.z,f.forward.x)),dot(offset,f.forward.xz));
        float2 outside=max(abs(local)-float2(.82f,1.86f),float2(0));
        occlusion*=1-.83f*exp(-dot(outside,outside)*6.8f)*saturate(1-f.heave*1.4f);
        if(f.race.w>0) {
            for(uint i=0;i<RivalCapacity;++i) {
                float4 car=f.traffic[i];
                float2 delta=in.p.xz-car.xy;
                if(dot(delta,delta)<15.f) {
                    float2 pos=float2(dot(delta,float2(-car.w,car.z)),dot(delta,car.zw));
                    float2 beyond=max(abs(pos)-float2(.82f,1.86f),float2(0));
                    occlusion*=1.f-.82f*exp(-dot(beyond,beyond)*6.8f);
                }
            }
        }
    }
    float3 H=normalize(L+V);
    float nl=saturate(dot(n,L)),nv=max(.022f,dot(n,V)),nh=saturate(dot(n,H)),vh=saturate(dot(V,H));
    float3 f0=mix(float3(.04f),base,metal);
    if(!vehicleSurface && mat==Water) f0=float3(.0204f);
    float3 F=fresnel(f0,vh);
    float3 diffuse=base*(1.f-metal)/pi;
    float shadow=sunlight(in.p,normalSurface,f,depth,staticShadow);
    float3 sun=f.direct.rgb*nl*shadow;
    // Broaden the specular lobe if many normal directions share one pixel.
    float3 ddxN=dfdx(n),ddyN=dfdy(n);
    float variance=min(.13f,.16f*(dot(ddxN,ddxN)+dot(ddyN,ddyN)));
    float3 brdf=(1-F)*diffuse+ggx(nh,nl,nv,rough,variance)*F;
    float3 ambient=mix(float3(.077f,.065f,.056f),f.sky.rgb,.5f+.5f*n.y);
    // The scenery uses a sky/ground approximation. The car uses the local
    // irradiance field and directional GGX albedo integrated for each finish.
    bool reflective=vehicleSurface?
        (mat==Paint || mat==Glass || mat==Mirror || mat==Polished || mat==Rim || mat==Carbon || mat==Rotor):
        (mat==BuildingGlass || mat==Water);
    float3 indirect,environmentFactor;
    if(vehicleSurface) {
        ambient=max(float3(0),probeLight(bounced,float4(n,0)).rgb);
        float filtered=sqrt(sqrt(min(1.f,rough*rough*rough*rough+variance)));
        float2 ab=float2(response.sample(clampTex,float2(nv,filtered),level(0)).rg);
        environmentFactor=f0*ab.x+ab.y;
        indirect=ambient*diffuse*(1.f-environmentFactor);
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
        float3 env=reflected(R,f,sky,probe,mountains,mat==BuildingGlass || mat==Water,finish);
        if(vehicleSurface && f.inCabin && (mat==Rim || mat==Carbon || mat==Polished))
            env=mix(float3(.006f,.007f,.01f),f.sky.rgb*.30f,smoothstep(-.33f,.78f,R.y));
        if(!vehicleSurface && mat==Water) env*=float3(.43f,.62f,.71f);
        indirect+=environmentFactor*env;
        if(vehicleSurface && mat==Paint) {
            float coat=fresnel(float3(.047f),vh).x;
            float coatRough=sqrt(sqrt(.00010824f+variance));
            float2 coatAB=float2(response.sample(clampTex,float2(nv,coatRough),level(0)).rg);
            float envCoat=.047f*coatAB.x+coatAB.y;
            float attenuation=(1.f-envCoat)*(1.f-fresnel(float3(.047f),nl).x);
            brdf=brdf*attenuation+ggx(nh,nl,nv,.102f,variance)*coat;
            float3 clear=reflected(R,f,sky,probe,mountains,false,max(.48f,lod));
            indirect=mix(indirect*(1.f-.047f),clear,envCoat);
        }
    }
    occlusion*=1.f-.87f*float(in.albedo.a);
    float3 color=brdf*sun+indirect*occlusion+emission;
    if(vehicleSurface && f.inCabin && mat==Cockpit) color+=base*.32f;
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
    float3 x=hdr*3.24f;
    float3 mapped=saturate((x*(2.51f*x+.03f))/(x*(2.43f*x+.59f)+.14f));
    return select(12.92f*mapped,1.055f*powr(mapped,1.f/2.4f)-.055f,mapped>.0031308f);
}
fragment half4 resolveFragment(FullScreen in [[stage_in]],constant FrameData& frame [[buffer(1)]],
                               texture2d<half> image [[texture(0)]],
                               texture2d<half> bloom [[texture(2)]],
                               texture2d<half> velocity [[texture(1), function_constant(writesMotion)]]) {
    float2 uv=in.uv;
    float2 step=1.f/float2(image.get_width(),image.get_height());
    float3 c=float3(image.sample(clampTex,uv).rgb);
    float3 l=float3(image.sample(clampTex,uv-float2(step.x,0)).rgb);
    float3 r=float3(image.sample(clampTex,uv+float2(step.x,0)).rgb);
    float3 a=float3(image.sample(clampTex,uv-float2(0,step.y)).rgb);
    float3 b=float3(image.sample(clampTex,uv+float2(0,step.y)).rgb);
    float gx=abs(luminance(l-r)),gy=abs(luminance(a-b));
    float w=smoothstep(.12f,.75f,(gx+gy)/max(.04f,luminance(c)));
    c=mix(c,(a+b+l+r)*.25f,w*.26f);
    if(writesMotion) {
        float2 motion=float2(velocity.sample(clampTex,uv).xy)*motionRange;
        float magnitude=length(motion);
        float instability=max(length(dfdx(motion)),length(dfdy(motion)))/max(1.f,magnitude);
        if(magnitude>1.15f) {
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
