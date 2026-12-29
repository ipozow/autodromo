// The hemisphere is parameterised by azimuth and a warped elevation.
// Concentrate samples in the first few degrees, where a driver's view
// intersects the cloud layer at a shallow angle. No previous frame or
// motion history is needed after a cut, a pause or a backwards seek.
float cloudVolume(float3 p,texture3d<half> field) {
    constexpr sampler cells(coord::normalized,address::repeat,filter::linear);
    return float(field.sample(cells,p,level(0)).r);
}
float3 daylightDirection(constant FrameData& f) {
    float height=f.climate.w-2.f;
    float2 azimuth=normalize(f.sun.xz)*(height<-.11f?-1.f:1.f);
    float2 axis=azimuth*sqrt(saturate(1.f-height*height));
    return float3(axis.x,height,axis.y);
}
float3 clearSky(float3 ray,float3 sun,constant FrameData& f) {
    float elevation=f.climate.w-2.f;
    float cosine=dot(ray,sun);
    float sunward=saturate(cosine);
    float low=exp2(-7.9f*ray.y);
    float solar=smoothstep(-.18f,.17f,elevation);
    float sunset=1.f-smoothstep(.014f,.385f,abs(elevation));
    // Component-wise scattering through a longer air column near the
    // horizon. Use the same incident energy as the ground receivers.
    float path=rsqrt(ray.y*ray.y+.023f);
    float3 air=1.f-exp(-float3(.063f,.121f,.237f)*path);
    float phase=.88f+.34f*cosine*cosine;
    float3 sky=f.sky.rgb*mix(float3(.113f,.166f,.265f)*phase,float3(.86f,.673f,.655f),air);
    sky=mix(sky,f.sky.rgb*float3(.79f,.682f,.615f),solar*low*.51f);
    float3 glow=float3(.248f,.113f,.026f)*sunset*(.37f+2.04f*powr(sunward,4.f));
    glow+=float3(.062f,.023f,.019f)*sunset*powr(sunward,24.f);
    // An illuminated strip below the shadow of the Earth remains warm
    // even after the directional light has vanished from the road.
    float band=exp2(-43.f*(ray.y-.089f)*(ray.y-.089f));
    sky+=glow*(.31f*low+.69f*band)*smoothstep(-.187f,.046f,elevation);
    sky+=float3(.019f,.006f,.012f)*band*sunset*(1.f-solar);
    sky+=float3(.011f,.011f,.018f)*sunset*exp2(-3.37f*ray.y)*(1.f-sunward);
    float mie=1.f/(1.f+109.f*(1.f-sunward));
    sky+=f.direct.rgb*solar*(.016f+.31f*mie)*mie;
    // Warm urban light scattered into the low atmosphere.
    float urban=.518f+.31f*sin(ray.x*11.f+ray.z*5.1f)+.128f*cos(ray.z*16.7f);
    sky+=float3(.0055f,.00281f,.00131f)*urban*f.climate.z*exp2(-9.4f*ray.y);
    sky+=f.sky.rgb*.16f*powr(saturate(-cosine),9.f)*f.climate.z;
    return sky;
}

constant float2 vaporVelocity=float2(.00149f,.000531f);
constant float vaporScale=.000145f;
float3 throughShell(float3 ray) {return ray*rsqrt(ray.y*ray.y+.0024f);}
float3 shellStep(float3 slope) {return slope*.107f+float3(.012f,0,.008f);}
float cloudBase(constant FrameData& f) {return mix(.543f,.181f,f.climate.y)+.038f*f.climate.z;}
float vapor(float3 q,texture3d<half> field,float t,float threshold,float detail) {
    float bulk=cloudVolume(q,field);
    float shape=smoothstep(0.f,.19f,t)*(1.f-smoothstep(.44f,1.f,t));
    float edge=threshold+.211f*(1.f-shape);
    if(bulk+(1.f-bulk)*detail<edge) return 0.f;
    // Integer repetition is essential at the edge of the shadow map.
    float grain=cloudVolume(q.zxy*5.f+.113f,field);
    return saturate((mix(bulk,grain,detail)-edge)*7.4f);
}

