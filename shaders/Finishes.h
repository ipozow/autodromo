
// Liveries are anchored to chassis metres so the studio, mirrors,
// inspection camera and main view share the same seams and proportions.
float topcoatWidth(constant FrameData& f) {
    float finish=f.paintShop.x;
    float dry=finish==1.f?.294f:finish==2.f?.512f:.102f;
    return mix(dry,.102f,saturate(f.conditions.x*1.43f));
}
void bodyFinish(thread float3& pigment,thread float& rough,thread float& metal,
                float nv,float fleck,constant FrameData& f) {
    uint finish=uint(f.paintShop.x);
    if(finish==1) {
        rough=.395f;
        metal=.21f;
    } else if(finish==2) {
        rough=.652f;
        metal=.056f;
    } else if(finish==3) {
        pigment*=1.f+.31f*fleck;
        rough=.211f;
        metal=.754f;
    } else if(finish==4) {
        float3 edge=f.paintShop.y>0?unpackColor(uint(f.paintShop.y)):
                    pigment.r>pigment.b?float3(.011f,.338f,.542f):float3(.743f,.038f,.219f);
        float colorTravel=1.f-smoothstep(.08f,.91f,nv);
        pigment=mix(pigment,edge,.84f*colorTravel);
        metal=.622f;
        rough=.234f;
    }
}
// The five competition wraps share the number boards with the player.
// Coordinates are in chassis metres. Fold only across the doors so that
// an asymmetric stripe can run continuously from the bonnet to the tail.
float3 entrantPaint(float3 base,float3 p,constant FrameData& f) {
    uint id=uint(f.patina.x);
    float x=abs(p.x),width=clamp(length(fwidth(p)),.001f,.11f);
    float3 blueBlack=float3(.011f,.018f,.036f),ivory=float3(.871f,.888f,.892f);
    float3 secondary=blueBlack,trim=f.sponsor.rgb;
    float colour,fillet;
    if(id==1) {
        // Vera, sea-green with an ivory dorsal stripe and a rising sill.
        float spine=abs(p.x+.269f-.04f*p.z);
        float sweep=p.y-.298f-.074f*p.z-.031f*p.z*p.z;
        secondary=ivory;
        colour=min(spine-.102f,sweep);
        fillet=min(abs(spine-.157f)-.013f,abs(sweep-.054f)-.018f);
    } else if(id==2) {
        // Solís, satin graphite shoulders edged in a warm white.
        float flank=p.y-.394f-.238f*abs(p.z-.2f);
        float blade=abs(x-.544f+.055f*p.z);
        colour=min(flank,blade-.118f);
        fillet=min(abs(flank-.046f)-.015f,abs(blade-.155f)-.012f);
        trim=ivory;
    } else if(id==3) {
        // Bruno, navy and carmine blades crossing the pearl shell.
        float slash=p.z+.56f*p.x-.96f*p.y;
        colour=min(abs(slash+.56f)-.261f,p.y-.241f);
        fillet=min(abs(slash-.019f)-.138f,abs(p.y-.298f)-.026f);
    } else if(id==4) {
        // Ortiz, stepped turquoise darts over a high-contrast violet.
        float rake=p.z*.73f+x*.59f-p.y;
        float arrow=abs(rake-.27f);
        colour=min(arrow-.219f,p.y-.278f-.057f*p.z);
        fillet=min(abs(arrow-.328f)-.069f,abs(arrow-.471f)-.023f);
    } else {
        // Díaz, sunburst with a split pinstripe and a light rocker.
        float sweep=p.y-.389f-.154f*p.z;
        float band=abs(p.x-.124f-.127f*p.z);
        secondary=ivory;
        colour=min(sweep,abs(band-.119f)-.051f);
        fillet=min(abs(sweep-.085f)-.048f,abs(band-.231f)-.022f);
    }
    float contrast=1.f-smoothstep(.039f,.105f,width);
    float3 result=mix(base,secondary,contrast*(1.f-smoothstep(-width,width,colour)));
    return mix(result,trim,contrast*(1.f-smoothstep(-width,width,fillet)));
}

