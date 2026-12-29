#include "render/Headlight.h"
float floodPower(constant FrameData& f) {
    if(!f.climate.w) return 0.f;
    return 1.f-smoothstep(-.079f,.106f,f.climate.w-2.f);
}
bool isLamp(uint mat) {
    return mat==RearLight || mat==StopLight || mat==HeadLight || mat==ReverseLight;
}
// Evaluate at the mounting point BEFORE crush. Otherwise the lamp can
// fold back into an intact panel and start glowing again. A local split
// takes out individual emitters. A fully crushed end loses its supply.
float lampIntegrity(float3 mount,float4 panels) {
    if(!any(panels>0.f)) return 1.f;
    float end=mount.z<0?panels.x:panels.y;
    if(end>=.98f) return 0.f;
    float seam=.088f*sin(44.f*mount.x+26.f*mount.y);
    float stress=panelStress(mount,panels);
    return (1.f-smoothstep(.34f,.87f,stress+seam))*(1.f-smoothstep(.76f,.98f,end));
}
// One signal feeds the lens, reflection probe and wet-road copy. Brake
// lights switch on with a light pedal application rather than remaining
// dim until maximum brake pressure. Values are scene-linear radiance.
float3 lampRadiance(uint mat,constant FrameData& f) {
    if((mat==HeadLight?f.panels.x:f.panels.y)>=.98f) return 0.f;
    if(mat==HeadLight) return float3(.713f,.931f,1.281f)*(1.f+1.48f*f.climate.z);
    if(mat==ReverseLight) return float3(.86f,.93f,1.f)*(f.gear<0?2.2f:0.f);
    float running=mat==RearLight?.139f+.057f*f.conditions.x:.0027f;
    return float3(1.f,.0055f,.0017f)*(running+2.15f*float(brakeLampsOn(f.brake)));
}
// Approximate emitter spread for low-resolution reflection passes. Use
// the direction to the reflected viewer, never the main camera.
float3 reflectedLamp(uint mat,float3 p,float3 v,constant FrameData& f) {
    float aim=smoothstep(.07f,.85f,dot(v,f.forward.xyz)*(mat==HeadLight?1.f:-1.f));
    return lampRadiance(mat,f)*aim*lampIntegrity(p,f.panels);
}
// A near-field two-lobe approximation for low beams and tail lamps.
// Local Z points forward. The cutoff follows the car on a crest and the
// short range keeps the unshadowed contribution local to the road.
float3 lampSpill(float2 local,float height,float4 source,bool mist) {
    bool front=local.y>0.f;
    float d=abs(local.y)-2.13f;
    float range=front?12.f:4.75f;
    if(d<=0.f || d>=range) return 0.f;
    float vertical=height-source.x-local.y*source.y-(front?.54f:.73f);
    float lateral=abs(local.x)-.69f;
    float radius2=lateral*lateral+vertical*vertical+d*d;
    float spread=(front?.27f:.58f)*d+.38f;
    float above=front?.07f+.023f*d:.22f+.32f*d;
    float aperture=1.f-smoothstep(.28f*spread,1.36f*spread,abs(lateral));
    aperture*=1.f-smoothstep(above-.17f,above+.24f,vertical);
    aperture*=smoothstep(-.24f-.57f*d,-.07f-.21f*d,vertical);
    float falloff=(1.f-smoothstep(.6f*range,range,d))*aperture/(.42f+radius2);
    if(!mist) falloff*=saturate(-vertical*rsqrt(.01f+radius2));
    float3 white=float3(.767f,.897f,1.f)*source.z*(mist?.58f:4.35f);
    float3 red=float3(1.f,.032f,.008f)*source.w*(mist?.135f:.37f);
    return (front?white:red)*falloff;
}
// Low beam pattern in the moving road tangent frame. A strong hot spot
// lives just below the cutoff, with wider side spill in the foreground.
// Damage takes out the same optical group as the visible lens.
float3 nightBeam(float2 p,float y,float4 lamp,float3 n,float2 axis,
                 constant BeamScreen& screen,uint receiver) {
    float d=p.y-2.04f;
    if(d<=0.f || d>116.f || !lamp.z) return 0.f;
    float h=y-lamp.x-p.y*lamp.y-.578f;
    float cutoff=.073f+d*.0087f+.15f*smoothstep(.1f,3.2f,p.x);
    float vertical=(1.f-smoothstep(cutoff-.075f-d*.004f,cutoff+.098f+d*.023f,h))*
                     smoothstep(-1.1f-.34f*d,-.48f-.096f*d,h);
    float x=abs(p.x)-.67f;
    float width=1.2f+.238f*d;
    float side=1.f-smoothstep(.16f,1.88f,abs(x)/width);
    float hotspot=1.f-smoothstep(.025f,.21f,abs(x)/(d+5.f));
    float face=saturate(.32f-.68f*dot(n.xz,axis)+.47f*n.y);
    float range=1.f-smoothstep(55.f,116.f,d);
    float power=(.45f*side+hotspot*.73f)*vertical*face*range/(1.f+.00171f*d*d);
    if(power>0.f && screen.mask) power*=beamVisibility(screen,receiver,p.x,d,h);
    return float3(.848f,.942f,1.f)*power*lamp.z*smoothstep(0.f,1.62f,d);
}
float3 roadNight(float3 p,float3 n,constant FrameData& f) {
    float2 offset=p.xz-f.vehicle.xz;
    float2 local=float2(dot(offset,float2(-f.forward.z,f.forward.x)),dot(offset,f.forward.xz));
    uint receiver=vehicleSurface?f.beams[0].source:RivalCapacity+1;
    float3 light=nightBeam(local,p.y,f.lamps[0],n,f.forward.xz,f.beams[0],receiver);
    if(f.race.w>0) for(uint i=0;i<RivalCapacity;++i) {
        float4 car=f.traffic[i];
        float2 delta=p.xz-car.xy;
        float dist2=dot(delta,delta);
        if(dist2>1.f && dist2<5100.f) {
            float2 q=float2(dot(delta,float2(-car.w,car.z)),dot(delta,car.zw));
            light+=nightBeam(q,p.y,f.lamps[i+1],n,car.zw,f.beams[i+1],receiver)*(1.f-smoothstep(1500.f,5100.f,dist2));
            if(q.y<-2.f && dist2<28.f) light+=lampSpill(q,p.y,f.lamps[i+1],false)*2.7f;
        }
    }
    return light;
}
float3 sprayLight(float3 p,constant FrameData& f) {
    float2 offset=p.xz-f.vehicle.xz;
    float2 local=float2(dot(offset,float2(-f.forward.z,f.forward.x)),dot(offset,f.forward.xz));
    float3 light=lampSpill(local,p.y,f.lamps[0],true);
    if(f.race.w>0) for(uint i=0;i<RivalCapacity;++i) {
        float4 car=f.traffic[i];
        float2 delta=p.xz-car.xy;
        if(dot(delta,delta)<225.f) {
            float2 pos=float2(dot(delta,float2(-car.w,car.z)),dot(delta,car.zw));
            light+=lampSpill(pos,p.y,f.lamps[i+1],true);
        }
    }
    return light;
}
void lampOptics(uint mat,float3 p,float3 n,float3 view,float lens,int profile,constant FrameData& f,
                thread float3& emission,thread float3& base,thread float& rough) {
    bool front=mat==HeadLight;
    // A clear cover, a tinted reflector and a periodic row of emitters.
    // Attenuate the individual prisms as they become subpixel on a rival.
    float2 grid=float2(abs(p.x)+.23f*p.y,p.y)*float2(51.f,88.f);
    float2 footprint=fwidth(grid);
    float2 resolved=1.f-smoothstep(.25f,.57f,footprint);
    float2 prism=cos(tau*grid)*resolved;
    float facet=(1.f+.24f*prism.x)*(1.f+.18f*prism.y);
    float face=saturate(dot(n,view));
    float aim=dot(view,f.forward.xyz)*(front?1.f:-1.f);
    float falloff=front?smoothstep(.10f,.94f,aim)*(.56f+.44f*face):
        smoothstep(-.18f,.50f,aim)*(.11f+.89f*face*face);
    emission=lampRadiance(mat,f)*facet*falloff;
    bool red=mat==RearLight || mat==StopLight;
    float3 backing=red?float3(.086f,.0012f,.002f):float3(.046f,.051f,.054f);
    base=backing*(.28f+.73f*face)*facet;
    rough=.141f+.041f*prism.x;
    if(front && profile==MatrixLens) {
        // Individual rounded rectangular projectors. The radial parameter
        // comes from the rest mesh and survives corner impacts.
        float r=lens-float(MatrixLens);
        float detail=1.f-smoothstep(.18f,.61f,fwidth(r));
        float optic=1.f-smoothstep(.36f,.71f,r);
        float rim=1.f-smoothstep(.041f,.102f,abs(r-.824f));
        float3 glow=float3(.46f,.62f,.99f)*(.023f+.262f*rim)+optic*1.041f;
        emission*=mix(float3(.43f),glow,detail);
        base*=.23f+.48f*rim;
        rough=.084f;
    } else if(front && profile==StripLens) {
        // The curved guide is fed from its centre. Fade to the integrated
        // value across the width as the strip shrinks to a single pixel.
        float across=lens-float(StripLens);
        float detail=1.f-smoothstep(.65f,1.6f,fwidth(across));
        float band=.97f-.79f*saturate(across*across);
        emission*=mix(.707f,band,detail);
    } else if(front && profile==RoundLens) {
        // A convex projector with a bright inner optic, a dark iris and
        // a ground glass retaining ring. The mark stays on the spherical
        // cap as its mount tilts. Suppress the rings at mirror scale.
        float radius=saturate(float(RoundLens)-lens);
        float footprintR=max(.003f,fwidth(radius));
        float resolvedR=1.f-smoothstep(.09f,.37f,footprintR);
        float core=1.f-smoothstep(.46f,.67f,radius);
        float rim=1.f-smoothstep(.03f,.074f+.34f*footprintR,abs(radius-.847f));
        float glint=smoothstep(.87f,.997f,face);
        float aperture=.095f+core*(.69f+.54f*glint)+.36f*rim;
        float3 lensColor=mix(float3(.43f,.63f,1.f),float3(1.f),core);
        emission*=mix(float3(.66f),lensColor*aperture,resolvedR);
        base*=.21f+.65f*rim;
        rough=.077f;
    }
}