// One periodic field covers the entire circuit. Move the sampling point
// with the wind instead of snapping the field to a moving light frustum.
kernel void trackClouds(uint2 pixel [[thread_position_in_grid]],
                        constant FrameData& f [[buffer(1)]],
                        texture3d<half> field [[texture(1)]],
                        texture2d<half,access::write> out [[texture(2)]]) {
    float2 uv=(float2(pixel)+.5f)/float2(out.get_width(),out.get_height());
    float3 slope=throughShell(f.sun.xyz);
    float3 p=float3(uv.x,0,uv.y)+slope*.170f;
    float3 step=shellStep(slope);
    float detail=.086f+smoothstep(.09f,.32f,f.sun.y)*.243f;
    float depth=0.f;
    for(int i=0;i<12;++i) {
        float t=(float(i)+.5f)/12.f;
        depth+=vapor(p+step*t,field,t,cloudBase(f),detail);
    }
    float transmittance=exp2(-depth*(8.9f/12.f)/(.32f+.68f*f.sun.y));
    out.write(half4(half(transmittance)),pixel);
}
float projectedSun(float3 p,constant FrameData& f,texture2d<half> shadow) {
    if(!cloudShadows(f.climate)) return 1.f;
    constexpr sampler periodic(coord::normalized,address::repeat,filter::linear);
    float2 uv=p.xz*vaporScale+vaporVelocity*f.eyeTime.w;
    float through=float(shadow.sample(periodic,uv,level(0)).r);
    float attenuation=smoothstep(.029f,.237f,f.sun.y)*(1.f-smoothstep(.62f,.94f,f.climate.y));
    return 1.f-.681f*(1.f-through)*attenuation;
}

kernel void integrateSky(uint2 pixel [[thread_position_in_grid]],
                         constant FrameData& f [[buffer(1)]],
                         texture2d<half> daylight [[texture(0)]],
                         texture3d<half> field [[texture(1)]],
                         texture2d<half,access::write> out [[texture(2)]]) {
    float2 uv=(float2(pixel)+.5f)/float2(out.get_width(),out.get_height());
    float root=.5f*(sqrt(8.f*uv.y+1.f)-1.f);
    float elevation=root*root;
    float pitch=elevation*(pi*.5f);
    bool moving=f.climate.w>0.f;
    float wide=2.f*uv.x-1.f;
    // The rational warp is invertible at the seam and allocates about
    // half the azimuth samples to the front 100 degrees of a cycle.
    float angle=moving?wide*.393f/(1.f-.607f*abs(wide))+f.sky.w*2.f:wide;
    float az=angle*pi;
    float3 ray=float3(cos(az)*cos(pitch),sin(pitch),sin(az)*cos(pitch));
    float3 fog=fogLight(ray,f);
    float horizon=smoothstep(.008f,.182f+.23f*f.climate.y,ray.y);
    if(!horizon) {out.write(half4(half3(fog),1.h),pixel);return;}
    float cover=f.climate.y;
    float3 sun=moving?daylightDirection(f):f.sun.xyz;
    float3 clear=moving?clearSky(ray,sun,f):
        float3(daylight.sample(skySampler,float2(uv.x+f.sky.w,1.f-elevation),level(0)).rgb);
    float3 air=mix(clear,f.sky.rgb*.337f,cover*cover);

    // Convective layer from 1.17 to 1.91 km above the circuit, drifting
    // about 11 m/s. The denominator includes curvature at grazing angles.
    float3 slope=throughShell(ray);
    float3 p=float3(f.eyeTime.x,0,f.eyeTime.z)*vaporScale;
    p+=slope*.170f;
    p.xz+=f.eyeTime.w*vaporVelocity;
    float3 step=shellStep(slope);
    float threshold=cloudBase(f);
    // A thin, sheared cirrus layer above the convective deck. The
    // wind is faster aloft and the filaments stretch along the flow.
    float3 jet=float3(slope.x*.157f,.354f,slope.z*.75f+slope.x*.36f);
    jet.xz+=float2(.00172f,.002f)*f.eyeTime.w;
    float ice=cloudVolume(jet,field);
    float gauze=cloudVolume(jet*4.22f-.132f,field);
    float veil=smoothstep(.527f,.81f,.67f*ice+.33f*gauze)*(.41f-.27f*f.climate.z)*(1.f-cover);
    float sunDot=saturate(dot(ray,f.sun.xyz));
    float phase=.087f+.395f*powr(sunDot,9.f)+.62f*powr(sunDot,81.f);
    float3 direct=f.direct.rgb*phase;
    float alt=f.climate.w-2.f;
    float warm=moving?(1.f-smoothstep(.035f,.34f,abs(alt)))*smoothstep(-.186f,.075f,alt):0.f;
    direct+=float3(.174f,.052f,.013f)*warm*(.4f+powr(saturate(dot(ray,sun)),5.f));
    air=mix(air,f.sky.rgb*.39f+direct*.69f,veil);
    // The shell is oblique near the horizon. Filter the fine octave
    // against ray step length and decorrelate the sampling phase so
    // successive quadrature planes do not form horizontal bands.
    float jitter=cloudVolume(p.zxy*3.95f,field);
    float detail=.086f+smoothstep(.09f,.32f,ray.y)*.243f;
    // Sampling distance is longest at the horizon. The zenith and
    // dense rain deck need fewer steps for the same spatial coverage.
    float samples=mix(17.f,8.f,smoothstep(.175f,.76f,ray.y));
    float steps=mix(samples,9.f,smoothstep(.55f,1.f,cover));
    float thickness=8.9f/(steps*(.32f+.68f*ray.y));
    float3 sum=0;
    float T=1.f;
    for(int i=0;float(i)<steps && T>.007f;++i) {
        float t=(float(i)+.25f+.5f*jitter)/steps;
        float3 q=p+step*t;
        float density=vapor(q,field,t,threshold,detail);
        if(density<=.002f) continue;
        float incoming=cloudVolume(q+f.sun.xyz*.047f,field);
        float upper=cover>=.81f?incoming:mix(cloudVolume(q+f.sun.xyz*.109f,field),
                                            incoming,smoothstep(.55f,.81f,cover));
        float column=max(0.f,incoming-threshold-.039f)*1.32f+max(0.f,upper-threshold)*.77f;
        float shade=exp2(-column*4.59f);
        float scatter=.21f+.79f*shade;
        float rim=1.f+.82f*(1.f-density)*(1.f-density);
        float3 multiple=f.sky.rgb*((.077f+.247f*t+.19f*shade)*(1.f-.126f*cover));
        multiple+=f.sky.rgb*(cover*.068f+.059f*f.climate.z);
        float3 inside=multiple+direct*scatter*rim;
        float opacity=1.f-exp2(-density*thickness);
        sum+=T*opacity*inside;
        T*=1.f-opacity;
    }
    float3 sky=mix(fog,sum+T*air,horizon);
    out.write(half4(half3(sky),half(T*(1.f-veil))),pixel);
}

