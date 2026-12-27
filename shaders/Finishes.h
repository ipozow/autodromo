// Folded guardrail. U runs from one end of a four-station strip to the
// other. Use local metres for the fastener dimensions and world coordinates
// for oxidation so that grime does not repeat at the panel joints.
void railFinish(float2 uv,float3 p,float rain,texture2d<half> noise,
                thread float3& n,thread float3& base,thread float& rough,
                thread float& metal,thread float& occlusion) {
    constexpr float step=1.6f;
    float2 pixel=fwidth(uv)*float2(step,1);
    float footprint=max(.0005f,max(pixel.x,pixel.y));
    float close=1.f-smoothstep(.025f,.11f,footprint);
    float seam=(fract(.25f*uv.x+.5f)-.5f)*4.f*step;
    float join=1.f-smoothstep(.002f,.012f+.42f*pixel.x,abs(seam));
    float lip=1.f-smoothstep(.014f,.033f+.38f*pixel.x,abs(seam));
    float2 bolt=float2(abs(seam)-.116f,uv.y);
    if(abs(seam)>step) bolt.x=seam-sign(seam)*(2.f*step);
    float radius=length(bolt);
    float stud=1.f-smoothstep(.014f,.020f+.45f*footprint,radius);
    float seal=1.f-smoothstep(.021f,.028f+.45f*footprint,radius);
    float3 tangent=normalize(cross(n,float3(0,1,0)));
    float3 bitangent=cross(tangent,n);
    float2 spot=p.xz*.079f+p.y*float2(.13f,.52f);
    float3 patina=float3(noise.sample(wrapTex,spot).rgb)-.5f;
    float brush=float(noise.sample(wrapTex,float2(uv.x*.75f,uv.y*1.26f+p.y*.23f)).g)-.5f;
    float2 slope=bolt*float2(abs(seam)>step?1.f:sign(seam),1.f)*(stud*36.f);
    slope+=float2(.24f*sign(seam)*lip,.22f*brush)+.081f*patina.rb;
    n=normalize(n+close*(slope.x*tangent+slope.y*bitangent));
    float valley=smoothstep(.038f,.155f,abs(uv.y));
    float stain=saturate(.39f+.87f*patina.g+.31f*patina.r);
    float coat=(1.f-.22f*stain+.18f*patina.b)*(1.f+close*(.32f*brush-.54f*join));
    base*=coat*mix(float3(1),float3(.98f,.911f,.825f),stain);
    base=mix(base,float3(.502f,.528f,.543f),stud*close);
    occlusion*=1.f-.37f*valley-.44f*close*(seal-stud);
    metal=.81f-.32f*stain;
    rough=.31f+.254f*stain-.135f*rain-.098f*stud*close;
}

