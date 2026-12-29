#include "sim/RoadFilm.h"
#include "sim/Spray.h"
#include "sim/Wipers.h"
#include "render/RearGlass.h"
#include "render/WaterDrop.h"

// All weather animation uses simulation time and metric coordinates. There
// is no history texture to invalidate on pause, camera cuts or replay seeks.
float adHash(float2 cell) {
    float3 a=fract(cell.xyx*float3(.1031f,.1030f,.0973f));
    a+=dot(a,a.yzx+33.33f);
    return fract((a.x+a.y)*a.z);
}
float adNoise(float2 p) {
    float2 cell=floor(p),q=fract(p);
    q=q*q*(3.f-2.f*q);
    return mix(mix(adHash(cell),adHash(cell+float2(1,0)),q.x),
               mix(adHash(cell+float2(0,1)),adHash(cell+1.f),q.x),q.y);
}
// At long range the sky and the last ridge converge on the same
// participating medium. A separate fog color leaves a hard bright line
// across the mountain crest even when visibility should be near zero.
float3 fogLight(float3 ray,constant FrameData& f) {
    float halo=powr(saturate(dot(ray,f.sun.xyz)),8.f);
    float3 haze=f.sky.rgb*float3(.47f,.61f,.73f)+halo*.088f*f.direct.rgb;
    return mix(haze,f.sky.rgb*float3(.298f,.321f,.351f),max(f.climate.x,f.climate.y));
}
#include "Cloudscape.h"
float3 bodyCoordinates(float3 world,constant FrameData& f) {
    float3 delta=world-f.model[Body][3].xyz;
    return float3(dot(delta,f.model[Body][0].xyz),dot(delta,f.model[Body][1].xyz),dot(delta,f.model[Body][2].xyz));
}
// Top-facing height field, in car metres. Only visible cabin geometry
// participates. Heights are relative to the body, even under pitch and roll.
struct DashPoint {
    float4 clip [[position]];
    float3 world;
    half3 normal;
    half3 albedo;
};
constant float2 dashExtent=float2(2*DashHalfWidth,DashBack-DashFront)/1000.f;
constant float2 dashCorner=float2(-DashHalfWidth,DashFront)/1000.f;
constant float dashFloor=float(DashLow)/1000.f,dashHeight=float(DashHigh-DashLow)/1000.f;
vertex DashPoint dashVertex(uint id [[vertex_id]],device const Vertex* vertices [[buffer(0)]],
                            constant FrameData& f [[buffer(1)]]) {
    Vertex v=vertices[id];
    uint part=v.tag>>16;
    float4x4 m=f.model[part];
    float3 world=(m*float4(v.position,1)).xyz;
    float3 local=bodyCoordinates(world,f);
    float2 uv=(local.xz-dashCorner)/dashExtent;
    float4 clip=float4(uv*float2(2,-2)+float2(-1,1),(local.y-dashFloor)/dashHeight,1);
    if(part==Helmet) clip.z=-1.f;
    float3 normal=(m*float4(v.normal,0)).xyz;
    float ao=1.f-.85f*float(v.rgb>>24)*(1.f/255.f);
    return {clip,world,half3(normal),half3(unpackColor(v.rgb)*ao)};
}
fragment half4 dashFragment(DashPoint in [[stage_in]],constant FrameData& f [[buffer(1)]],
                            depth2d<float> world [[texture(2)]],depth2d<float> car [[texture(24)]]) {
    float3 n=normalize(float3(in.normal));
    float3 solar=0;
    if(directSun(f.climate.y)) {
        float4 p=float4(in.world+n*.0028f,1);
        float4 a=f.lightVP*p,b=f.carLightVP*p;
        float light=world.sample_compare(shadowSampler,a.xy*float2(.5f,-.5f)+.5f,a.z-.00012f);
        light=min(light,car.sample_compare(shadowSampler,b.xy*float2(.5f,-.5f)+.5f,b.z-.00016f));
        solar=f.direct.rgb*(light*saturate(dot(n,f.sun.xyz)));
    }
    float3 sky=f.sky.rgb*(.44f+.41f*n.y);
    float3 glow=(float3(in.albedo)+.019f)*(solar+sky)/pi;
    return half4(half3(glow),half(dashFloor+dashHeight*in.clip.z));
}
// Follow the reflected view ray through the height field. The first sample
// meets the padded dashboard. The next two account for the raised binnacle,
// the auxiliary display housing and the moving wheel and hands.
float3 dashReflection(float3 p,float3 r,texture2d<half> dash) {
    if(r.y>-.14f || p.y<.79f) return 0.f;
    float2 step=r.xz/(r.y*dashExtent);
    float2 start=(p.xz-dashCorner)/dashExtent;
    float y=.813f;
    half4 hit;
    float2 uv;
    for(uint i=0;i<3;++i) {
        uv=start+(y-p.y)*step;
        hit=dash.sample(clampTex,uv,level(0));
        y=mix(y,float(hit.a),.81f);
    }
    float2 edge=min(uv,1.f-uv);
    float mask=smoothstep(0.f,.054f,min(edge.x,edge.y))*smoothstep(.78f,.845f,p.y);
    mask*=smoothstep(.003f,.045f,p.y-float(hit.a));
    return float3(hit.rgb)*mask;
}
// Render the same moving chassis and wheel vertices in the tangent plane
// of their own road patch. The alpha channel is coverage, cleared to zero
// so filtered highlights can be added over the local environment probe.
struct WetSample {
    float4 clip [[position]];
    half3 radiance;
    float3 visibility;
};
vertex WetSample wetCarVertex(uint id [[vertex_id]],device const Vertex* vertices [[buffer(0)]],
                              constant FrameData& f [[buffer(1)]]) {
    Vertex v=vertices[id];
    uint part=v.tag>>16,m=v.tag&65535u;
    float4x4 model=f.model[part];
    float3 p=(model*float4(vertexPoint(v,f),1)).xyz;
    float3 n=(model*float4(float3(v.normal),0)).xyz;
    float3 plane=f.roadPlane.xyz;
    float height=dot(p-f.vehicle.xyz,plane);
    float3 image=p-2.f*plane*height;
    float3 d=f.eyeTime.xyz-image;
    float3 V=reflect(normalize(d),plane);
    float3 base=unpackColor(v.rgb);
    if(m==Paint || m==Deck) {
        if(f.livery.w>0.f) base=f.livery.rgb;
        else if(f.patina.w>.5f) base=f.customPaint.rgb;
    }
    float ao=1.f-.84f*float(v.rgb>>24)/255.f;
    float3 color=base*(f.sky.rgb*(.59f+.37f*n.y)+f.direct.rgb*saturate(dot(n,f.sun.xyz)))*(ao/pi);
    float grazing=1.f-saturate(dot(n,V));
    if(m==Paint || m==Glass || m==Deck || m==Rim || m==Mirror)
        color+=f.sky.rgb*(.016f+.11f*grazing*grazing);
    if(isLamp(m)) color+=reflectedLamp(m,float3(v.position),V,f);
    return {f.vp*float4(image,1),half3(color),float3(height,length(d),dot(d,plane))};
}
fragment half4 wetCarFragment(WetSample in [[stage_in]]) {
    float height=in.visibility.x;
    if(height<-.012f || in.visibility.z<height+.02f) discard_fragment();
    float fade=1-smoothstep(59.f,116.f,in.visibility.y);
    return half4(in.radiance,1)*half(fade);
}
float3 wetImage(texture2d<half> image,float2 uv,float3 n,float3 face,float rough,float distance,
                float3 sky) {
    float2 span=float2(1.f/image.get_width(),1.f/image.get_height());
    float grain=saturate((rough-.08f)*5.f);
    // The water surface breaks thin lamp reflections into bright patches.
    // A small vertical filter spreads the lobe along the viewing direction.
    float2 shift=(n.xz-face.xz)*float2(.053f,.119f);
    uv+=clamp(shift,float2(-.018f),float2(.018f));
    float2 step=span*float2(.46f,1.37f+grain*2.9f);
    half4 c=image.sample(clampTex,uv)*.375h;
    c+=(image.sample(clampTex,uv+step)+image.sample(clampTex,uv-step))*.21875h;
    step*=float2(-1.39f,2.04f);
    c+=(image.sample(clampTex,uv+step)+image.sample(clampTex,uv-step))*.09375h;
    return mix(sky,sky*(1.f-float(c.a))+float3(c.rgb),1-smoothstep(65.f,112.f,distance));
}
// A ring grows out of the strike at the centre of a puddle. Fade its
// gradient before it becomes smaller than a pixel, especially in mirrors.
float2 splashGradient(float2 uv,float time,float footprint) {
    float2 cell=floor(uv);
    float seed=adHash(cell);
    float t=fract(time*1.72f+seed*17.f);
    float2 r=fract(uv)-.5f+float2(seed-.5f,fract(seed*47.f)-.5f)*.39f;
    float len=length(r);
    float d=(len-.27f*t)*54.f;
    return r/max(len,.002f)*(cos(d)*exp(-d*d*.103f)*(1-t)*
                smoothstep(0.f,.13f,t)*(1.f-smoothstep(.026f,.12f,footprint)));
}
// UVs on the asphalt are measured in circuit metres. Recenter the
// window across the lap boundary. Bilinear filtering matches the four
// cells sampled by tyre contact, including a track under the mirror.
float sweptWater(float2 road,float4 grid,texture2d<half> tracks) {
    constexpr sampler sampleLine(coord::normalized,address::clamp_to_zero,filter::linear);
    float2 size=float2(tracks.get_width(),tracks.get_height());
    float lap=round(grid.x*grid.y);
    float dy=road.y*grid.y-grid.z;
    dy-=round(dy/lap)*lap;
    float2 p=float2(road.x*grid.w,dy);
    float fade=1.f-smoothstep(size.y*.38f,size.y*.49f,abs(dy));
    return float(tracks.sample(sampleLine,.5f+(p+.5f)/size,level(0)).r)*fade;
}
float waterFilm(float3 p,float2 road,float3 face,float meters,float time,float rain,float swept,
                texture2d<half> noise,thread float3& n,thread float3& base,thread float& rough) {
    float2 coords=p.xz;
    float2 fine=float2(noise.sample(wrapTex,coords*.24f).gb);
    // Tire contact and clearcoat reflection share the same basin mask.
    // Small surface ripples and rubber trails only vary the reflectance.
    float basin=ponding(coords,rain,noise)*roadFilm::standing(swept);
    rain*=1.f-.61f*swept;
    float tracks=1.f-smoothstep(.10f,.67f,abs(abs(road.x)-.86f));
    float edge=4.f*basin*(1.f-basin);
    float mottle=.68f*(fine.x-.5f)+.18f*(fine.y-.5f);
    float pool=saturate(basin+edge*(mottle-.063f*tracks));
    pool*=1.f-.24f*smoothstep(-.1f,.32f,-mottle);
    float wet=rain*(.563f+.393f*pool);
    float visibility=1.f-smoothstep(22.f,48.f,meters);
    float footprint=max(fwidth(coords.x),fwidth(coords.y));
    float2 ripples=0.f;
    if(meters<48.f && pool>.01f) {
        ripples=splashGradient(coords*2.42f,time,footprint*2.42f);
        ripples+=splashGradient(coords*3.16f+3.45f,time*1.17f,footprint*3.16f)*.68f;
    }
    float2 slope=(fine-.5f)*.029f+visibility*pool*ripples*.027f;
    n=normalize(mix(n,face,.67f*rain+.27f*pool)+wet*float3(slope.x,0,slope.y));
    rough=mix(rough,mix(.255f,.092f,pool),min(1.f,1.26f*rain));
    base*=1.f-wet*float3(.52f,.49f,.43f);
    return wet;
}
// Age of a water film under the two blades. Local axes and the arc are
// derived from windscreen::pivot, the blade profile and sweep in View.cpp.
float2 collectedWater(float3 p,constant FrameData& f) {
    float2 path=bladePath::sweep(p,f.conditions.w==0.f);
    float radius=path.x,a=path.y;
    float arc=smoothstep(.075f,.081f,radius)*(1.f-smoothstep(.596f,.603f,radius))*
              smoothstep(-.021f,.006f,a)*(1.f-smoothstep(.995f,1.012f,a));
    float visit=acos(clamp(1-2*a,-1.f,1.f))/tau;
    bool storm=f.climate.x>.9f || (f.climate.w>0.f && f.climate.x!=.56f);
    float elapsed=wiperClock::sincePass(f.conditions.z,visit,storm);
    elapsed*=smoothstep(.003f,.006f,abs(f.conditions.y-a)*radius);
    float rain=.022f+.74f*smoothstep(.018f,.67f,elapsed*wiperClock::hz(storm)*wiperClock::drive(storm));
    // Accumulate only what landed after the last blade, independently
    // for each side of the windscreen. Do not apply tyre spray to mirrors.
    float4 history=mix(f.spray[0],f.spray[1],smoothstep(-.55f,.55f,p.x));
    // Above and to the side of the wiped area, fine drops drain rather
    // than disappear in sync with the motor.
    float mist=mix(history.z,spray::collected(history,elapsed),arc);
    float coverage=1.f-exp2(-9.f*mist);
    return float2(mix(1.f,rain+(1.f-rain)*coverage,arc),coverage);
}
// Return lens slope, bead coverage and the dark contact rim.
float4 drop(float2 p,float scale,float time,float film,float wet,float width) {
    // Turn the centres away from the seams of body panels. Gravity still
    // acts along the second physical axis in the original coordinates.
    float2 q=droplet::grid(p)*scale;
    float2 cell=floor(q);
    float seed=adHash(cell);
    float cycle=fract(seed*91.f+time*(.29f+.14f*seed));
    float growth=smoothstep(0.f,.19f,cycle)*(1.f-smoothstep(.73f,1.f,cycle));
    auto shape=droplet::bead(seed,cycle);
    float size=shape.radius*growth;
    float2 v=droplet::surface(fract(q)-.5f-shape.center);
    v.y*=shape.compression;
    float d=length(v);
    float mask=1.f-smoothstep(size-width,size+width,d);
    mask*=min(1.f,size/(1.18f*width))*smoothstep(.018f,.047f,size)*(1-smoothstep(.17f,.46f,width));
    mask*=smoothstep(seed-.08f,seed+.026f,(.26f+.69f*wet)*film);
    float rim=smoothstep(size*.36f,max(.004f,size),d);
    return float4(v/max(.027f,size)*mask,mask,mask*rim);
}
float4 beads(float2 p,float scale,float time,float film,float wet) {
    float2 w=fwidth(p)*scale;
    return drop(p,scale,time,film,wet,max(.016f,max(w.x,w.y)*.54f));
}
// Project the water onto the three planes of the body, using a narrow
// overlap on rolled shoulders. A vertical door sheds water toward the sill.
// On upper surfaces the stream follows the roof toward the rear of the car.
struct Coating { float3 slope; float cover,rim,glint; };
Coating panelBeads(float3 p,float3 normal,constant FrameData& f) {
    float3x3 body=float3x3(f.model[Body][0].xyz,f.model[Body][1].xyz,f.model[Body][2].xyz);
    float3 n=normal*body;
    float3 a=abs(n);
    float major=max(max(a.x,a.y),a.z);
    float3 weight=smoothstep(major-.25f,major,a);
    weight/=weight.x+weight.y+weight.z;
    float time=f.eyeTime.w*.47f,film=.37f+.57f*smoothstep(-.14f,.62f,n.y);
    float wet=f.conditions.x;
    float3 w=fwidth(p)*31.f;
    float4 x=0,y=0,z=0;
    if(weight.x>0) x=drop(p.zy+1.53f,31.f,time,film,wet,max(.016f,max(w.z,w.y)*.54f))*weight.x;
    if(weight.y>0) y=drop(float2(p.x,-p.z),31.f,time,film,wet,max(.016f,max(w.x,w.z)*.54f))*weight.y;
    if(weight.z>0) z=drop(p.xy+3.85f,31.f,time,film,wet,max(.016f,max(w.x,w.y)*.54f))*weight.z;
    float4 sum=x+y+z;
    float3 slope=float3(y.x+z.x,z.y+x.y,x.x-y.y);
    return {body*slope,sum.z,sum.w,sum.z*saturate(sum.y-sum.x)};
}
// Heavier drops slide along the pane, leaving a thinning channel. Gravity
// dominates at rest. Airflow sends them rearwards along the side windows
// and up the canopy at speed. Each drop belongs to a glass-space cell.
struct Runnel { float4 drop; float cleared; };
Runnel runnels(float2 p,bool side,float seconds,float speed,float film,float wet) {
    float2 pixel=fwidth(p);
    float w=max(.00023f,.56f*max(pixel.x,pixel.y));
    float2 pitch=side?float2(.182f,.095f):float2(.083f,.139f);
    float2 grid=p/pitch;
    grid.x+=.467f*floor(grid.y);
    float2 cell=floor(grid);
    float h=adHash(cell-.171f),k=adHash(cell+18.36f);
    float life=fract(seconds*(.42f+.43f*k)+h*3.79f);
    float growth=smoothstep(.02f,.28f,life)*(1.f-smoothstep(.79f,.99f,life));
    float wind=smoothstep(12.f,137.f,speed);
    float2 flow=side?float2(wind*(.113f+.039f*k),-.055f+(.031f+.021f*h)*wind):
                    float2(.016f*wind*sign(p.x),-.054f+.111f*wind);
    float magnitude=max(.0001f,length(flow));
    float2 dir=flow/magnitude;
    float go=smoothstep(.207f,.89f,life);
    float2 start=(float2(h,k)-.5f)*(pitch-abs(flow)-.026f)-.5f*flow;
    float2 q=(fract(grid)-.5f)*pitch-start;
    float distance=dot(q,dir),along=distance-go*magnitude;
    float across=dot(q,float2(-dir.y,dir.x))-.0014f*sin(249.f*distance+7.f*k);
    float r=growth*(.0018f+.0031f*fract(h*42.39f));
    float head=1.f-smoothstep(.05f*r,r+w,length(float2(across,along*.74f)));
    float path=smoothstep(-.003f,.006f,distance)*(1.f-smoothstep(-.0002f,.0005f,along));
    float trail=path*exp(16.f*min(along,0.f));
    float channel=trail*(1.f-smoothstep(.0f,.60f*r+w,abs(across)));
    float mask=smoothstep(.19f+.24f*h,.48f+.32f*h,film*wet);
    float alpha=mask*growth*(1.f-smoothstep(.0017f,.0035f,w));
    float body=max(.86f*head,.59f*channel);
    float2 radial=float2(across,head>channel?along*.74f:0.f)/max(.0004f,r);
    float2 normal=radial.x*float2(-dir.y,dir.x)+radial.y*dir;
    // A sliding bead gathers stationary droplets. The clear track is
    // wider than the remaining thread of water and refills progressively.
    float cleared=trail*(1.f-smoothstep(.71f*r,1.58f*r+w,abs(across)));
    return {float4(normal,1.f,saturate(length(radial)))*(alpha*body),cleared*alpha};
}

