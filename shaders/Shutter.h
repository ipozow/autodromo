// A velocity vector approximates straight travel but cuts across the rim
// on a fast wheel. Invert its projected plane once, then integrate along
// an arc. Only opaque spinning parts share a tag. A stationary caliper,
// bodywork, glass, road and other cars cannot leak into that arc.
float3 spinExposure(texture2d<half> image,float3 original,float2 uv,float2 size,
                    float tag,constant WheelExposure& arcs) {
    float wheel=round(tag);
    if(abs(tag-wheel)>.17f || wheel<2.f || wheel>=2.f+4.f*(1+RivalCapacity)) return original;
    constant WheelArc& arc=arcs.items[uint(wheel)-2];
    if(arc.step.w<=0.f) return original;
    float2 a=arc.centerY.zw,b=arc.zDepth.xy,w=arc.zDepth.zw;
    float2 delta=uv*size-arc.centerY.xy;
    float2 u=a-w.x*delta,v=b-w.y*delta;
    float determinant=u.x*v.y-u.y*v.x;
    if(abs(determinant)<1.f) return original;
    float2 q=float2(delta.x*v.y-delta.y*v.x,delta.y*u.x-delta.x*u.y)/determinant;
    if(dot(q,q)>.147f) return original;
    float swept=arc.step.z*length(a*q.y-b*q.x);
    float gain=arc.step.w*smoothstep(.86f,3.3f,swept);
    if(gain==0.f) return original;
    float3 sum=original;
    float weights=1;
    float2 forward=q,back=q;
    for(uint i=1;i<=WheelSamples;++i) {
        forward=forward*arc.step.x+float2(-forward.y,forward.x)*arc.step.y;
        back=back*arc.step.x+float2(back.y,-back.x)*arc.step.y;
        float taper=1.f-.267f*float(i*i)/float(WheelSamples*WheelSamples);
        for(uint j=0;j<2;++j) {
            float2 point=j?forward:back;
            float2 dest=(arc.centerY.xy+(a*point.x+b*point.y)/(1.f+dot(point,w)))/size;
            half4 tap=image.sample(clampTex,dest,level(0));
            float weight=taper*(1.f-smoothstep(.08f,.66f,abs(float(tap.a)-wheel)));
            sum+=weight*float3(tap.rgb);
            weights+=weight;
        }
    }
    return mix(original,sum/weights,gain*smoothstep(1.f,5.f,weights));
}