float3 racePaint(float3 base,float3 p,constant FrameData& f) {
    if(f.patina.w>.5f) base=f.customPaint.rgb;
    float mode=f.patina.x;
    if(mode<.5f) return base;
    float3 dark=float3(.008f,.014f,.021f);
    float3 accent=dot(base,float3(.21f,.63f,.16f))<.27f?float3(.865f,.89f,.92f):dark;
    if(f.paintShop.y>0) accent=unpackColor(uint(f.paintShop.y));
    float stripe=abs(p.x);
    float key=.0f,edge=.0f;
    float width=clamp(length(fwidth(p)),.001f,.085f);
    if(mode<1.5f) {
        key=abs(stripe-.145f)-.107f;
        edge=abs(stripe-.282f)-.009f;
    } else if(mode<2.5f) {
        float slash=fract((p.z+p.x*.58f-p.y*.48f)*.62f+.18f);
        key=max(abs(slash-.56f)-.104f,-p.x-.34f);
        edge=max(abs(slash-.734f)-.017f,-p.x-.34f);
    } else if(mode<3.5f) {
        key=min(stripe-.148f,abs(p.y-.451f)-.083f);
        edge=abs(stripe-.197f)-.026f;
    } else if(mode<4.5f) {
        float swoop=p.x+.32f-.13f*p.z;
        key=min(abs(swoop)-.136f,abs(p.y-.39f-.054f*p.z)-.077f);
        edge=abs(swoop-.19f)-.018f;
    }
    else if(mode<5.5f) {
        float blade=p.z*.58f-p.y*1.25f+stripe*.44f;
        key=max(abs(fract(blade*2.1f)-.61f)-.146f,abs(blade+.056f)-.68f);
        edge=abs(blade-.752f)-.039f;
    } else if(mode<6.5f) {
        float2 pos=float2(p.z-p.y*.28f,p.y+stripe*.57f);
        float chess=sin(pos.x*18.1f)*sin(pos.y*18.1f);
        key=max(.109f*chess,abs(pos.y-.966f)-.263f);
        edge=abs(pos.y-.663f)-.011f;
    } else {
        float wave=p.y+.107f*p.z-.11f*sin(2.46f*p.z);
        key=min(wave-.425f,abs(stripe-.352f)-.027f);
        edge=abs(wave-.502f)-.016f;
    }
    float clarity=1.f-smoothstep(.037f,.084f,width);
    float3 pigment=mix(base,accent,clarity*(1.f-smoothstep(-width,width,key)));
    pigment=mix(pigment,float3(1.f,.128f,.012f),clarity*(1.f-smoothstep(-width,width,edge)));
    return pigment;
}

float decalMask(texture2d<half> sheet,float2 uv,float left,float width) {
    if(any(abs(uv)>.5f)) return 0;
    float2 tile=float2((left+(uv.x+.5f)*width)/2048.f,(6.5f+uv.y)/6.f);
    // Keep the filtered footprint inside the printable part of this
    // tile. Otherwise adjacent numbers bleed into the edge on close-ups.
    float border=1.f-smoothstep(.462f,.496f,max(abs(uv.x),abs(uv.y)));
    return border*letterCoverage(sheet,tile);
}

// Helmet UVs are azimuth around the shell and height above the ear.
// A single continuous decal wraps behind the head, with signed digits
// on both flanks. The visor has its own normalized coordinates.
float3 helmetFinish(float2 uv,constant FrameData& f,texture2d<half> sheet) {
    float angle=abs(uv.x),h=uv.y;
    float w=clamp(length(fwidth(uv)),.005f,.31f);
    float3 trim=f.sponsor.w?f.sponsor.xyz:float3(.99f,.13f,.012f);
    float3 base=f.livery.w?f.livery.rgb:f.patina.w>0?f.customPaint.rgb:float3(.061f,.108f,.193f);
    float3 graphite=float3(.014f,.023f,.042f);
    float3 pearl=float3(.78f,.839f,.921f);
    float bend=smoothstep(.52f,2.68f,angle);
    float crest=h+.43f*bend-.053f*sin(angle*4.f);
    float3 pigment=mix(pearl,base,smoothstep(.66f-w,.66f+w,crest));
    float line=1.f-smoothstep(.026f-w,.026f+w,abs(crest-.60f));
    float edge=1.f-smoothstep(.009f-w,.009f+w,abs(crest-.526f));
    pigment=mix(pigment,graphite,edge);
    pigment=mix(pigment,trim,line);
    float bottom=abs(h+.72f-.29f*bend);
    pigment=mix(pigment,base,1.f-smoothstep(.099f-w,.099f+w,bottom));
    pigment=mix(pigment,trim,1.f-smoothstep(.023f-w,.023f+w,bottom));
    float2 card=float2(-sign(uv.x)*(angle-2.07f)-h*.25f,-.008f-h);
    if(abs(card.x)<.4f && abs(card.y)<.39f) {
        uint number=uint(max(f.livery.w,f.customPaint.w));
        if(!number) number=7;
        float2 pair=card/float2(.212f,.382f);
        float ink=decalMask(sheet,pair+float2(.47f,0),96.f*(number/10),96.f)+
                  decalMask(sheet,pair-float2(.47f,0),96.f*(number%10),96.f);
        pigment=mix(pigment,graphite,saturate(ink)*(1.f-smoothstep(.049f,.19f,w)));
    }
    return pigment;
}
float3 shieldFinish(float cosine,float2 uv,constant FrameData& f,texture2d<half> sheet) {
    float rim=1.f-saturate(cosine);
    float3 blue=float3(.012f,.048f,.071f),violet=float3(.068f,.025f,.092f);
    float3 tint=mix(blue,violet,smoothstep(.03f,.57f,rim));
    tint=mix(tint,float3(.029f,.124f,.136f),smoothstep(.53f,.96f,rim));
    tint*=.41f+.84f*uv.y;
    float edge=smoothstep(.78f,.80f,uv.y);
    float3 band=mix(float3(.012f,.018f,.031f),f.sponsor.w?f.sponsor.xyz:float3(.89f,.145f,.028f),
                    1.f-smoothstep(.022f,.038f,abs(uv.y-.82f)));
    if(f.sponsor.w>0.f) {
        float2 logo=(uv-float2(.5f,.914f))/float2(.224f,-.164f);
        float ink=decalMask(sheet,logo,960.f+360.f*(f.sponsor.w-1.f),360.f);
        band=mix(band,float3(.748f,.784f,.812f),ink*(1.f-smoothstep(.018f,.068f,fwidth(uv.y))));
    }
    return mix(tint,band,edge);
}