// The solar disc and stars are much smaller than a cloud texel. Resolve
// at the final angular footprint, attenuated by the same integrated sky.
float3 celestial(float3 dir,float transmission,constant FrameData& f) {
    float radial=length(dir-f.sun.xyz);
    float pixel=max(fwidth(radial)*.5f,.00001f);
    float sunDot=saturate(dot(dir,f.sun.xyz));
    float moon=smoothstep(.49f,.97f,f.climate.z);
    float core=1.f-smoothstep(.00465f-pixel,.00465f+pixel,radial);
    float glow=powr(sunDot,650.f)*.19f+powr(sunDot,9600.f)*.37f;
    float disk=core*(1.f-moon)/6.80e-5f;
    if(moon>.001f && radial<.038f) {
        float albedo=.61f+.47f*adNoise(dir.xz*593.f)+.23f*adNoise(dir.xz*1377.f);
        disk+=moon*albedo*7.94f*(1.f-smoothstep(.0075f-pixel,.0075f+pixel,radial));
    }
    float3 light=f.direct.xyz*(glow+disk*(1.f-smoothstep(0.f,.38f,f.climate.y)))*
                 smoothstep(-.11f,.006f,dir.y);
    if(f.climate.z>.12f) {
        float2 grid=dir.xz/(1.f+max(0.f,dir.y))*294.f;
        float2 cell=floor(grid);
        float2 delta=fract(grid)-.5f;
        float bright=adHash(cell);
        float2 seed=float2(adHash(cell+.81f),adHash(cell+3.47f));
        delta-=(seed-.5f)*.59f;
        float size=clamp(.52f*length(fwidth(grid)),.082f,.186f);
        float star=1.f-smoothstep(.05f*size,size,length(delta));
        star*=smoothstep(.958f,1.f,bright)*smoothstep(.07f,.26f,dir.y)*f.climate.z;
        float3 tint=mix(float3(.168f,.138f,.091f),float3(.083f,.117f,.213f),seed.x);
        light+=tint*star*.11f/size;
    }
    return light*transmission;
}
