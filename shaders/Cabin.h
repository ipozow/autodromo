// Both the grain and its slope follow the rigid component. These are the
// two gradients of the texture coordinates in the component's rest frame.
float2x3 finishProjection(uint node) {
    if(node>=GloveLeft && node<=ThumbRight)
        return float2x3(float3(1,0,.28f),float3(0,1,-.15f));
    if(node==ForeLeft || node==ForeRight)
        return float2x3(float3(1,.47f,0),float3(0,.133f,1));
    return float2x3(float3(1,.59f,0),float3(0,.91f,1));
}
// Cross-joint ambient occlusion. The mesh baker sees each moving joint
// in its rest frame. Here a few rounded lobes approximate the solid angle
// blocked by neighbouring parts after the driver has regripped the rim.
float contactLobe(float3 offset,float radius,float3 normal) {
    float inv=rsqrt(max(dot(offset,offset),radius*radius));
    float area=radius*inv;
    float horizon=saturate(dot(normal,offset)*inv+.33f*area);
    return area*area*horizon;
}
float contactShade(float3 p,float3 n,uint node,constant FrameData& f) {
    float cover=0.f;
    if(node==Steering) {
        for(uint i=0;i<2;++i) {
            float side=i==0?-1.f:1.f;
            float3 palm=(f.model[GloveLeft+i]*float4(side*.019f,-.003f,.036f,1)).xyz;
            float3 thumb=(f.model[ThumbLeft+i]*float4(side*-.042f,.037f,.030f,1)).xyz;
            float3 tip=(f.model[ThumbLeft+i]*float4(side*-.047f,.052f,.010f,1)).xyz;
            float3 fingers=(f.model[DigitsLeft+i]*float4(side*.013f,0,-.022f,1)).xyz;
            float distance=length_squared(p-palm);
            if(distance>.035f) continue;
            float block=contactLobe(palm-p,.038f,n);
            block=max(block,contactLobe(thumb-p,.019f,n));
            block=max(block,contactLobe(tip-p,.014f,n));
            block=max(block,contactLobe(fingers-p,.023f,n));
            cover+=block*(1.f-smoothstep(.011f,.035f,distance));
        }
    } else {
        // Closest point on the rounded rim, including the flat section.
        float4x4 wheel=f.model[Steering];
        float3 axis=normalize(wheel[2].xyz+wheel[1].xyz*f.column.w);
        float3 tangent=cross(axis,wheel[0].xyz);
        float3 center=(wheel*float4(f.column.xyz,1)).xyz;
        float3 ray=p-center;
        float3 u=ray-axis*dot(ray,axis);
        u*=rsqrt(max(.0001f,dot(u,u)));
        float base=saturate((-dot(u,tangent)-.73f)/.27f);
        float3 tube=center+u*(.172f-.031f*base*base);
        cover=contactLobe(tube-p,.024f,n);
        cover=max(cover,contactLobe(center-p,.052f,n));
    }
    return saturate(.85f*cover);
}

// The hemispherical irradiance field used for the exterior includes
// directions occluded by the roof. Approximate each opening as an equal
// area disk in chassis space. A finite emitter wraps the terminator.
float diskCosine(float3 delta,float areaOverPi,float3 facing,float3 n) {
    float inv=rsqrt(max(.0001f,dot(delta,delta)));
    float3 L=delta*inv;
    float section=areaOverPi*inv*inv;
    float footprint=section/(1.f+section);
    float softness=.55f*sqrt(footprint);
    return footprint*saturate((dot(L,n)+softness)/(1.f+softness))*saturate(dot(L,facing));
}
float3 cabinTransfer(float3 p,float3 n,constant FrameData& f,constant Irradiance& field) {
    float3 rel=p-f.model[Body][3].xyz;
    float3x3 basis=float3x3(f.model[Body][0].xyz,f.model[Body][1].xyz,f.model[Body][2].xyz);
    float3 pos=rel*basis;
    float3 normal=n*basis;
    float lift=uint(f.conditions.w)==0?.047f:0.f;
    float front=diskCosine(float3(0,1.023f+lift,-.607f)-pos,.319f,float3(0,.86f,-.51f),normal);
    float left=diskCosine(float3(-.707f,.955f+lift,-.095f)-pos,.149f,float3(-.919f,.395f,0),normal);
    float right=diskCosine(float3(.707f,.955f+lift,-.095f)-pos,.149f,float3(.919f,.395f,0),normal);
    float3 sky=front*openingLight(field,0).xyz+left*openingLight(field,1).xyz+right*openingLight(field,2).xyz;
    float exposed=smoothstep(.44f,.89f,pos.y);
    float ground=(.019f+.014f*(1.f-normal.y))*(.46f+.54f*exposed);
    float3 bounce=(f.direct.rgb*f.sun.y+f.sky.rgb)*ground*float3(1.f,.902f,.815f);
    return sky*(1.26f+1.37f*exposed)+f.sky.rgb*(.295f+.33f*exposed)+bounce;
}
// Signed edge distance multiplied by the ray/plane cosine, so no divide
// is needed at grazing angles. The width tracks roughness and distance.
half portal(half3 p,half3 r,half3 center,half3 facing,half3 tangent,half2 halfSize,half blur) {
    half c=dot(r,facing);
    half3 a=center-p;
    half h=dot(a,facing);
    half3 lateral=r*h-c*a;
    half2 edge=abs(half2(dot(lateral,tangent),dot(lateral,cross(tangent,facing))))-halfSize*c;
    half aa=blur*max(max(.32h*c,h),.02h);
    half vis=1.h-smoothstep(-aa,aa,max(edge.x,edge.y));
    return vis*saturate(8.h*c)*saturate(14.h*h);
}
