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
    int profile [[flat]];
};
vertex StudioSample studioVertex(uint id [[vertex_id]],uint mirror [[instance_id]],
                                  device const Vertex* vertices [[buffer(0)]],
                                  constant FrameData& f [[buffer(1)]]) {
    Vertex v=vertices[id];
    if(mirror==2) {
        float3 p=serviceVertex(v,f,false);
        return {f.vp*float4(p,1),p,serviceVertex(v,f,true),v.uv,
                half4(half3(unpackColor(v.rgb)),0),v.tag&65535,2u,0};
    }
    float4x4 model=f.model[v.tag>>16];
    float4 p=model*float4(vertexPoint(v,f),1);
    float3 n=componentNormal(v,f);
    float4 clip=f.vp*float4(p.x,mirror?-p.y:p.y,p.z,1);
    if((v.tag>>16)>=Helmet && (v.tag>>16)<WiperLeft) clip=float4(0,0,-1,1);
    float2 uv=v.uv;
    if(isLamp(v.tag&65535)) uv.x=lampIntegrity(float3(v.position),f.panels);
    return {clip,p.xyz,n,uv,
            half4(half3(alloyFinish(unpackColor(v.rgb),v.tag,f)),half(v.rgb>>24)/255.h),v.tag&65535,mirror,lensProfile(uv.y)};
}

