// A small photographic stage, independent of the circuit and time of day.
// The floor and the virtual car share a plane at y = 0, so reflections
// have the correct perspective as the player turns the camera.
struct StudioSample {
    float4 clip [[position]];
    float3 p,n;
    float2 uv;
    half4 paint;
    uint material [[flat]];
    uint reflected [[flat]];
};
vertex StudioSample studioVertex(uint id [[vertex_id]],uint mirror [[instance_id]],
                                  device const Vertex* vertices [[buffer(0)]],
                                  constant FrameData& f [[buffer(1)]]) {
    Vertex v=vertices[id];
    float4x4 model=f.model[v.tag>>16];
    float4 p=model*float4(float3(v.position),1);
    float3 n=(model*float4(float3(v.normal),0)).xyz;
    float4 clip=f.vp*float4(p.x,mirror?-p.y:p.y,p.z,1);
    if((v.tag>>16)>=Helmet) clip=float4(0,0,-1,1);
    return {clip,p.xyz,n,v.uv,
            half4(half3(unpackColor(v.rgb)),half(v.rgb>>24)/255.h),v.tag&65535,mirror};
}

float grain(float2 xy) {
    float3 p=fract(xy.xyx*float3(.1031f,.1030f,.0973f));
    p+=dot(p,p.yzx+33.33f);
    return fract((p.x+p.y)*p.z);
}
float3 studioFloor(float3 eye,float3 ray,float2 pixel) {
    // Smooth, curved cyclorama. Directional falloff keeps the far edge
    // independent of the viewport's focal length and asymmetrical crop.
    float h=ray.y;
    float glow=exp2(-118.f*(h+.098f)*(h+.098f));
    float3 wall=mix(float3(.005f,.008f,.014f),float3(.123f,.15f,.194f),glow);
    float seam=abs(h+.114f);
    wall+=float3(.147f,.179f,.204f)*exp2(-217.f*seam);
    wall*=.96f+.08f*grain(pixel);
    if(h>-.098f) return wall;
    float2 p=eye.xz-ray.xz*(eye.y/h);
    float2 d=abs(p);
    float falloff=dot(p,p);
    // Four contact patches and a broader occlusion footprint from the body.
    float2 tyre=d-float2(.814f,p.y<0?1.29f:1.39f);
    float2 box=max(float2(0),d-float2(.73f,1.78f));
    float occlusion=(1.f-.966f*exp2(-5.45f*dot(box,box)))*
                    (1.f-.99f*exp2(-dot(tyre*tyre,float2(87,40))));
    float3 cement=mix(float3(.014f,.019f,.028f),float3(.128f,.139f,.158f),exp2(-.093f*falloff));
    float shaft=dot(p,normalize(eye.xz));
    cement+=float3(.063f,.081f,.108f)*smoothstep(2.f,9.f,-shaft);
    cement*=.949f+.074f*grain(pixel)+.027f*grain(floor(p*118));
    return mix(cement*occlusion,wall,smoothstep(-.26f,-.105f,h));
}
fragment half4 studioBackdrop(FullScreen in [[stage_in]],constant FrameData& f [[buffer(1)]]) {
    float4 q=f.inverseVP*float4(in.uv*float2(2,-2)+float2(-1,1),.02f,1);
    float3 ray=normalize(q.xyz-f.eyeTime.xyz*q.w);
    return half4(half3(studioFloor(f.eyeTime.xyz,ray,in.clip.xy)),1);
}
float softBox(float2 p,float2 extent,float edge) {
    float2 d=abs(p)-extent;
    return 1.f-smoothstep(-edge,edge,max(d.x,d.y));
}
// Trace the mirror direction to a row of photographic softboxes. Metal
// flake, clearcoat and rubber see different angular widths of the lights.
float3 stageLights(float3 p,float3 r,float rough) {
    float3 cold=float3(.82f,.902f,1.f), warm=float3(1.f,.928f,.817f);
    float3 result=mix(float3(.064f,.071f,.092f),cold*.51f,smoothstep(-.45f,1.f,r.y));
    float edge=.047f+rough*1.4f;
    float2 roof=p.xz+r.xz*((4.8f-p.y)/max(.01f,r.y));
    float2 side=p.zy+r.zy*((5.f-sign(r.x)*p.x)/max(.01f,abs(r.x)));
    float2 end=p.xy+r.xy*((6.2f-sign(r.z)*p.z)/max(.01f,abs(r.z)));
    float2 b=float2(abs(roof.x)-2.56f,roof.y);
    result+=cold*softBox(b,float2(.57f,4.5f),edge)*8.35f;
    result+=warm*softBox(roof-float2(0,-2.72f),float2(1.62f,.66f),edge+.36f)*2.28f;
    result+=cold*softBox(roof-float2(0,3.65f),float2(4.f,.3f),edge)*5.7f;
    result+=mix(warm,cold,step(0.f,r.x))*softBox(side-float2(.02f,2.64f),float2(4.5f,.359f),edge)*6.9f;
    result+=cold*softBox(side-float2(0,.24f),float2(4.f,.122f),edge)*2.78f;
    result+=warm*softBox(end-float2(0,2.96f),float2(4.42f,.38f),edge+.18f)*3.05f;
    result+=cold*softBox(float2(abs(end.x)-2.61f,end.y-1.61f),float2(.22f,1.5f),edge)*5.73f;
    return mix(result,float3(.38f,.418f,.49f),rough*.69f);
}
fragment half4 studioFinish(StudioSample in [[stage_in]],constant FrameData& f [[buffer(1)]],
                            texture2d<half> banner [[texture(4)]]) {
    float3 p=in.p;
    uint m=in.material;
    if(m==Deck && p.z>-.64f && p.z<1.345f && abs(p.x)<.735f) discard_fragment();
    float3 eye=f.eyeTime.xyz;
    float3 view=normalize(eye*float3(1,in.reflected?-1:1,1)-p);
    float3 n=normalize(in.n);
    if(dot(n,view)<0) n=-n;
    float3 ray=reflect(-view,n);
    float grazing=powr(1.f-saturate(dot(n,view)),5.f);
    float3 base=float3(in.paint.rgb);
    float ao=1.f-float(in.paint.a)*.86f;
    ao*=.35f+.65f*smoothstep(-.09f,.32f,p.y);
    float facing=saturate(.6f+.4f*n.y);
    float3 light=float3(.31f,.368f,.457f)*facing;
    light+=float3(.84f,.803f,.755f)*saturate(dot(n,float3(-.47f,.625f,-.623f)));
    light+=float3(.416f,.49f,.629f)*saturate(dot(n,float3(.577f,.577f,.577f)));
    light+=float3(.176f,.199f,.216f)*saturate(dot(n,float3(-.61f,.51f,.606f)));
    float3 c;
    if(m==Deck || m==Paint) {
        float3 coat=stageLights(p,ray,.035f);
        float speckle=grain(floor((p.xz+p.y*float2(.39f,.701f))*337.f));
        float3 body=base*(light*.55f+.08f*coat)*(.967f+.066f*speckle);
        c=mix(body,coat,.03f+.715f*grazing);
    } else if(m==Mirror) {
        float3 window=stageLights(p,ray,.048f);
        float f0=.46f;
        c=mix(float3(.009f,.018f,.026f),window,f0+(1-f0)*grazing);
        c*=float3(.794f,.928f,.956f);
    } else if(m==HeadLight) {
        c=base*(.155f+3.65f*smoothstep(.05f,.85f,-view.z));
    } else if(m==RearLight || m==StopLight || m==ReverseLight) {
        c=base*(m==RearLight?1.858f:.32f)+stageLights(p,ray,.19f)*.023f;
    } else if(m==Plate) {
        float ink=letterCoverage(banner,float2(.27f+.46f*in.uv.x,(1.f+in.uv.y)/6.f));
        c=mix(base*light,float3(.85f),ink);
    } else if(m==Grille) {
        float2 grid=(abs(n.x)>.7f?p.zy:p.xy)*float2(49.f,56.5f);
        float2 cell=abs(fract(grid+float2(.5f*fmod(abs(floor(grid.y)),2.f),0))-.5f);
        float width=max(fwidth(grid.x),fwidth(grid.y));
        float grille=smoothstep(.319f,.439f,max(cell.x,.5f*cell.x+.85f*cell.y));
        c=(base*light+.012f)*mix(.088f,2.46f,mix(grille,.44f,smoothstep(.17f,.84f,width)));
    } else {
        float rough=m==Polished?.105f:m==Rim?.23f:m==Rotor?.425f:m==Carbon?.31f:.74f;
        float metal=m==Polished?.892f:m==Rim?.65f:m==Rotor?.51f:m==Brake?.29f:0.f;
        float3 reflectance=mix(float3(m==Rubber?.012f:.034f),base,metal);
        float3 specular=stageLights(p,ray,rough)*mix(reflectance,float3(.98f),grazing)*(1.f-rough*.86f);
        c=base*light*(1.f-metal)+specular;
        if(m==Carbon) c*=.94f+.075f*grain(floor((p.xy+p.z)*220));
    }
    if(m==Rubber || m==Rotor) c*=wheelFinish(in.uv,m==Rotor);
    c*=ao;
    if(m==Cockpit || m==Seat || m==Screen) c*=.29f;
    if(in.reflected) {
        float3 d=normalize(p*float3(1,-1,1)-eye);
        float3 stone=studioFloor(eye,d,in.clip.xy);
        c=mix(stone,min(c,float3(.95f)),.194f*exp2(-3.6f*max(p.y,0.f)));
    }
    return half4(half3(c),1);
}
// Tint a second, depth-tested pass over the empty cockpit. The broad
// angular falloff of a laminated windshield softens its reflected sources.
fragment half4 studioWindows(StudioSample in [[stage_in]],constant FrameData& f [[buffer(1)]]) {
    float3 eye=f.eyeTime.xyz;
    float3 view=normalize(eye*float3(1,in.reflected?-1:1,1)-in.p);
    float3 n=normalize(in.n);
    float cosV=dot(n,view);
    if(cosV<0) discard_fragment();
    float edge=1.f-powr(1.f-saturate(cosV),5.f);
    float3 lights=stageLights(in.p,reflect(-view,n),.26f);
    float3 c=float3(.007f,.013f,.021f)+lights/(1.f+.245f*lights)*(.02f+.29f*(1-edge));
    float opacity=1.f-.35f*edge;
    if(in.reflected) {
        float3 d=normalize(in.p*float3(1,-1,1)-eye);
        c=mix(studioFloor(eye,d,in.clip.xy),c,.045f);
    }
    return half4(half3(c),half(opacity));
}
