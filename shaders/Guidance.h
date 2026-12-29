// Road UVs are actual metres, including on the banked/elevated sections.
// Keep arrows, speed stencils and the narrow break between them attached to
// the asphalt. The car and all other objects depth-test normally over them.
float3 advisory(float3 color,float2 road,constant FrameData& f,texture2d<half> glyphs) {
    float distance=road.y-f.route.x;
    float span=f.route.y;
    distance-=span*round(distance/span);
    float ahead=distance-f.route.w;
    float index=distance/f.route.z;
    float2 dx=dfdx(road),dy=dfdy(road);
    float2 pixel=max(abs(dx)+abs(dy),.004f);
    if(ahead<.35f || index>=float(GuideSamples-1) || index<0.f) return color;
    uint at=uint(index);
    float2 point=mix(f.guide[at],f.guide[at+1],fract(index));
    float x=road.x-point.x;
    float width=abs(x);
    // On the training course each symbol is tied to the same physical
    // gate used by the evaluator. Shape is independent of colour vision:
    // paired bars for brakes, a target ring and a chequered exit.
    if(f.exercise.w>0) {
        float3 delta=distance-f.exercise.xyz;
        if(delta.z>1.1f) return color;
        float3 tone=0.f;
        float gate=0.f;
        float aa=clamp(pixel.y*.57f,.035f,.6f);
        bool stripe=abs(delta.x)<2.4f;
        if(stripe) {
            float offset=abs(abs(delta.x)-.64f);
            gate=(1.f-smoothstep(.25f-aa,.25f+aa,offset))*(1.f-smoothstep(3.2f,3.6f,width));
            tone=float3(1.25f,.125f,.012f);
        } else if(abs(delta.y)<3.7f) {
            float ring=length(float2(x,delta.y*.53f));
            float edge=clamp(.5f*max(pixel.x,.53f*pixel.y),.025f,.25f);
            gate=(1.f-smoothstep(.18f-edge,.18f+edge,abs(ring-1.f)))+
                 (1.f-smoothstep(.21f-edge,.21f+edge,ring));
            tone=float3(.012f,.94f,1.04f);
        } else if(abs(delta.z)<1.1f) {
            float squares=abs(fract(floor(road.x/.61f)*.5f+step(0.f,delta.z)*.5f)*2.f);
            tone=mix(float3(.005f),float3(1.f),mix(squares,.5f,smoothstep(.22f,.8f,pixel.x)));
            gate=1.f-smoothstep(.69f-aa,.69f+aa,abs(delta.z));
        }
        if(gate>0) {
            float emph=(stripe && f.exercise.w==1.f) || (abs(delta.y)<3.7f && f.exercise.w==2.f) ||
                       (abs(delta.z)<1.1f && f.exercise.w==3.f)?1.f:.74f;
            gate*=emph*smoothstep(.35f,1.1f,ahead)*(1.f-smoothstep(73.f,112.f,ahead));
            float light=1.f/max(.14f,f.photometry.x);
            return mix(color,tone*light,gate);
        }
    }
    if(width>1.75f) return color;
    float excess=f.speedKmh-point.y;
    float3 free=float3(.004f,.438f,.176f);
    float3 ease=float3(.85f,.317f,.008f);
    float3 stop=float3(1.f,.021f,.0024f);
    float3 tint=mix(mix(free,ease,smoothstep(-12.f,2.f,excess)),stop,smoothstep(2.f,16.f,excess));
    float opacity=smoothstep(.35f,3.2f,ahead)*(1.f-smoothstep(88.f,132.f,ahead));
    float brightness=1.f/max(.14f,f.photometry.x);
    float step=span/round(span/34.f);
    float label=step*(fract(road.y/step+.5f)-.5f);
    float spacing=step/6.f;
    float phase=spacing*(fract(road.y/spacing+.5f)-.5f);
    float fade=1.f-smoothstep(.1f,1.66f,pixel.y);
    float line=1.f-smoothstep(.32f,.43f+pixel.x,width);
    float shape=phase+1.23f*width-.35f;
    float edge=min(.45f,.08f+.56f*pixel.y);
    float chevron=(1.f-smoothstep(.54f-edge,.54f+edge,abs(shape)))*
                  (1.f-smoothstep(.50f,.58f+pixel.x,width));
    // Give braking zones a second marker, visible without relying on hue.
    float braking=smoothstep(1.f,13.f,excess);
    float second=1.f-smoothstep(.34f-edge,.34f+edge,abs(shape+1.59f));
    second*=1.f-smoothstep(.49f,.57f+pixel.x,width);
    float tip=max(chevron,braking*second);
    float alpha=mix(.19f*line,.15f*line+.75f*tip,fade);
    float3 mark=tint;
    if(abs(label)<4.3f && (f.exercise.w==0 ||
       (abs(distance-label-f.exercise.x)>6.f && abs(distance-label-f.exercise.y)>8.f &&
        abs(distance-label-f.exercise.z)>6.f))) {
        // All pixels of a numeral must agree on the value. Sample the
        // profile at the centre of the plate, even when speeds change fast.
        float k=clamp((distance-label)/f.route.z,0.f,float(GuideSamples-1)-.001f);
        uint a=uint(k);
        uint limit=uint(clamp(round(mix(f.guide[a].y,f.guide[a+1].y,fract(k))*.2f)*5.f,5.f,395.f));
        // Follow the tangent of the advisory line. Explicit derivatives
        // keep the atlas footprint continuous through a plate boundary.
        float slope=(f.guide[at+1].x-f.guide[at].x)/f.route.z;
        dx.x-=slope*dx.y;
        dy.x-=slope*dy.y;
        LcdUV glyph={float2(x,label),dx,dy,true};
        float ink=reading(glyphs,glyph,0.f,float2(.69f,6.21f),int(limit));
        float2 box=abs(float2(x,label*.345f))-float2(limit<100?.80f:1.09f,1.02f);
        float radius=length(max(box,0.f))+min(0.f,max(box.x,box.y));
        float aa=min(.21f,.021f+.48f*max(pixel.x,pixel.y*.345f));
        float plate=(1.f-smoothstep(.117f-aa,.117f+aa,radius))*(1.f-smoothstep(.37f,1.32f,pixel.y));
        float border=smoothstep(.011f-aa,.011f+aa,radius);
        float3 face=mix(float3(.002f,.005f,.009f),tint,border);
        // Fade the plate as a unit. Mixing the ribbon hue into the face
        // first would wash out the ink at low grazing angles.
        alpha=mix(alpha,.978f,plate);
        mark=mix(mark,mix(face,float3(.78f,.83f,.87f),saturate(ink)),.978f*plate/max(.001f,alpha));
    }
    // Limit the contribution of sun glitter under guide ink. A constant
    // mix with HDR road radiance loses the black plate in direct reflection.
    float weight=opacity*alpha;
    float peak=max(color.r,max(color.g,color.b))*f.photometry.x;
    float shield=1.f/(1.f+5.6f*peak*weight*weight);
    return mix(color*shield,mark*brightness,weight);
}
