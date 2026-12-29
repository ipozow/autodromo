// Evaluate the same installation in the main view, inset and mirrors.
// A tile is a conservative list. The cone, finite source size and
// squared distance operate in world metres, independently of camera.
float3 trackLighting(float3 p,float3 n,float3 v,float nv,float rough,float variance,
                     float3 diffuse,float3 f0,device const CircuitLights& lights) {
    float2 tile=(p.xz-lights.domain.xy)*lights.domain.z;
    if(any(tile<0.f) || any(tile>=float(LightingSide))) return 0.f;
    uint2 xy=uint2(tile);
    LightingTile block=lights.tiles[xy.x+xy.y*LightingSide];
    float3 sum=0.f;
    for(uint i=0;i<block.count;++i) {
        device const TrackLamp& lamp=lights.lamps[lights.links[block.first+i]];
        float3 delta=lamp.position.xyz-p;
        float rr=dot(delta,delta);
        if(rr>=lamp.position.w || dot(n,delta)<=0.f) continue;
        float inverse=rsqrt(max(.0001f,rr));
        float3 l=delta*inverse;
        float aim=dot(-l,lamp.axis.xyz);
        if(aim<=lamp.axis.w) continue;
        float cone=smoothstep(lamp.axis.w,.884f,aim);
        float edge=1.f-rr/lamp.position.w;
        float nl=saturate(dot(l,n));
        float3 energy=lamp.power.xyz*(nl*cone*edge*edge/(.53f+rr));
        // Broaden the specular lobe by the solid angle of the LED bank.
        // The integrated highlight stays finite on glass and wet asphalt.
        float3 h=normalize(v+l);
        float3 F=fresnel(f0,saturate(dot(v,h)));
        float spread=min(.32f,.36f*lamp.power.w*inverse);
        float spec=ggx(saturate(dot(h,n)),nl,nv,rough,variance+spread*spread);
        sum+=energy*((1.f-F)*diffuse+spec*F);
    }
    return sum;
}