// Outside the vehicle a curved drop redirects the reflected probe ray.
// Its basis is attached to the pane in metres, independent of the UVs
// used for ceramic dots, heater wires and window trim.
struct Glaze {
    float3 tilt;
    float cover,edge,bright;
};
Glaze glaze(float3 p,float2 uv,bool side,bool rear,float3 n,constant FrameData& f) {
    float wet=max(f.climate.x,min(f.conditions.x,.16f));
    float2 accumulation=side || rear?float2(1,0):collectedWater(p,f);
    float film=accumulation.x;
    float scale=side?92.f:rear?38.f:47.f;
    float4 lens=beads(uv,scale,f.eyeTime.w,film,wet);
    // The large drops on the rear pane also appear in the centre mirror.
    if(!rear) lens+=.58f*beads(uv+2.31f,scale*1.92f,f.eyeTime.w*1.7f,film,wet);
    Runnel stream=runnels(uv*float2(1,rear?-1:1),side,f.eyeTime.w,rear?0.f:f.speedKmh,film,wet);
    stream.drop.y*=rear?-1.f:1.f;
    lens=lens*(1.f-stream.cleared)+stream.drop;
    float3 u=side?f.model[Body][2].xyz:f.model[Body][0].xyz;
    float3 v=f.model[Body][1].xyz;
    if(rear) v=.89f*f.model[Body][2].xyz-.46f*v;
    else if(!side) v=.575f*v+.818f*f.model[Body][2].xyz;
    float3 slope=u*lens.x+v*lens.y;
    slope-=dot(slope,n)*n;
    float rim=saturate(lens.w);
    float highlight=saturate(slope.y*1.6f+.17f*rim+.7f*stream.drop.z);
    return {.69f*slope,saturate(lens.z),rim,highlight};
}
// A laminated pane retains the broken pieces. Start with offset radial
// fissures. Secondary cracks join just two adjacent rays, with a different
// radius and a chance of stopping in every sector. Lengths are in metres.
float glassFracture(float2 delta,float stress,float seed,float width) {
    if(stress<.20f) return 0;
    float r=length(delta);
    float extent=.064f+.72f*stress*stress;
    if(r>extent) return 0;
    const float count=16.f,angleStep=tau/count;
    float a=fract(atan2(delta.y,delta.x)/tau+seed)*count;
    float branch=floor(a);
    float offset=fract(a);
    float key=fract((branch+seed)/count)*count;
    float shift=.28f+.44f*adHash(float2(key,seed));
    float s=offset-shift;
    float bend=(adNoise(float2(18.f*r,key*9.f))-.5f)*min(.37f,r*6.f);
    float jitter=(adNoise(delta*298.f+seed)-.5f)*.0024f;
    float dist=abs((s+bend)*angleStep*r+jitter);
    float end=extent*(.17f+.83f*adHash(float2(seed,key*19.f)));
    float intensity=(1-smoothstep(.72f*end,end,r))*(1-smoothstep(0.f,.00056f+width,dist));
    float fork=adHash(float2(key*18.8f,seed+3.f));
    float start=.032f+.11f*fork;
    float b=abs((s+bend)*angleStep*r+1.25f*jitter-(r-start)*(.10f+.21f*fork));
    intensity+=.79f*(1-smoothstep(0.f,.00025f+width,b))*step(start,r)*
               (1-smoothstep(start+.021f,start+.032f+.14f*fork,r))*step(.41f,fork)*step(start,end);
    if(r<.249f) {
        float sector=floor(a+.5f-shift);
        float2 wedge=float2(fract(sector/count)*count,seed);
        float pitch=.015f+.014f*adHash(wedge);
        float radial=log2(1+r/pitch)*2.19f;
        float tie=floor(radial);
        float2 segment=wedge+float2(25.2f,tie);
        float u=fract(a+.5f-shift)-.5f;
        float run=.36f+.57f*adHash(segment);
        float t=abs(fract(radial)-run-.44f*u+.031f*adNoise(delta*183.f))*(pitch+r)*.31f;
        float join=1.f-smoothstep(0.f,.00049f+width,t);
        intensity+=join*(1-smoothstep(.011f,.049f+.196f*stress*adHash(segment+11.1f),r));
        intensity+=saturate(1.f-r*89.f)*(.39f+adNoise(delta*1266.f));
    }
    return saturate(intensity)*smoothstep(.20f,.87f,stress)*min(1.f,.0011f/width);
}
float2 mirrorPolar(float2 uv) {
    float angle=uv.x*tau;
    return float2(cos(angle),sin(angle))*uv.y;
}
float2 mirrorSize(constant FrameData& f) {
    return float2(.117f,f.conditions.w==0.f?.05302f:.044f);
}
// Use the same fracture origin in the actual mirror image and when looking
// at the glass from outside. A hinge can fold without breaking the glass.
float mirrorCrack(float2 radial,float side,constant FrameData& f) {
    if(abs(side)<=.5f) return 0.f;
    float stress=side<0?f.panels.z:f.panels.w;
    float2 delta=(radial-float2(.54f*sign(side),-.21f))*mirrorSize(f);
    return glassFracture(delta,stress,.63f,max(.00032f,.57f*length(fwidth(delta))));
}
// Broken grains on a side pane retained by its clear film. The nearest
// two irregular cell centres give an estimate of distance to a seam.
// As the camera recedes the subpixel lines merge into a little haze.
float glassGrains(float2 uv,float stress,float width) {
    if(stress<.63f) return 0.f;
    float2 q=uv*54.f;
    q+=2.2f*float2(adNoise(uv*8.1f),adNoise(uv*6.4f+3.2f));
    float pixel=max(.015f,(54.f*.52f/.57f)*width);
    q+=.19f*float2(adNoise(q*1.92f),adNoise(q*2.25f+5.f));
    float2 key=floor(q);
    float a=5,b=5,tilt=.5f;
    for(int i=-1;i<=1;++i) for(int j=-1;j<=1;++j) {
        float2 cell=key+float2(i,j);
        float2 offset=float2(adHash(cell+82.f),adHash(cell+28.f));
        float2 delta=cell+.12f+.76f*offset-q;
        float d=dot(delta,delta);
        if(d<a) tilt=offset.y;
        b=min(b,max(a,d));
        a=min(a,d);
    }
    float edge=1.f-smoothstep(0.f,.039f+pixel,sqrt(b)-sqrt(a));
    float detail=.019f+.036f*tilt+.31f*edge*min(1.f,.122f/pixel);
    return mix(detail,.082f,smoothstep(.20f,.65f,pixel))*smoothstep(.63f,.97f,stress);
}
float fractureAt(float3 p,float2 uv,bool side,bool rear,constant FrameData& f) {
    // Both sites cover one pane. Compute its footprint before either
    // branch can terminate evaluation in the adjacent fragment lanes.
    float width=max(.00032f,.57f*length(fwidth(uv)));
    if(side) {
        float stress=p.x<0?f.panels.z:f.panels.w;
        if(stress<.20f) return 0;
        float2 delta=uv-float2(-.202f,.116f);
        float main=glassFracture(delta,stress,.612f,width);
        float back=glassFracture(uv-float2(.403f,.164f),stress*f.panels.y,.34f,width);
        return saturate(main+back+glassGrains(uv,stress,width));
    }
    // Keep both origins fixed across successive impacts. Striking the
    // opposite flank can add cracks but never moves a pre-existing one.
    float stress=rear?f.panels.y:f.panels.x;
    if(stress<.20f) return 0;
    float2 left=uv-float2(-.413f,rear?.014f:.208f);
    float2 right=uv-float2(.451f,rear?-.037f:.126f);
    float peak=smoothstep(17.f,29.f,f.impulse.w);
    float l=stress*min(1.f,.75f+.45f*f.panels.z+.167f*peak);
    float r=stress*min(1.f,.62f+.55f*f.panels.w+.24f*peak);
    float leftCrack=glassFracture(left,l,rear?.32f:.137f,width);
    float rightCrack=glassFracture(right,r,rear?.265f:.463f,width);
    float shards=0;
    if(peak*stress>.02f) {
        float overlap=1.f-smoothstep(.058f,.263f,min(length(left),length(right)));
        shards=glassGrains(uv,stress,width)*peak*(rear?1.f:.57f*overlap);
    }
    return saturate(leftCrack+rightCrack+shards);
}
// Defroster wires share their pane coordinates with the exterior. Widen
// their filter as the projected spacing approaches a single screen pixel.
float heaterLines(float v) {
    float line=v*43.f;
    float dw=max(.01f,fwidth(line));
    return (1.f-smoothstep(.007f,.019f+.78f*dw,abs(fract(line)-.5f)))*min(1.f,.069f/dw);
}