// Race numbers and original team marks use chassis coordinates, so neither
// the side of the car nor the viewing camera can reverse the lettering.
float3 raceMarkings(float3 pigment,float3 p,constant FrameData& f,texture2d<half> sheet,thread float& vinyl) {
    uint team=uint(f.sponsor.w);
    uint number=uint(max(f.livery.w,f.customPaint.w));
    if(!number) return pigment;
    float width=clamp(length(fwidth(p)),.001f,.09f);
    float clarity=1.f-smoothstep(.030f,.086f,width);
    float3 black=float3(.009f,.013f,.023f),white=float3(.91f,.934f,.97f);
    float3 trim=team?f.sponsor.rgb:float3(.98f,.149f,.016f);
    if(abs(p.x)>.772f && abs(p.z)<.639f && p.y>.176f && p.y<.856f) {
        // The R4's door sits above a pair of raised strips. Seat the
        // entire card, including the sponsor, on the painted door skin.
        float lift=uint(f.conditions.w)==0u?.089f:0.f;
        float2 pos=float2(-sign(p.x)*(p.z+.145f),.507f+lift-p.y);
        pos.x+=.067f*pos.y;
        float panel=max(abs(pos.x)-.214f,abs(pos.y)-.195f);
        float stripe=1.f-smoothstep(.014f-width,.014f+width,abs(pos.y+.167f));
        float3 decal=mix(black,trim,stripe);
        float2 uv=(pos-float2(0,.018f))/float2(.178f,.343f);
        float ink=decalMask(sheet,uv+float2(.47f,0),96.f*(number/10),96.f);
        ink+=decalMask(sheet,uv-float2(.47f,0),96.f*(number%10),96.f);
        decal=mix(decal,white,saturate(ink));
        vinyl=clarity*(1.f-smoothstep(-width,width,panel));
        pigment=mix(pigment,decal,vinyl);
        if(team) {
            float2 card=float2(-sign(p.x)*(p.z+.145f),.251f+lift-p.y);
            float line=decalMask(sheet,card/float2(.45f,.183f),960.f+360.f*(team-1),360.f);
            float fill=max(abs(card.x)-.262f,abs(card.y)-.069f);
            float3 strip=mix(white,black,line);
            float paper=clarity*(1.f-smoothstep(-width,width,fill));
            vinyl=max(vinyl,paper);
            pigment=mix(pigment,strip,paper);
        }
    } else if(team && uint(f.conditions.w)!=2u && abs(p.x)<.563f && p.z<-1.22f && p.z>-2.047f && p.y>.506f) {
        float2 badge=float2(-p.x,-p.z-1.706f);
        float panel=max(abs(badge.x-.18f*badge.y)-.423f,abs(badge.y)-.160f);
        float ink=decalMask(sheet,badge/float2(.798f,.461f),960.f+360.f*(team-1),360.f);
        float3 badgeColor=mix(black,white,ink);
        badgeColor=mix(badgeColor,trim,smoothstep(.112f-width,.112f+width,badge.y));
        vinyl=clarity*(1.f-smoothstep(-width,width,panel));
        pigment=mix(pigment,badgeColor,vinyl);
    }
    return pigment;
}
// The deposit grows from the wheel arches and follows the lower panels.
// Filter the individual flecks before the footprint spans a whole drop.
float roadGrime(float3 p,float load) {
    float2 plane=float2(p.x*.69f+p.z,p.y);
    plane.x+=p.y*(.46f+.25f*p.z);
    float gradient=max(length(dfdx(plane)),length(dfdy(plane)));
    float detail=1.f-smoothstep(.003f,.023f,gradient);
    float2 fine=plane*float2(97.f,148.f);
    float speck=mix(.5f,adHash(floor(fine)),detail);
    float streak=adNoise(plane*float2(15.f,28.f));
    float trail=abs(p.z-(p.z<0.f?-1.29f:1.39f));
    float arch=1.f-smoothstep(.293f,.775f,trail);
    float side=smoothstep(.48f,.88f,abs(p.x));
    float splash=side*(.37f+.43f*arch)+smoothstep(.91f,2.07f,p.z)*.61f;
    float cover=1.f-smoothstep(.184f,.69f+.31f*streak,p.y);
    float cap=.065f+.76f*cover*splash*(.22f+.77f*streak+.68f*speck);
    return saturate(cap*sqrt(load));
}

