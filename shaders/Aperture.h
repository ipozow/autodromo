#include "render/Optics.h"

// Equal-area pupil samples. Shutter times alternate between the inner
// and outer rings, avoiding a second convolution of panning backgrounds.
constant float2 pupil[]={
    float2(0.18708f,0.00000f),
    float2(-0.22189f,0.20327f),
    float2(0.03342f,-0.38078f),
    float2(0.27323f,0.35638f),
    float2(-0.49942f,-0.08834f),
    float2(0.47188f,-0.30017f),
    float2(-0.15755f,0.58610f),
    float2(-0.30008f,-0.57779f),
    float2(0.65040f,0.23753f),
    float2(-0.67610f,0.27908f),
    float2(0.32572f,-0.69604f),
    float2(0.24057f,0.76697f),
    float2(-0.72475f,-0.42001f),
    float2(0.84989f,-0.18685f),
    float2(-0.51850f,0.73752f),
    float2(-0.11975f,-0.92412f),
    float2(0.73497f,0.61944f),
    float2(-0.98882f,0.04089f)
};
float3 apertureSample(texture2d<half> source,depth2d<float> depth,constant FrameData& f,
                      float2 uv,float2 step,float3 centre,float coc,float2 motion) {
    constexpr sampler nearest(coord::normalized,filter::nearest,address::clamp_to_edge);
    float radius=abs(coc);
    float3 sum=centre;
    float total=1.f;
    float2 exposure=motion/f.sizes.zw*min(1.f,25.f/max(.001f,length(motion)));
    float rate=1.f/max(.4f,radius);
    // A focused car must not bleed into the far background or cast a
    // false dark border onto the sky. Near layers can spread across a
    // farther receiver only as far as their own circle of confusion.
    for(int i=0;i<18;++i) {
        float time=fract(.061f+.38197f*i)-.5f;
        float2 xy=uv+pupil[i]*radius*step+exposure*time;
        float other=defocus(depth.sample(nearest,xy,level(0)),f.contactLens,f.focusLens);
        float match=1.f-smoothstep(.45f,1.14f,abs(other-coc)*rate);
        if(coc>0.f && other<coc) match=max(match,.39f);
        float3 c=float3(source.sample(clampTex,xy,level(0)).rgb);
        sum+=match*c;
        total+=match;
    }
    return mix(centre,sum/total,smoothstep(.62f,1.48f,radius));
}

// During a paused photograph, integrate primary rays in linear HDR before
// bloom and the camera response. Resolve contact occlusion at each depth
// sample, so it cannot imprint a sharp contour on an out-of-focus surface.
kernel void accumulateLens(texture2d<half,access::read> image [[texture(0)]],
                           texture2d<half,access::read_write> film [[texture(1)]],
                           depth2d<float> depth [[texture(2)]],
                           constant FrameData& frame [[buffer(1)]],
                           uint2 pixel [[thread_position_in_grid]]) {
    float2 step=1.f/frame.sizes.xy;
    float2 uv=(float2(pixel)+.5f)*step;
    float3 value=float3(image.read(pixel).rgb)*nearbyShade(depth,uv,step,frame.contactLens);
    float n=-frame.focusLens.z;
    if(n>1.f) value=mix(float3(film.read(pixel).rgb),value,1.f/n);
    film.write(half4(half3(value),1),pixel);
}
