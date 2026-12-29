// The large rock UVs are continuous across the twenty culling sectors of
// a ridge. The first coordinate indexes the basin, the second is elevation
// along the fall line. Use the same materials on the primary view and in
// the mirrors, with derivative filtering on the distant vegetation.
void bayRock(float3 p,float2 uv,texture2d<half> noise,texture2d<half> stone,
             texture2d<half> normalMap,thread float3& n,thread float3& base) {
    float band=floor(uv.x)-4.f;
    float2 slope=float2(fract(uv.x)*(4120.f+1910.f*band),(uv.y-.5f)*(287.f+51.f*band));
    float2 map=slope*float2(.0141f,.0058f);
    float3 fans=float3(noise.sample(wrapTex,map*.241f).rgb)-.5f;
    float3 scree=float3(noise.sample(wrapTex,map*.94f+fans.rg*.087f).bgr)-.5f;
    float3 grain=float3(noise.sample(wrapTex,map*4.1f).rbg)-.5f;
    float fine=1.f-smoothstep(.65f,4.f,length(fwidth(p)));
    grain*=.35f+.65f*fine;
    float ridge=clamp(fans.g*1.12f+scree.r*.92f+.41f*grain.g,-.49f,.49f);
    float2 strata=map*float2(.73f,1.45f)+.094f*fans.rg;
    float3 bed=float3(stone.sample(wrapTex,strata).rgb);
    float2 relief=float2(normalMap.sample(wrapTex,strata).xy)-.5f;
    float2 along=normalize(float2(-p.z,180.f-p.x));
    float slopeFactor=saturate(n.y+.23f*ridge);
    float treeLimit=1.f-smoothstep(57.f,178.f,p.y+ridge*56.f);
    float forest=smoothstep(.48f,.82f,slopeFactor+.33f*grain.b)*treeLimit;
    float meadow=smoothstep(.06f,.49f,ridge+.23f*grain.r+.14f);
    float3 pasture=mix(float3(.034f,.076f,.049f),float3(.179f,.183f,.071f),meadow);
    pasture*=1.f+.74f*grain.b+.42f*scree.g;
    float3 cliff=(bed*.81f+float3(.039f,.035f,.033f))*(.78f+.47f*scree.g);
    // Exposed cliff bands stay bare below cornices. Collect snow on
    // ledges and in the cooler gullies with a filtered irregular limit.
    float exposure=.29f*n.x+.16f*n.z;
    float snowline=p.y-244.f+73.f*ridge+22.f*grain.r+34.f*scree.b-49.f*exposure;
    float shelf=saturate(slopeFactor-.134f+.59f*scree.g+.172f*grain.g+.28f*exposure);
    float cover=smoothstep(-24.f,37.f,snowline);
    float snow=cover*smoothstep(.18f,.75f,shelf+.17f*cover);
    base=mix(cliff,pasture,forest)*clamp(.89f+.53f*ridge,.42f,1.22f);
    base=mix(base,float3(.479f,.571f,.684f)*(.92f+.36f*fans.r+.17f*scree.r),snow);
    float2 wall=along*(.34f*relief.x+.224f*scree.g+.48f*ridge);
    n=normalize(n+float3(wall.x,.29f*relief.y+.23f*grain.g,wall.y));
}

// Two independent wave trains and modulated capillary ripples. Filter
// short waves by their projected footprint before they can alias.
void seawater(float3 p,float seconds,float distance,texture2d<half> noise,
              thread float3& n,thread float3& base,thread float& rough) {
    float2 u=float2(p.x+.47f*p.z,p.z-.47f*p.x);
    float2 v=float2(p.x-.62f*p.z,p.z+.62f*p.x);
    float swell=dot(u,float2(.71f,.098f))+seconds*2.34f;
    float crossWave=dot(v,float2(.36f,-.89f))+seconds*2.9f;
    float2 wind=float2(noise.sample(wrapTex,.0026f*p.xz-seconds*.002f).gb);
    float2 rolls=float2(noise.sample(wrapTex,u*float2(.018f,.058f)+seconds*.009f).gb)-.5f;
    float2 wave=float2(noise.sample(wrapTex,v*float2(.034f,.016f)-seconds*.011f).bg)-.5f;
    float2 small=float2(noise.sample(wrapTex,u*.286f+seconds*.024f).gb)-.5f;
    float2 lines=cos(float2(swell,crossWave))*(1.f-smoothstep(.76f,3.9f,fwidth(float2(swell,crossWave))));
    float chop=1.f-smoothstep(.4f,1.7f,length(fwidth(p.xz)));
    float2 slope=rolls*.255f+wave*.17f+lines*.047f+chop*small*.103f;
    slope*=mix(.47f,1.16f,wind.g)*mix(1.f,.26f,smoothstep(82.f,680.f,distance));
    n=normalize(float3(slope.x,1.f,slope.y));
    float edge=21.f+p.x-2.15f*sin(p.z*.048f)-1.3f*sin(p.z*.117f);
    float shoal=smoothstep(-77.f,-13.f,edge+wind.r*8.f+3.f*lines.x);
    base=mix(float3(.008f,.053f,.086f),float3(.021f,.247f,.202f),shoal*.88f+wind.g*.12f);
    float surf=1.f-smoothstep(1.1f,5.9f,abs(edge+10.f+1.83f*lines.x+.94f*rolls.r));
    float flecks=smoothstep(.57f,.82f,wind.g+.43f*wave.r+.23f*lines.y+.28f*small.y);
    float foam=saturate(.65f*surf+.26f*flecks*chop);
    base=mix(base,float3(.6f,.73f,.76f),foam);
    rough=.164f+.055f*wind.g+.31f*foam;
}