// Apply the same filtered sidewall lettering bands and shoulder sipes in
// the studio and on the road. UV metres rotate with each unsprung wheel.
float3 compoundStripe(uint compound) {
    return compound==1?float3(.66f,.65f,.48f):
           compound==2?float3(.79f,.056f,.018f):
           compound==3?float3(.019f,.237f,.92f):float3(.046f,.051f,.062f);
}
void rubberFinish(float2 xy,float3 p,constant FrameData& f,thread float3& base,thread float& rough) {
    float3 local=bodyCoordinates(p,f);
    uint index=(local.x>0.f?1u:0u)+(local.z>0.f?2u:0u);
    float4x4 wheel=f.model[FrontLeft+index];
    float axial=abs(dot(p-wheel[3].xyz,wheel[0].xyz))-.814f;
    float radius=length(xy);
    float pixel=max(.0001f,length(fwidth(xy)));
    float wear=saturate(f.treadWear[index]);
    float width=index<2?.134f:.146f;
    float azimuth=atan2(xy.y,xy.x+.000001f);
    float resolve=1.f-smoothstep(.0027f,.013f,pixel);
    float tread=smoothstep(.32f,.341f,radius);
    float edge=smoothstep(.52f,.84f,abs(axial)/width);
    float slash=azimuth*(53.f/tau)+abs(axial)*8.8f;
    float cut=1.f-smoothstep(.031f,.079f+pixel*4.f,abs(fract(slash)-.5f));
    uint compound=uint(f.tireSet.x);
    float blocks=compound==3?1.f:compound==2?.05f:compound==1?.33f:.77f;
    cut*=tread*edge*resolve*(1.f-wear)*blocks;
    if(compound==3) {
        float channel=abs(fract(abs(axial)*13.f+.077f*sin(azimuth*23.f))-.5f);
        cut=max(cut,tread*resolve*(1.f-wear)*(1.f-smoothstep(.068f,.142f,channel)));
    }
    float wash=1.f-smoothstep(.32f,.547f,abs(axial)/width);
    float polish=wear*tread*(.37f+.63f*wash);
    float stamp=abs(fract(azimuth*(3.f/tau)+.5f)-.5f);
    float chevron=abs(fract(azimuth*(27.f/tau)+radius*13.7f)-.5f);
    float ink=(1.f-smoothstep(.114f,.135f,stamp))*(1.f-smoothstep(.18f,.245f,chevron));
    ink*=resolve*(1.f-smoothstep(.014f,.018f,abs(radius-.294f)));
    float grain=mix(.5f,adNoise((xy+float2(axial,0))*198.f),resolve);
    base*=wheelFinish(xy,false)*(1.f+.31f*polish-.66f*cut+.22f*(grain-.5f));
    base=mix(base,float3(.165f,.163f,.14f),ink*(.66f-.35f*wear));
    if(compound) {
        float3 stripe=compoundStripe(compound);
        float band=1.f-smoothstep(.0044f,.005f+pixel,abs(radius-.317f));
        base=mix(base,stripe,band*resolve*(.86f-.28f*wear));
    }
    base=treadPickup(base,xy,p,f);
    rough=.701f-.19f*polish-.231f*f.conditions.x+.036f*(grain-.5f);
}

// A soft undertray footprint and four sharper tyre contacts. The broad
// part survives wheel lift but fades and widens with chassis clearance.
float carContact(float2 xy,float4 state) {
    if(dot(xy,xy)>20.f) return 1.f;
    float height=max(0.f,state.x+xy.x*state.w);
    float2 d=abs(xy);
    float upright=smoothstep(.48f,.91f,state.z);
    float2 toWheel=d-float2(.814f,xy.y>0.f?1.29f:1.39f);
    float rubber=state.y*upright*exp2(-dot(toWheel*toWheel,float2(63.f,27.f)));
    float2 rim=max(d-float2(.613f+.119f*upright,1.773f),0.f);
    float fade=1.f/(1.f+height*3.28f);
    float body=exp2(-dot(rim,rim)*(7.68f*fade))*fade;
    return (1.f-.773f*body)*(1.f-.783f*rubber);
}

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
