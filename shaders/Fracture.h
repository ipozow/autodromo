// One finite burst per vehicle. Vertices are evaluated from the simulation
// clock and the impact plane, never the current body frame or display time.
inline WakeRaster contactDebris(float2 uv,uint instance,constant FrameData& f) {
    float2 normal=f.impulse.xy,side=float2(-normal.y,normal.x);
    float t=f.strike.w;
    float magnitude=saturate((f.impulse.z-2.f)*.0625f);
    float water=f.conditions.x;
    float4 seed=fract(float4(.7548777f,.5698403f,.438579f,.348641f)*(float(instance)+.516f)
                      +dot(f.strike.xz,float2(.012f,.021f)));
    float3 random=fract(seed.ywx*seed.zxy*17.343f);
    bool mist=instance%8==0;
    bool spark=!mist && seed.x<.36f && length(f.slide.xy)>5.f;
    float2 dir=side*(2.f*seed.y-1.f)-normal*(.04f+.74f*seed.z);
    float2 velocity=dir*(1.6f+10.3f*magnitude)+clamp(f.slide.xy*.57f,-18.f,18.f)*random.x;
    float3 start=f.strike.xyz;
    float h0=.16f+.53f*random.z;
    if(mist) {
        // Loose material and water disperse more rapidly than solid pieces.
        float2 drift=velocity*t/(1.f+2.36f*t);
        float radius=(.12f+.27f*seed.y+.84f*t)*(.54f+magnitude);
        float3 center=start+float3(drift.x,h0+dot(f.slide.zw,drift)+t*(.4f+seed.x),drift.y);
        float3 v=f.eyeTime.xyz-center;
        float3 right=normalize(float3(v.z,.0001f,-v.x)),up=cross(normalize(v),right);
        float3 point=center+radius*(1.19f*right*uv.x+up*uv.y);
        float opacity=(.024f+.067f*magnitude)*(1.f-smoothstep(.03f,1.29f,t))*smoothstep(.36f,1.3f,length(v));
        // Soften the intersection with the barrier in the original contact
        // plane instead of slicing the mist along an opaque depth edge.
        float clearance=-dot(drift,normal);
        float2 gradient=-radius*float2(1.19f*dot(right.xz,normal),dot(up.xz,normal));
        return {f.vp*float4(point,1),uv,float4(opacity,clearance,gradient),water>.1f?6u:5u};
    }
    float lift=(.71f+4.39f*seed.w)*(.31f+.69f*magnitude);
    if(spark) {h0*=.51f; lift*=.72f; velocity*=1.8f;}
    // Closed form for gravity up to first ground contact, followed by one
    // inelastic rebound. After that, tangential velocity damps into a slide.
    constexpr float g=9.80665f;
    float landing=sqrt(lift*lift+2.f*g*h0),first=(lift+landing)/g;
    float rebound=landing*(.16f+.21f*random.y);
    float elapsed=max(t-first,0.f);
    float height=t<first?h0+t*(lift-.5f*g*t):max(elapsed*(rebound-.5f*g*elapsed),0.f);
    float2 drift=velocity*(min(t,first)+elapsed*.63f/(1.f+3.f*elapsed));
    drift+=side*(random.y-.5f)*(.33f+.27f*magnitude);
    float floor=dot(f.slide.zw,drift)+.012f;
    float3 center=start+float3(drift.x,height+floor,drift.y);
    float3 eye=f.eyeTime.xyz-center;
    constexpr float lifetime=float(FragmentLifetimeMs)/1000.f;
    float fade=smoothstep(.29f,1.3f,length(eye))*(1.f-smoothstep(lifetime-.5f,lifetime,t));
    if(spark) {
        // Dry grinding contact makes short, cooling streaks. A glancing rub
        // or a standing water film produces little visible incandescence.
        float life=.065f+random.z*.204f;
        fade*=smoothstep(.13f,.53f,magnitude)*(1.f-water)*(1.f-smoothstep(.014f,life,t));
        float3 speed=float3(velocity.x,lift-g*t+dot(f.slide.zw,velocity),velocity.y);
        float3 edge=cross(speed,eye);
        float3 point=center+uv.y*speed*.004f+uv.x*.0067f*edge*rsqrt(max(1e-6f,dot(edge,edge)));
        float3 radiance=mix(float3(3.f,.36f,.029f),float3(11.f,4.6f,.76f),saturate(1.f-t/life));
        return {f.vp*float4(point,1),uv,float4(fade,radiance),4u};
    }
    // The slivers tumble independently. Their projected area and highlight
    // follow the actual orientation, including an occasional specular flash.
    float spin=min(t,first+2.f*rebound/g);
    float azimuth=seed.y*tau+spin*(random.z-.5f)*42.f;
    float roll=(seed.w*tau+spin*(random.x-.5f)*78.f)*(1.f-smoothstep(first,first+2.f*rebound/g,t));
    float3 along=float3(cos(azimuth),0,sin(azimuth));
    float3 across=float3(-along.z*cos(roll),sin(roll),along.x*cos(roll));
    float width=(.009f+.066f*random.x*random.x)*(.51f+.69f*magnitude);
    float3 point=center+width*(along*uv.x*(1.f+uv.y*.49f)+across*(.24f+.62f*seed.z)*uv.y);
    float3 n=cross(along,across);
    float highlight=powr(saturate(abs(dot(n,normalize(normalize(eye)+f.sun.xyz)))),48.f);
    float3 chip=seed.x<.7f?float3(.009f,.013f,.021f):float3(.146f,.19f,.234f);
    chip*=.27f+.73f*abs(dot(n,f.sun.xyz));
    chip+=(.18f+1.85f*seed.w)*highlight*(1.f-.72f*water);
    fade*=smoothstep(.03f,.39f,magnitude);
    return {f.vp*float4(point,1),uv,float4(fade,chip),3u};
}