float grain(float2 xy) {
    float3 p=fract(xy.xyx*float3(.1031f,.1030f,.0973f));
    p+=dot(p,p.yzx+33.33f);
    return fract((p.x+p.y)*p.z);
}
float3 studioAxis(float4x4 lens) {
    return -float(CarSunDepth)*float3(lens[0].z,lens[1].z,lens[2].z);
}
float studioShadow(float3 p,float3 n,float cosine,float4x4 lens,depth2d<float> map) {
    if(cosine<=0.f) return 1.f;
    float3 q=(lens*float4(p+.0016f*n,1)).xyz;
    if(any(abs(q.xy)>=1.f) || q.z<=0 || q.z>=1) return 1.f;
    float2 axis=(lens*float4(n,0)).xy;
    return filteredShadow(map,q,axis,cosine,float(CarSunRadiusCM)*.01f,CarSunDepth,.000057f,1.f);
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
float3 boxFloor(float2 p,float2 pixel) {
    float2 s=abs(p);
    float2 cell=abs(fract((p+.5f)*.5f)-.5f);
    float joint=smoothstep(0.f,.0027f,min(cell.x,cell.y));
    float rough=.967f+.05f*grain(floor(p*189.f))+.043f*grain(pixel);
    float3 stone=mix(float3(.183f,.207f,.224f),float3(.098f,.121f,.15f),smoothstep(2.6f,5.f,s.x));
    stone*=.58f+.42f*joint;
    float2 mark=abs(s-float2(2.84f,2.47f));
    float blue=1-smoothstep(.05f,.057f,min(mark.x,max(mark.y,s.x-2.84f)));
    float white=1-smoothstep(.021f,.027f,min(abs(mark.x-.097f),max(abs(mark.y-.097f),s.x-2.74f)));
    float pad=1-smoothstep(.36f,.39f,length(max(abs(float2(s.x-1.794f,s.y-1.38f))-float2(.367f,.35f),0.f)));
    stone=mix(stone,float3(.032f,.043f,.054f),.87f*pad);
    float lane=smoothstep(.24f,.58f,abs(s.x-.819f));
    stone*=.924f+.076f*lane;
    stone=mix(stone,float3(.997f,.183f,.036f),blue);
    stone=mix(stone,float3(.832f,.875f,.916f),white);
    float2 apron=abs(float2(s.x-3.18f,s.y));
    if(apron.x<.092f) stone=mix(float3(.045f,.054f,.06f),float3(.82f,.46f,.07f),step(.5f,fract((p.x+p.y)*3.1f)));
    float2 tyre=abs(s-float2(.814f,p.y<0?1.29f:1.39f));
    float2 skirt=max(s-float2(.75f,1.75f),0.f);
    float occlusion=1.f-.895f*exp2(-5.f*dot(skirt,skirt));
    occlusion*=1.f-.77f*exp2(-dot(tyre*tyre,float2(56,28)));
    float2 knee=abs(s-float2(1.971f,1.324f));
    occlusion*=1.f-.64f*exp2(-dot(knee*knee,float2(6.1f,3.53f)));
    occlusion*=1.f-.45f*smoothstep(2.88f,4.81f,p.y);
    return stone*(rough*occlusion);
}
fragment half4 studioBackdrop(FullScreen in [[stage_in]],constant FrameData& f [[buffer(1)]],
                              depth2d<float> keyMap [[texture(2)]],depth2d<float> fillMap [[texture(24)]]) {
    float4 q=f.inverseVP*float4(in.uv*float2(2,-2)+float2(-1,1),.02f,1);
    float3 ray=normalize(q.xyz-f.eyeTime.xyz*q.w);
    if(f.service.y>0 && ray.y<-.001f) {
        float3 at=f.eyeTime.xyz-ray*(f.eyeTime.y/ray.y);
        float3 n=float3(0,1,0);
        float a=studioShadow(at,n,.66f,f.lightVP,keyMap);
        float b=studioShadow(at,n,.575f,f.carLightVP,fillMap);
        return half4(half3(boxFloor(at.xz,in.clip.xy)*(.39f+.38f*a+.23f*b)),1);
    }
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
                            texture2d<half> banner [[texture(4)]],
                            depth2d<float> keyMap [[texture(2)]],depth2d<float> fillMap [[texture(24)]]) {
    float3 p=in.p;
    uint m=in.material;
    if(m==Deck && p.z>-.64f && p.z<1.345f && abs(p.x)<.735f) discard_fragment();
    float3 eye=f.eyeTime.xyz;
    float3 view=normalize(eye*float3(1,in.reflected==1?-1:1,1)-p);
    float3 n=normalize(in.n);
    if(dot(n,view)<0) n=-n;
    float stress=in.reflected!=2 && any(f.panels>0.f)?panelStress(bodyCoordinates(p,f),f.panels):0.f;
    if(stress>.01f && m!=Mirror) {
        float3 face=cross(dfdx(p),dfdy(p));
        face*=rsqrt(max(1e-18f,length_squared(face)));
        n=normalize(mix(n,dot(n,face)>0?face:-face,stress*.71f));
    }
    Coating bead={};
    if(f.conditions.x>0 && (m==Deck || m==Paint)) {
        bead=panelBeads(bodyCoordinates(p,f),n,f);
        n=normalize(n+.31f*bead.slope);
    }
    float3 ray=reflect(-view,n);
    // Estimate normal variation once per pixel. Bright reflected strips
    // widen at small radii without recomputing derivatives at every light.
    float spread=min(.315f,3.f*length(fwidth(in.n)));
    float grazing=powr(1.f-saturate(dot(n,view)),5.f);
    float3 base=float3(in.paint.rgb);
    float rubberRough=.74f;
    if(m==Rubber && in.reflected!=2) rubberFinish(in.uv,p,f,base,rubberRough);
    float ao=1.f-float(in.paint.a)*.86f;
    ao*=.35f+.65f*smoothstep(-.09f,.32f,p.y);
    float facing=saturate(.6f+.4f*n.y);
    float3 light=float3(.31f,.368f,.457f)*facing;
    float key=saturate(dot(n,studioAxis(f.lightVP)));
    float fill=saturate(dot(n,studioAxis(f.carLightVP)));
    float keyLight=studioShadow(p,n,key,f.lightVP,keyMap);
    float fillLight=studioShadow(p,n,fill,f.carLightVP,fillMap);
    light+=float3(.84f,.803f,.755f)*key*(.24f+.76f*keyLight);
    light+=float3(.416f,.49f,.629f)*fill*(.27f+.73f*fillLight);
    light+=float3(.176f,.199f,.216f)*saturate(dot(n,float3(-.61f,.51f,.606f)));
    float3 c;
    if(in.reflected==2) {
        // Pit equipment and fire suits share the car's soft-box lighting,
        // with textile sheen, metallic hardware and a coated face shield.
        float grainy=grain(floor((p.xy+p.z*float2(.53f,.79f))*580.f));
        bool metalPart=m==Polished || m==Anodized;
        float broad=m==Polished?.13f:m==BuildingGlass?.04f:metalPart?.31f:.67f;
        float3 reflection=stageLights(p,ray,broad+spread*.48f);
        float occlusion=mix(.42f,1.f,smoothstep(.0f,.318f,p.y));
        if(m==Stripe) base=compoundStripe(uint(f.tireSet.y));
        if(m==Braid) {
            if(f.sponsor.w>0.f) base=f.sponsor.rgb*.83f+.017f;
            else if(f.patina.w>0.f) base=.88f*f.customPaint.xyz+.035f;
        }
        c=base*light*.798f;
        if(m==Braid || m==Suede || m==Nappa) {
            c*=.925f+.15f*grainy;
            c+=float3(.049f,.062f,.074f)*powr(1.f-saturate(dot(n,view)),2.6f);
        } else if(m==BuildingGlass) {
            c=.054f*base+reflection*float3(.071f,.167f,.22f)*(.59f+.55f*grazing);
            c+=float3(.054f,.019f,.005f)*powr(saturate(dot(view,n)),3.f);
        } else if(metalPart) {
            c=mix(c,base*reflection,m==Polished?.75f:.43f)+.068f*reflection*grazing;
        } else if(m==Lamp) {
            c=base*2.85f;
            if(base.r>base.b && f.service.w>.5f) c=float3(.075f,2.6f,.57f);
        } else if(m==PitNumber) {
            float2 uv=float2(.5f-p.x/4.69f,clamp(.5f-(p.y-2.2f)/.77f,.03f,.97f)/6.f);
            float lettering=abs(p.y-2.2f)<.378f?letterCoverage(banner,uv):0;
            c=mix(float3(.012f,.018f,.03f),float3(.728f,.843f,1.05f),lettering);
            if(abs(p.x)>1.44f) c=mix(c,f.sponsor.w>0.f?f.sponsor.xyz:float3(1,.23f,.03f),lettering);
            if(f.sponsor.w>0.f && p.y<1.829f && abs(p.x)<.63f) {
                float logo=decalMask(banner,float2(-p.x/1.16f,(1.54f-p.y)/.56f),960.f+360.f*(f.sponsor.w-1),360.f);
                c=mix(c,float3(.78f,.843f,.931f),logo);
            }
        } else if(m==Screen) {
            float2 uv=(float2(abs(p.x),p.y)-float2(3.997f,1.85f))*float2(.68f,1.24f)+.5f;
            float elapsed=saturate(f.service.x/f.service.y);
            float2 g=fract(uv*float2(12,8));
            c=float3(.005f,.012f,.018f)+.06f*step(min(g.x,g.y),.044f);
            float line=.55f+.117f*sin(uv.x*31.f+f.service.x)+.122f*cos(uv.x*15.f);
            c+=(1.f-smoothstep(.013f,.027f,abs(uv.y-line)))*float3(0,.78f,.664f);
            if(uv.y<.14f && uv.x<elapsed) c=float3(1,.254f,.021f);
            if(uv.y>.86f && fract(uv.x*8.f)<.8f) c+=.38f;
        } else {
            c+=reflection*(m==Rubber?.006f:.016f)*(.53f+grazing);
            c*=.967f+.064f*grainy;
        }
        return half4(half3(c*occlusion),1);
    }
    if(m==Deck || m==Paint) {
        auto local=bodyCoordinates(p,f);
        base=f.livery.w>0?f.livery.xyz:racePaint(base,local,f);
        float speckle=grain(floor((p.xz+p.y*float2(.39f,.701f))*337.f));
        float vinyl=0,rough=.246f,metal=.468f;
        bodyFinish(base,rough,metal,saturate(dot(n,view)),smoothstep(.79f,.97f,speckle),f);
        base=raceMarkings(base,local,f,banner,vinyl);
        metal*=1.f-vinyl;
        float width=topcoatWidth(f);
        float3 coat=stageLights(p,ray,width-.067f+spread*.42f);
        float3 body=base*(light*(.70f-.32f*metal)+coat*(.172f*metal))*(.967f+.066f*speckle);
        c=mix(body,coat,(.03f+.715f*grazing)*(1.f-.89f*max(0.f,rough-.246f)));
        c=c*(1.f-.22f*bead.rim)+bead.glint*float3(.075f,.086f,.101f);
    } else if(m==Mirror) {
        float3 window=stageLights(p,ray,.048f);
        float f0=.46f;
        c=mix(float3(.009f,.018f,.026f),window,f0+(1-f0)*grazing);
        c*=float3(.794f,.928f,.956f);
        float crack=mirrorCrack(mirrorPolar(in.uv),bodyCoordinates(p,f).x,f);
        c=mix(c,float3(.58f,.634f,.681f),crack);
    } else if(isLamp(m)) {
        // Balance the running lights against the softboxes. The lens
        // still reflects the studio after an emitter loses its supply.
        float3 emitter;
        float rough;
        lampOptics(m,bodyCoordinates(p,f),n,view,in.uv.y,in.profile,f,emitter,base,rough);
        float integrity=in.uv.x;
        float3 cover=stageLights(p,ray,rough+spread)*(.042f+.51f*grazing);
        float run=m==HeadLight?(in.profile==StripLens?1.29f:1.04f):3.17f;
        c=emitter*run*integrity+(cover+base*light)*(.32f+.68f*integrity);
    } else if(m==Plate) {
        float ink=letterCoverage(banner,float2(.27f+.46f*in.uv.x,(1.f+in.uv.y)/6.f));
        if(f.customPaint.w>0 || f.livery.w>0) {
            float2 point=(in.uv-.5f)*float2(7.f,-2.8f);
            uint number=uint(max(f.customPaint.w,f.livery.w));
            ink=digit(point+float2(1.03f,0),number/10)+digit(point-float2(1.03f,0),number%10);
        }
        c=mix(base*light,float3(.85f),ink);
    } else if(m==Grille) {
        float2 grid=(abs(n.x)>.7f?p.zy:p.xy)*float2(49.f,56.5f);
        float2 cell=abs(fract(grid+float2(.5f*fmod(abs(floor(grid.y)),2.f),0))-.5f);
        float width=max(fwidth(grid.x),fwidth(grid.y));
        float grille=smoothstep(.319f,.439f,max(cell.x,.5f*cell.x+.85f*cell.y));
        c=(base*light+.012f)*mix(.088f,2.46f,mix(grille,.44f,smoothstep(.17f,.84f,width)));
    } else {
        float rough=m==Polished?.105f:m==Rim?.23f:m==Rotor?.425f:m==Carbon?.31f:m==Anodized?.35f:m==Rubber?rubberRough:.74f;
        float metal=m==Polished?.892f:m==Rim?.65f:m==Rotor?.51f:m==Brake?.29f:m==Anodized?.74f:0.f;
        float3 reflectance=mix(float3(m==Rubber?.012f:.034f),base,metal);
        float3 specular=stageLights(p,ray,rough+spread)*mix(reflectance,float3(.98f),grazing)*
                        (1.f-rough*.86f)*(1.f-.92f*spread);
        c=base*light*(1.f-metal)+specular;
        if(m==Carbon) c*=.94f+.075f*grain(floor((p.xy+p.z)*220));
        if(m==Anodized) c*=.963f+.074f*grain(floor((p.xy+p.z)*float2(65.f,1220.f)));
    }
    if(m==Rotor) c+=discGlow(p,in.uv,f);
    if(m==Rubber || m==Rotor) c*=wheelFinish(in.uv,m==Rotor);
    if(stress>.01f && (m==Paint || m==Deck || m==Carbon)) {
        float2 wear=paintWear(bodyCoordinates(p,f),stress);
        c=mix(c,light*wornPrimer(wear.y),wear.x);
    }
    if((m==Paint || m==Deck || m==Carbon) && any(f.tyres>.18f))
        c=mix(c,light*wornRubber,tyreDeposit(bodyCoordinates(p,f),f));
    if(f.patina.z>.0001f && (m==Deck || m==Paint || m==Rim || m==Carbon))
        c=mix(c,float3(.144f,.089f,.046f)*light,roadGrime(p,f.patina.z));
    c*=ao;
    if(m==Cockpit || m==Seat || m==Suede || m==Nappa) c*=.44f;
    // The wheel liners sit behind the painted arch, out of direct sight
    // of the softboxes. Attenuate speculars visible in the floor reflection.
    if(in.uv.x==float(WheelLiner)) c*=.21f;
    if(m==Screen || m==LapDisplay) c=float3(.0021f,.0035f,.0048f);
    if(in.reflected) {
        float3 d=normalize(p*float3(1,-1,1)-eye);
        float3 stone=studioFloor(eye,d,in.clip.xy);
        // The footprint receives very little reflected light from below
        // the floor pan. Compress bright streaks without clipping their hue.
        float2 hit=eye.xz-d.xz*(eye.y/min(-.001f,d.y));
        if(f.service.y>0) stone=boxFloor(hit,in.clip.xy);
        float2 edge=max(float2(0),abs(hit)-float2(.815f,1.836f));
        float open=smoothstep(0.f,.68f,length(edge));
        float weight=(.016f+.213f*open)*exp2(-3.64f*max(p.y,0.f));
        c=mix(stone,c/(1.f+1.52f*luminance(c)),weight);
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
    float reflection=glazingReflection(cosV,in.uv.y>1.5f,in.uv.y>.639f);
    float edge=1.f-saturate((reflection-.047f)/.953f);
    float3 lights=stageLights(in.p,reflect(-view,n),.26f);
    float3 c=float3(.007f,.013f,.021f)+lights/(1.f+.245f*lights)*(.02f+.29f*(1-edge));
    float opacity=1.f-.35f*edge;
    if(in.uv.y<.4f) opacity=mix(opacity,1.f,ceramicEdge(in.uv));
    if(f.conditions.x>0 || any(f.panels>.20f)) {
        float3 p=bodyCoordinates(in.p,f);
        bool side=in.uv.y>1.5f;
        bool rear=!side && in.uv.y>.639f;
        float2 point=glazing::paneCoordinates(p,side,rear,f.conditions.w==0.f);
        float crack=fractureAt(p,point,side,rear,f);
        c+=crack*float3(.48f,.54f,.57f);
        if(f.conditions.x>0) {
            Glaze liquid=glaze(p,point,side,rear,n,f);
            c*=1.f-.42f*liquid.edge;
            c+=(.014f*liquid.cover+.13f*liquid.bright)*float3(.82f,.91f,1);
            opacity+=.34f*liquid.edge*(1.f-opacity);
        }
    }
    if(in.reflected) {
        float3 d=normalize(in.p*float3(1,-1,1)-eye);
        c=mix(studioFloor(eye,d,in.clip.xy),c,.045f);
    }
    return half4(half3(c),half(opacity));
}