// Keep finish coordinates fixed to each moving component. A bounded
// normal gradient retains fabric texture without glittering at half scale.
bool fabric(uint mat) {return mat==Braid || mat==Nappa || mat==Suede;}
void cabinFinish(uint mat,uint node,float2 uv,float3 p,constant FrameData& f,texture2d<half> noise,
                 thread float3& n,thread float3& base,thread float& rough,thread float& metal,
                 thread float& sheen) {
    float3 grain=float3(noise.sample(wrapTex,uv*1.26f).rgb)-.5f;
    float footprint=max(length(dfdx(uv)),length(dfdy(uv)));
    float2 micro=grain.xy;
    if(mat==Anodized) {
        float brush=float(noise.sample(wrapTex,uv*float2(.12f,6.92f)).r)-.5f;
        base*=.951f+.131f*brush;
        rough=.351f+.067f*brush;
        metal=.74f;
        micro=float2(grain.y*.047f,brush*.131f);
    } else if(mat==Nappa) {
        // Keep the rows of holes distinct from the fine, irregular hide.
        float2 cell=uv*float(HidePeriodsPerMeter);
        cell.x+=.5f*fmod(floor(cell.y),2.f);
        float2 perforation=fract(cell)-.5f;
        float diameter=length(perforation);
        float fade=1-smoothstep(.00148f,.0043f,footprint);
        float hole=fade*(1-smoothstep(.070f,.158f,diameter));
        float lip=fade*(1-smoothstep(.021f,.068f,abs(diameter-.167f)));
        bool glove=node>=ForeLeft && node<=ThumbRight;
        base*=1-.78f*hole+.173f*lip+(glove?.17f:.26f)*grain.r;
        float2 pore=float2(noise.sample(wrapTex,uv*(glove?1.72f:1.03f)).rb)-.5f;
        float patch=(.22f*grain.y+.27f*grain.b+.51f*pore.x);
        rough=.548f+(glove?.142f:.201f)*patch+.12f*hole;
        base*=.997f+.108f*patch;
        micro=grain.rb*(glove?.158f:.223f)+pore*.116f+lip*perforation*.65f;
        sheen=.082f;
    } else if(mat==Braid) {
        // Elastic knit. Lines bow with tension and alternate as one thread
        // passes over the other. Each frequency fades at its own footprint.
        float2 cloth=float2(uv.x+.45f*uv.y,uv.y-.45f*uv.x);
        float3 twist=float3(noise.sample(wrapTex,cloth*float2(.92f,.49f)).gba)-.5f;
        float2 q=cloth*float2(4260.f,5340.f)+twist.xy*2.04f;
        float2 rib=sin(q),pass=cos(q);
        float visible=1.f-smoothstep(.00021f,.00073f,footprint);
        float knit=rib.x*(rib.y*.61f+.39f);
        float wear=twist.x+.38f*twist.z;
        float fiber=grain.r*.287f+twist.y*.16f+wear*.208f;
        base*=.95f+fiber+knit*.208f*visible;
        rough=.794f+.073f*grain.g-.083f*wear;
        micro=grain.rb*.149f+visible*.127f*pass*rib.yx+float2(wear*.092f,.064f*twist.y);
        sheen=.189f;
    } else {
        float nap=float(noise.sample(wrapTex,uv*.327f).b)-.5f;
        base*=1.02f+.36f*nap+.35f*grain.y;
        rough=.87f;
        sheen=.224f+.083f*nap;
        micro=grain.rb*.222f;
    }
    float3 slope=(f.model[node]*float4(finishProjection(node)*micro,0)).xyz;
    if(node==Steering && (mat==Nappa || mat==Suede)) {
        float4x4 wheel=f.model[Steering];
        float3 axis=wheel[2].xyz+wheel[1].xyz*f.column.w;
        float3 ray=p-(wheel*float4(f.column.xyz,1)).xyz;
        // The normal rotates around the tube. Its two grain slopes
        // follow the ring and its cross section through steering lock.
        float3 tangent=cross(axis,ray);
        tangent*=rsqrt(max(.0001f,length_squared(tangent)));
        slope=micro.x*tangent+micro.y*cross(n,tangent);
    }
    n=normalize(n+slope-n*dot(n,slope));
}
// A two-over, two-under layup underneath the resin of the wheel.
void twill(float2 uv,float3 V,constant FrameData& f,thread float3& base,thread float& rough) {
    float2 texel=uv*298.f;
    float2 dx=dfdx(texel),dy=dfdy(texel);
    float2 mask=float2(dx.x-dx.y,dy.x-dy.y);
    float2 weave=texel*(tau*.25f);
    float major=weave.x-weave.y;
    float visibility=saturate(1.f-.092f*length_squared(mask))*
                     (1.f-smoothstep(1.51f,2.16f,max(abs(mask.x),abs(mask.y))));
    float coverage=max(length(dx),length(dy));
    float fine=1.f-smoothstep(.19f,.51f,coverage);
    float crossfade=1.f-smoothstep(.31f,.78f,coverage);
    // 2x2 twill. The first four terms of the two-dimensional weave
    // spectrum capture the long ridge and both over-under intersections.
    float oblique=cos(major-pi*.25f);
    float join=cos(weave.x+3*weave.y-pi*.25f)+cos(3*weave.x+weave.y+pi*.25f);
    float peak=cos(3*major+pi*.25f);
    float link=visibility*.567f*oblique+crossfade*(.048f*peak-.153f*join);
    float weft=saturate(.5f+link);
    float4x4 frame=f.model[Steering];
    float3 x=frame[0].xyz;
    float3 y=normalize(frame[1].xyz-f.column.w*frame[2].xyz);
    // Approximate the broad upper-cabin lobe. Its projection onto the two
    // fibre axes exchanges warp and weft brightness as the driver turns.
    float3 light=normalize(V+.8f*f.model[Body][1].xyz+.45f*f.model[Body][2].xyz);
    float2 halfAngle=float2(dot(x,light),dot(y,light));
    float2 lobe=1.f/(1.f+12.f*halfAngle*halfAngle);
    float balance=(weft-.5f)*(lobe.y-lobe.x);
    float2 xy=cos(tau*texel);
    float height=mix(xy.y,xy.x,weft);
    base*=1.f+.62f*balance-.105f*fine*height;
    rough=.32f-.024f*balance;
}
// Wear is patchy along the contact rails. A buckled bonnet can be heavily
// deformed without stripping all the paint from the top of the car.
float2 paintWear(float3 p,float force) {
    float side=smoothstep(.62f,.91f,abs(p.x))*(1.f-smoothstep(1.57f,2.17f,abs(p.z)));
    float along=mix(p.x+.13f*p.z,p.z+.173f*p.x,side);
    float roll=adNoise(p.xz*1.83f);
    float y=p.y+.054f*(roll-.5f)+.008f*along;
    float2 uv=float2(along,y);
    float dent=adNoise(uv*float2(3.5f,13.f));
    float scratch=adNoise(uv*float2(9.f,322.f));
    float chip=adNoise(uv*float2(107.f,82.f));
    float thickness=mix(.028f,.159f,force)*(.66f+.65f*dent);
    float band=min(abs(y-.531f),abs(y-.25f)*1.64f);
    float contact=1.f-smoothstep(.014f,.025f+thickness,band);
    float chips=smoothstep(.54f,.79f,chip+.12f*dent);
    float bare=smoothstep(.4f,.74f,.58f*scratch+.18f*chip+.35f*dent);
    float veil=smoothstep(.31f,.61f,.75f*dent+.25f*roll);
    // A few chips on exposed ridges and a faint haze around the deep cuts.
    float ridge=smoothstep(.47f,.58f,roll)*smoothstep(.58f,.71f,dent);
    float abrasion=.12f*force*veil+.87f*contact*(.34f*veil+.66f*bare)+.48f*chips*ridge;
    float cut=saturate(1.53f*bare+.32f*chip-.68f);
    return float2(saturate(abrasion)*smoothstep(.025f,.68f,force),cut);
}
// Debris from each failing tyre sticks to its own arch and the sill just
// behind it. Work in metres on the displaced panel and fade below one pixel.
float tyreDeposit(float3 p,constant FrameData& f) {
    float3 span=fwidth(p);
    return tyreResidue(p,f.tyres,max(max(span.x,span.y),span.z));
}
constant float3 wornRubber=float3(.013f,.012f,.011f);
float3 wornPrimer(float depth) {
    return mix(float3(.016f,.018f,.022f),float3(.258f,.257f,.249f),depth);
}
void collisionFinish(float3 world,float3 p,float force,uint mat,texture2d<half> noise,
                     thread float3& n,thread float3& base,
                     thread float& rough,thread float& metal) {
    float3 geometric=cross(dfdx(world),dfdy(world));
    geometric*=rsqrt(max(1e-18f,length_squared(geometric)));
    if(dot(geometric,n)<0.f) geometric=-geometric;
    float2 coord=float2(p.z+.71f*p.x,p.y+.026f*sin(12.f*p.z));
    float4 scuff=float4(noise.sample(wrapTex,coord*float2(.042f,1.34f)));
    float2 wear=paintWear(p,force);
    float abrasion=wear.x;
    n=normalize(mix(n,geometric,min(.63f,force))+
               (float3(scuff.xyz)-.5f)*.42f*abrasion);
    float3 primer=wornPrimer(wear.y);
    base=mix(base,primer,abrasion);
    rough=mix(rough,.71f,abrasion);
    metal=mix(metal,.15f,abrasion);
    if(isLamp(mat)) base*=1-.73f*force;
}
