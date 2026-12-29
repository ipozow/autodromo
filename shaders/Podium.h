#include "render/Podium.h"

struct AwardVaryings {
    float4 clip [[position]];
    float3 p,normal;
    float2 uv;
    float3 local;
    half3 pigment;
    uint mat [[flat]];
    uint driver [[flat]];
};
// Base instance is zero for the venue and one through three for the
// finishers. Keep the same pose for both the main and the shadow pass.
float3 trophyPoint(Vertex v,uint instance,constant PodiumData& scene) {
    float3 p=float3(v.position);
    if(!instance) return p;
    return (scene.joint[instance-1][v.tag>>16]*float4(p,1.f)).xyz;
}
vertex float4 awardDepthVertex(uint id [[vertex_id]],uint instance [[instance_id]],
                               device const Vertex* mesh [[buffer(0)]],constant PodiumData& scene [[buffer(1)]]) {
    Vertex v=mesh[id];
    if(v.tag==Flag) return float4(0,0,-1,1);
    return scene.lightVP*float4(trophyPoint(v,instance,scene),1);
}
fragment void awardDepthFragment() {}

vertex AwardVaryings awardVertex(uint id [[vertex_id]],uint instance [[instance_id]],
                                  device const Vertex* mesh [[buffer(0)]],constant PodiumData& scene [[buffer(1)]]) {
    Vertex v=mesh[id];
    float3 p=trophyPoint(v,instance,scene);
    float3 n=float3(v.normal);
    if(instance) n=(scene.joint[instance-1][v.tag>>16]*float4(n,0)).xyz;
    if(v.tag==Flag) {
        // Left and right cannons. Air drag limits both downrange speed
        // and descent. The second launch sends the remaining foil lower.
        float seed=p.z;
        float side=fract(seed*.5f)>.25f?1.f:-1.f;
        float t=scene.eyeTime.w-3.31f-p.y*.64f-(seed>611.f?2.58f:0.f);
        float phase=seed*.82f;
        float h=max(t,0.f);
        float ascent=1.f-exp(-h*3.6f);
        float cross=side*(2.56f-(1.1f+4.4f*p.x)*(1.f-exp(-h*1.6f)));
        float y=.318f+ascent*(3.67f+2.1f*p.y)-h*(.917f+fract(seed*.72f)*.83f);
        float z=-.83f+fract(seed*.21831f)*1.7f*ascent;
        float roll=phase+t*(7.9f+7.f*p.y);
        float3 C=float3(cross+.147f*sin(3.5f*t+phase),y,z+.11f*cos(phase+5*t));
        float3 a=float3(cos(roll),sin(roll),0);
        float3 b=float3(-a.y*cos(.7f*roll),a.x*cos(.7f*roll),sin(.7f*roll));
        n=metal::cross(a,b);
        p=C+(v.uv.x-.5f)*a*.036f+(v.uv.y-.5f)*b*.013f;
        if(t<0 || y<max(0.f,.65f-abs(C.x)*.24f)) p=float3(0,-10,0);
    }
    return {scene.vp*float4(p,1),p,n,v.uv,float3(v.position),half3(unpackColor(v.rgb)),v.tag&65535u,instance};
}
float3 venueScreen(float2 p,float t,float3 pigment) {
    // Emitters sit on a 6 mm pitch. Fade subpixel detail to its average.
    float2 cell=p*166.67f;
    float pixel=length(fwidth(cell));
    float2 dotGrid=fract(cell)-.5f;
    float fill=mix(.36f+.8f*(1-smoothstep(.137f,.272f,dot(dotGrid,dotGrid))),.91f,smoothstep(.21f,.86f,pixel));
    float u=p.x-.47f*p.y+.126f*t;
    float lines=smoothstep(.28f,.31f,fract(u/.91f))*(1-smoothstep(.36f,.4f,fract(u/.91f)));
    float sweep=saturate(.5f+.5f*sin(1.41f*p.x+.69f*p.y-1.85f*t));
    float theta=length(p-float2(0,1.34f));
    float ring=1-smoothstep(.011f,.034f,abs(theta-1.965f));
    float arcs=.51f*(1-smoothstep(.022f,.047f,abs(theta-2.17f)));
    float pins=1-smoothstep(.0009f,.004f,abs(fract(theta*8)-.5f)*.125f);
    float3 tint=mix(float3(.069f,.146f,.201f),pigment,.23f);
    float3 colour=float3(.006f,.015f,.026f)+tint*(.073f+lines*.163f+.27f*sweep);
    colour+=pins*.072f*tint;
    colour+=(arcs+ring)*mix(float3(.19f,.32f,.517f),float3(1.79f,.823f,.276f),sweep);
    colour+=float3(.86f,.59f,.39f)*exp(-13.f*abs(p.y-.26f));
    return colour*fill;
}
// Long area lights, a dark camera opening and a cool bank above the
// videowall are reflected by the cup and by the drivers' curved visors.
float3 awardRoom(float3 ray,float3 paint) {
    float horizon=smoothstep(-.24f,.49f,ray.y);
    float3 env=mix(float3(.086f,.088f,.119f),float3(.812f,.816f,.932f),horizon);
    float window=smoothstep(.35f,.6f,ray.z);
    env*=1.f-.87f*window;
    env+=float3(3.9f,4.27f,5.83f)*(1-smoothstep(.047f,.088f,abs(ray.y-.43f)));
    env+=float3(6.3f,4.6f,2.8f)*(1-smoothstep(.038f,.084f,abs(ray.x-.79f)));
    env+=float3(3.1f,4.7f,6.2f)*(1-smoothstep(.02f,.056f,abs(ray.x+.637f)));
    env+=paint*saturate(-ray.z)*1.38f;
    env+=float3(1.2f,1.72f,2.99f)*exp(-28.f*abs(ray.y+.149f));
    return env;
}
fragment half4 awardFragment(AwardVaryings in [[stage_in]],constant PodiumData& scene [[buffer(1)]],
                               depth2d<float> map [[texture(2)]],texture2d<half> sheet [[texture(4)]]) {
    uint m=in.mat;
    float t=scene.eyeTime.w;
    float3 base=float3(in.pigment);
    if(m==Screen) return half4(half3(venueScreen(in.p.xy,t,scene.colour[0].rgb)),1);
    if(m==Lamp) return half4(half3(base*3.74f),1);
    uint rank=max(in.driver,1u)-1;
    float3 paint=scene.colour[rank].rgb;
    float3 n=normalize(in.normal),v=normalize(scene.eyeTime.xyz-in.p);
    if(dot(n,v)<0) n=-n;
    float3 light=normalize(float3(-.537f,.899f,.862f));
    float3 rim=normalize(float3(.88f,.51f,-.62f));
    float nv=saturate(dot(n,v)),nl=saturate(dot(n,light));
    float3 ray=reflect(-v,n);
    float3 q=(scene.lightVP*float4(in.p+n*.0014f,1)).xyz;
    float occlusion=1.f;
    if(nl>0 && max(abs(q.x),abs(q.y))<1.f && q.z>0 && q.z<1.f)
        occlusion=filteredShadow(map,q,(scene.lightVP*float4(n,0)).xy,nl,3.05f,13.f,.000097f,1.7f);
    float3 diffuse=base,emission=0;
    float metalness=0.f;
    float gloss=.12f;
    bool cloth=m==Braid || m==Suede || m==Nappa;
    if(m==Polished) {
        metalness=1;
        gloss=.81f;
        diffuse=rank==0?float3(1,.55f,.147f):rank==1?float3(.84f,.90f,.95f):float3(.882f,.344f,.118f);
    } else if(m==Rim) {
        metalness=.86f;
        gloss=.81f;
    } else if(m==Braid) {
        diffuse=paint;
    } else if(m==Plate && !in.driver) {
        uint place=uint(floor(in.uv.x*.5f));
        float2 uv=float2(fract(in.uv.x)-.5f,.5f-in.uv.y);
        float numeral=decalMask(sheet,uv*float2(5.53f,.95f),96.f*(place+1),96.f);
        emission=mix(float3(.011f,.019f,.028f),place==0?float3(2.81f,1.26f,.37f):float3(1.02f,1.31f,1.59f),numeral);
        diffuse=0;
    } else if(m==Plate) {
        uint number=uint(scene.colour[rank].w);
        float2 uv=(in.uv-.5f)*float2(2.1f,-.96f);
        float ink=decalMask(sheet,uv+float2(.47f,0),96.f*(number/10),96.f)+
                  decalMask(sheet,uv-float2(.47f,0),96.f*(number%10),96.f);
        diffuse=mix(float3(.926f),float3(.005f,.009f,.026f),saturate(ink));
    } else if(m==WorkshopBadge) {
        float team=scene.badge[rank];
        float ink=team>0?decalMask(sheet,(in.uv-.5f)*float2(.99f,-.96f),960.f+360.f*(team-1),360.f):0;
        diffuse=mix(float3(.018f,.027f,.047f),float3(.926f,.916f,.853f),ink);
    } else if(m==HelmetShell) {
        float arc=abs(in.local.x)+.3f*in.local.z+.049f*sin(11*in.local.y);
        diffuse=mix(base,paint,smoothstep(.04f,.045f,arc));
        if(abs(arc-.063f)<.008f || abs(arc-.142f)<.014f) diffuse=float3(.013f,.023f,.034f);
        gloss=.87f;
    } else if(m==Visor) {
        float bend=smoothstep(.36f,.92f,nv);
        diffuse=mix(float3(.052f,.14f,.26f),float3(.106f,.065f,.099f),bend);
        metalness=.98f;
        gloss=1.f;
    } else if(m==Flag) {
        float flash=powr(saturate(dot(light,ray)),25.f);
        emission=base*(.61f+flash*7.f);
    } else if(m==Carbon) {
        float shadow=exp2(-2.8f*max(0.f,length(float2(in.p.x*.42f,in.p.z))-.41f));
        diffuse*=1.f-shadow*.87f;
        emission=float3(.042f,.036f,.025f)*exp(-1.12f*abs(in.p.z));
    }
    if(cloth) {
        float2 uv=float2(in.uv.x*74.f,in.uv.y*26.f);
        float stitch=cos(uv.y*tau)*(.5f+.5f*cos(uv.x*tau));
        float detail=1-smoothstep(.21f,.69f,length(fwidth(uv)));
        diffuse*=1.f+detail*.131f*stitch;
        emission+=float3(.14f,.165f,.182f)*powr(1.f-nv,3.f);
    }
    float3 ambient=float3(.21f,.267f,.368f)*(1.f+.27f*n.y);
    float3 key=float3(1.61f,1.475f,1.329f)*nl*occlusion;
    float3 bounce=float3(.341f,.56f,.943f)*saturate(dot(n,rim));
    if(cloth) gloss=.012f;
    float3 coat=mix(float3(.019f),diffuse,metalness);
    float3 env=awardRoom(ray,paint)*(m==Polished?.76f:1.f);
    float3 highlight=mix(coat,float3(.66f),powr(1-nv,5.f))*env*gloss;
    float flare=powr(saturate(dot(ray,light)),12.f+gloss*117.f)*occlusion;
    highlight+=gloss*(.09f+.81f*metalness)*flare*float3(1.7f,1.51f,1.28f);
    float3 colour=diffuse*(1-metalness)*(ambient+key+bounce)+emission+highlight;
    return half4(half3(colour),1);
}