// Looking into the centre mirror also looks through the *rear* window.
// Evaluate droplets, the gasket and fractures at the hit on the canopy.
// The inner mirror glass itself stays dry. No second render of the car.
float3 rearWindow(float2 at,constant FrameData& f,texture2d<half> rear) {
    bool tall=f.conditions.w==0.f;
    auto hit=rearGlass::intersect(bodyCoordinates(f.eyeTime.xyz,f),at,tall);
    float2 uv=glazing::paneCoordinates(hit.point,false,true,tall);
    float crack=fractureAt(hit.point,uv,false,true,f);
    float wire=heaterLines(hit.v);
    float wet=f.climate.x;
    float4 film=0;
    if(wet>0.f) {
        film=beads(uv,38.f,f.eyeTime.w,1.f,wet);
        // Make drops visible without erasing approaching brake lights.
        at+=film.xy*float2(.0043f,.015f);
    }
    float3 view=float3(rear.sample(clampTex,at).rgb)*float3(.766f,.848f,.91f);
    view*=1.f-.086f*wet-.088f*wire-.13f*film.z;
    view+=f.sky.rgb*(.007f*wet+.023f*film.z+.048f*film.w);
    // A break redirects both direct and diffuse light into the eye.
    // A tint alone disappears over pale tarmac at mirror resolution.
    float3 scatter=f.direct.rgb*.225f+f.sky.rgb*float3(.52f,.57f,.61f);
    view=mix(view,scatter,crack);
    float aperture=smoothstep(.015f,.062f,hit.border);
    float3 seal=f.sky.rgb*(.0032f+.007f*smoothstep(-.04f,.032f,hit.border));
    return mix(seal,view,aperture);
}
// Staggered ceramic frit on the inner face of the windscreen. Use the
// glass UVs for a fixed spacing even as the whole car moves kilometres
// from the world origin. At distance, integrate a cell instead of aliasing.
float ceramicEdge(float2 uv) {
    float2 sheet=float2((uv.x-.5f)*1.254f,.873f-2.63f*uv.y);
    float2 grid=sheet*float2(195.f,209.f);
    float2 pixel=fwidth(grid);
    float arch=1.f-smoothstep(.060f,.146f,abs(sheet.x));
    float row=floor(grid.y);
    grid.x+=fract(.5f*row);
    float radius=.512f*(1.f-smoothstep(-.72f,6.69f+5.7f*arch,row-1.7f*arch));
    float d=length(fract(grid)-.5f);
    float width=max(pixel.x,pixel.y);
    float aa=clamp(.55f*width,.025f,.46f);
    float spot=1.f-smoothstep(radius-aa,radius+aa,d);
    float pattern=mix(spot,pi*radius*radius,smoothstep(.41f,.96f,width));
    float bridge=max(.07f,.55f*pixel.y);
    float shade=mix(1.f,pattern,smoothstep(-bridge,bridge,grid.y-3.f*arch));
    return shade*(1.f-smoothstep(5.55f,6.89f,grid.y-7.45f*arch));
}
fragment half4 fritFragment(Raster in [[stage_in]],constant FrameData& f [[buffer(1)]]) {
    float frit=ceramicEdge(in.uv);
    return half4(half3(.0021f+.0035f*f.sky.rgb),half(.989f*frit));
}
// This is a reverse-Z tested overlay on the actual windscreen and side
// glass. A dashboard, mirror or glove in front naturally occludes the film.
constant float glassTag=.125f;
fragment half4 paneFragment(Raster in [[stage_in]],constant FrameData& f [[buffer(1)]],
                            texture2d<half> dash [[texture(25)]]) {
    float3 p=bodyCoordinates(in.p,f);
    bool side=in.uv.y>1.5f;
    bool rear=!side && in.uv.y>.639f;
    float2 uv=glazing::paneCoordinates(p,side,rear,f.conditions.w==0.f);
    float crack=fractureAt(p,uv,side,rear,f);
    float wet=max(f.climate.x,min(f.conditions.x,.16f));
    float3 ray=normalize(in.p-f.eyeTime.xyz);
    float3 n=normalize(in.n);
    float cosine=abs(dot(ray,n));
    float reflection=.043f+.957f*powr(1.f-saturate(cosine),5.f);
    float3 reflected=reflect(ray,n);
    float3 local=float3(dot(reflected,f.model[Body][0].xyz),dot(reflected,f.model[Body][1].xyz),
                        dot(reflected,f.model[Body][2].xyz));
    float3 bounce=dashReflection(p,local,dash);
    // A small veiling term follows the sun behind the glass. Smoothly
    // suppress it at oblique angles and under an overcast sky.
    float forward=powr(saturate(dot(ray,f.sun.xyz)),19.f);
    float3 scatter=f.direct.rgb*(.0036f*forward*cosine)+f.sky.rgb*.00081f;
    float3 filmLight=bounce*min(.27f,reflection)+scatter;
    float4 drops=0;
    float channel=0.f;
    if(wet>0.f) {
        float2 water=side || rear?float2(1,0):collectedWater(p,f);
        float film=water.x;
        Runnel stream=runnels(uv,side,f.eyeTime.w,f.speedKmh,film,wet);
        channel=stream.drop.z;
        float scale=side?92.f:47.f;
        drops=beads(uv,scale,f.eyeTime.w,film,wet);
        drops+=beads(uv+2.31f,scale*1.92f,f.eyeTime.w*1.7f,film,wet)*.58f;
        drops*=1.f-stream.cleared;
        // Fine droplets entrained behind another car. The blade removes
        // both their lensing and their diffuse scattering of skylight.
        float2 span=fwidth(uv)*116.f;
        if(water.y>.001f) {
            float4 fine=drop(uv+3.261f,116.f,f.eyeTime.w*2.73f,water.y,1.f,max(.016f,max(span.x,span.y)*.54f));
            float mist=saturate(water.y*5.f);
            channel=max(channel,(fine.z-.72f*fine.w)*.68f*mist);
            filmLight+=f.sky.rgb*(.008f*water.y+.054f*mist*fine.z);
        }
    }
    // Negative alpha in RGBA16F holds a height field for the resolve.
    // There the optical displacement can sample the underlying scene
    // without an extra texture, copy, depth store or full-screen render.
    float height=max(channel,drops.z-.72f*drops.w);
    return half4(half3(filmLight+float3(.17f,.21f,.26f)*crack),half(-glassTag-height));
}
