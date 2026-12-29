// Integrate visible horizon pairs on a small disc. In reciprocal depth
// space an unbroken plane has equal and opposite slopes even at grazing
// angles, so it contributes zero. Never mix depths across a silhouette.
inline float horizonPair(depth2d<float> scene, float2 uv, float2 texel, float2 ray,
                         float center, float focal, float inverseRange) {
    constexpr sampler point(coord::normalized,filter::nearest,address::clamp_to_edge);
    float2 offset=ray*texel;
    float2 sample=float2(scene.sample(point,uv+offset,level(0)),
                         scene.sample(point,uv-offset,level(0)));
    float2 delta=(sample-center);
    float2 slope=delta*(focal*rsqrt(dot(ray,ray)));
    float2 sine=slope*rsqrt(1.f+slope*slope);
    float edge=max(abs(delta.x),abs(delta.y))*inverseRange;
    return max(0.f,sine.x+sine.y-.055f)*saturate(1.f-edge*edge);
}
inline float nearbyShade(depth2d<float> scene, float2 at, float2 step, float4 lens) {
    constexpr sampler point(coord::normalized,filter::nearest,address::clamp_to_edge);
    float2 uv=(floor(at/step)+.5f)*step;
    float center=scene.sample(point,uv,level(0));
    float inverseZ=(center+lens.x)/lens.y;
    float pixels=lens.z*inverseZ;
    if(pixels<9.f || center<=0.f) return 1.f;
    float extent=clamp(.245f*pixels,4.f,23.f);
    // Distances on the same depth ray are in metres. Limit the support
    // on wide shots and in the cockpit where one pixel spans millimetres.
    float range=min(.59f,.087f+1.93f*extent/pixels);
    float focal=lens.z/(center+lens.x);
    float multiplier=1.f/(range*inverseZ*(center+lens.x));
    float r=round(extent*.30f),d=max(1.f,round(extent*.215f));
    float inner=horizonPair(scene,uv,step,float2(r,0),center,focal,multiplier)
               +horizonPair(scene,uv,step,float2(0,r),center,focal,multiplier)
               +horizonPair(scene,uv,step,float2(d,d),center,focal,multiplier)
               +horizonPair(scene,uv,step,float2(d,-d),center,focal,multiplier);
    float2 v=round(extent*float2(.92388f,.38268f));
    float outer=horizonPair(scene,uv,step,v,center,focal,multiplier)
               +horizonPair(scene,uv,step,v.yx,center,focal,multiplier)
               +horizonPair(scene,uv,step,float2(v.x,-v.y),center,focal,multiplier)
               +horizonPair(scene,uv,step,float2(-v.y,v.x),center,focal,multiplier);
    float amount=(inner*.087f+outer*.068f)*smoothstep(9.f,32.f,pixels);
    return 1.f-lens.w*min(.55f,amount);
}
