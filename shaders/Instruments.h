// Both displays are physical emissive surfaces. The atlas is built once with
// CoreText in Atlas::instruments. Rows are clock, clock status, dash, units.
// The dash mesh has +Y up, while the timer and atlas are scanned top down.
struct LcdUV { float2 uv,dx,dy; bool flip; };
float marking(texture2d<half> face,LcdUV s,float2 center,float2 size,uint row,uint cell) {
    float2 p=(s.uv-center)/size+.5f;
    if(any(p<=0.f) || any(p>=1.f)) return 0.f;
    if(s.flip) p.y=1.f-p.y;
    float2 layout=float2(row==3?8:row==1?4:16,4);
    float2 scale=.79f/(size*layout);
    return float(face.sample(branches,(float2(cell,row)+p)/layout,
                             gradient2d(s.dx*scale,s.dy*scale)).r);
}
// Only one glyph lookup per pixel, also for a changing sign and digit count.
float reading(texture2d<half> face,LcdUV s,float2 center,float2 size,int value) {
    uint n=uint(abs(value));
    int count=n>=1000?4:n>=100?3:n>=10?2:1;
    int cells=count+int(value<0);
    float start=center.x-.5f*cells*size.x;
    int column=int(floor((s.uv.x-start)/size.x));
    if(column<0 || column>=cells) return 0;
    int index=cells-column-1;
    uint cell=index==count?13u:(n/(index==3?1000:index==2?100:index==1?10:1))%10;
    return marking(face,s,float2(start+(column+.5f)*size.x,center.y),size,2,cell);
}
// Two warning lamps flank the engine reading. Both remain visible when
// the driver hides the HUD. Use the same sampled physics state for an
// immediate pressure warning and for reversible temperature warnings.
float telltale(float2 p,float aa,bool brake) {
    float radius=length(p);
    float edge;
    if(brake) {
        float rim=abs(radius-.78f)-.124f;
        float shoes=max(abs(radius-1.23f)-.11f,abs(p.y)-.73f);
        edge=min(rim,shoes);
    } else {
        float side=abs(abs(p.x)-.96f+.25f*p.y*p.y)-.139f;
        float tread=max(abs(p.x)-1.09f,abs(p.y+.78f)-.125f);
        edge=min(tread,max(abs(p.y)-.76f,side));
    }
    float stroke=max(abs(p.x)-.112f,abs(p.y-.177f)-.315f);
    float dotMark=length(p+float2(0,.399f))-.134f;
    return 1.f-smoothstep(-aa,aa,min(edge,min(stroke,dotMark)));
}
float3 instrument(float2 uv,constant FrameData& f,texture2d<half> face) {
    LcdUV s={uv,dfdx(uv),dfdy(uv),true};
    bool ev=f.power.w>0.f;
    uint model=uint(f.conditions.w);
    const float3 white=float3(.475f,.532f,.576f);
    const float3 mint=float3(.036f,.643f,.321f);
    const float3 amber=float3(.914f,.37f,.017f);
    const float3 hot=float3(.96f,.027f,.003f);
    float3 trim=ev?float3(.029f,.595f,.477f):model==0?float3(.044f,.329f,.819f):
                model==1?float3(.902f,.152f,.037f):float3(.849f,.539f,.055f);
    float3 color=mix(float3(.0012f,.0025f,.0034f),float3(.0046f,.0084f,.0112f),uv.y*uv.y);
    float band=uv.y-.066f*(1.f-abs(uv.x-.5f)*2.f);
    float2 aa=max(abs(s.dx),abs(s.dy));
    float drive=saturate(f.revFraction);
    bool shift=!ev && f.gear>0 && f.gear<6 && drive>f.readout.y-.044f;
    float x=(uv.x-.125f)/.75f;
    if(x>0.f && x<1.f) {
        // Fixed motor scale with a separate regenerative region. Combustion
        // shift lights use each engine's own threshold and ratio to redline.
        float height=ev?.046f:.036f+.022f*x;
        float d=abs(band-.675f);
        float edge=smoothstep(-aa.y,aa.y,height-d);
        float q=x*36.f;
        float notch=abs(fract(q)-.5f);
        float segment=1.f-smoothstep(.393f-16.f*aa.x,.393f+16.f*aa.x,notch);
        float3 tint;
        bool on;
        if(ev) {
            bool regen=x<.25f;
            on=regen?x>.25f+.25f*f.power.z:x<.25f+.75f*f.power.z;
            tint=regen?mint:float3(.05f,.398f,.726f);
            if(abs(x-.25f)<.0035f && d<.059f) color+=white*.61f;
        } else {
            float cutoff=f.readout.y;
            tint=x>cutoff-.039f?hot:x>cutoff-.158f?amber:mix(white,trim,.66f);
            on=x<drive;
        }
        color+=tint*edge*segment*(on?.82f:.063f);
        if(d<.007f && band<.675f) color+=tint*.055f;
        // Graduations in tenths separate from the 36 LED packages.
        float major=abs(fract(x*10.f+.5f)-.5f);
        if(band<.675f-height-.009f && band>.675f-height-.037f)
            color+=white*.37f*(1.f-smoothstep(.009f,.015f+aa.x*13.f,major));
    }
    if(uv.y>.768f) {
        // Digits above the central scale stay visible between the rim and hub.
        int readingValue=int(round(clamp(f.readout.x,-999.f,9999.f)));
        float3 lamp=ev && readingValue<0?mint:shift?amber:white;
        color+=lamp*reading(face,s,float2(.461f,.866f),float2(.0315f,.137f),readingValue);
        color+=lamp*.68f*marking(face,s,float2(.581f,.867f),float2(.084f,.193f),3,ev?2:1);
        uint warning=f.warning[0]|f.warning[1]|f.warning[2]|f.warning[3];
        bool brake=uv.x>.5f;
        uint affected=warning&(brake?uint(BrakeFade):uint(LowPressure|HotTread));
        if(affected) {
            float2 scale=float2(.024f,.062f);
            float2 p=(uv-float2(brake?.682f:.318f,.866f))/scale;
            float blur=max(.03f,.51f*max(aa.x/scale.x,aa.y/scale.y));
            color+=(brake || (affected&LowPressure)?hot:amber)*telltale(p,blur,brake);
        }
    }
    int speed=int(round(min(999.f,f.speedKmh)));
    // A fixed right edge keeps single- and double-digit speeds near the unit.
    float cx=speed<10?.442f:speed<100?.391f:.34f;
    color+=white*reading(face,s,float2(cx,.421f),float2(.102f,.49f),speed);
    color+=white*.62f*marking(face,s,float2(.554f,.322f),float2(.111f,.192f),3,0);
    float2 g=uv-float2(.702f,.423f);
    float3 gear=f.gear<0?hot:shift?amber:trim;
    float distance=length(max(float2(abs(g.x)*2.35f-.164f,abs(g.y-.015f)-.138f),0.f))-.023f;
    color+=gear*(.028f+.058f*float(shift))*(1.f-smoothstep(-aa.y,aa.y,distance));
    color+=gear*.35f*(1.f-smoothstep(.001f,.01f,abs(distance)));
    uint gearID=f.gear<0?11u:f.gear==0?12u:ev?10u:uint(f.gear);
    color+=gear*marking(face,s,float2(.702f,.435f),float2(.112f,.395f),2,gearID);
    if(uv.y<.246f) {
        for(uint i=0;i<3;++i) {
            uint bit=2u<<i;
            if((uint(f.readout.z)&bit)==0) continue;
            bool intervening=(uint(f.readout.w)&bit)!=0;
            float2 label=float2(.214f+.077f*i,.18f);
            color+=(intervening?amber:white*.22f)*marking(face,s,label,float2(.07f,.147f),3,i+3);
        }
        if(ev) {
            int charge=int(round(100.f*saturate(f.power.y)));
            float3 chargeLight=charge<=5?hot:charge<=15?amber:mint;
            color+=chargeLight*reading(face,s,float2(.687f,.151f),float2(.026f,.116f),charge);
            color+=chargeLight*marking(face,s,float2(.746f,.151f),float2(.032f,.121f),2,15);
            if(uv.y>.068f && uv.y<.087f && uv.x>.626f && uv.x<.771f)
                color+=chargeLight*(uv.x<.626f+.145f*f.power.y?.61f:.078f);
        }
    }
    return color;
}
float3 lapDisplay(float2 uv,constant FrameData& f,texture2d<half> face) {
    // Digits come from one immutable atlas. All times are integer ms rounded
    // once from the same state as the HUD. The line is visible in the cabin.
    float3 bright=float3(.30f,.372f,.425f),mint=float3(.019f,.437f,.297f);
    float3 black=float3(.0013f,.0032f,.0048f);
    uint phase=uint(f.comparison.w),lap=uint(f.timing.y);
    uint value=uint(f.timing.x);
    if(phase==0 && !f.race.w) value=uint(fmod(max(0.f,f.eyeTime.w),3600.f)*1000.f);
    float3 color=black+float3(.002f,.003f,.005f)*(1.f-uv.y);
    float2 p=uv;
    float2 dx=dfdx(uv),dy=dfdy(uv);
    LcdUV s={uv,dx,dy,false};
    uint glyph=16;
    float3 tint=bright;
    float2 spread=float2(1);
    if(uv.y<.258f) {
        bool left=uv.x<.5f;
        uint turn=uint(f.comparison.z);
        if(!left && !f.race.w) {
            for(uint j=0;j<3;++j) {
                float2 q=abs(uv-float2(.717f+j*.102f,.139f));
                if(q.x<.043f && q.y<.041f) color+=phase==2 && j<turn?mint*.92f:bright*.022f;
            }
        }
        if(f.race.w>0) {
            color+=bright*.43f*marking(face,s,float2(.299f,.135f),float2(.051f,.162f),2,14);
            color+=bright*.74f*reading(face,s,float2(.368f,.135f),float2(.063f,.167f),int(f.race.z));
            color+=bright*.70f*marking(face,s,float2(.656f,.135f),float2(.121f,.244f),3,7);
            color+=mint*reading(face,s,float2(.769f,.135f),float2(.069f,.19f),int(f.race.y));
            color+=bright*.44f*marking(face,s,float2(.822f,.135f),float2(.054f,.163f),2,14);
            color+=bright*reading(face,s,float2(.889f,.135f),float2(.065f,.173f),RivalCapacity+1);
        }
        spread=float2(.072f,.205f);
        p=(uv-float2(left?.042f:.504f,.028f))/spread;
        int col=int(floor(p.x));
        if(left && col>=0 && col<3) glyph=col==0?14:(col==1?(lap/10)%10:lap%10);
        else if(!left && col>=0 && col<2 && !f.race.w && phase==2) glyph=col?turn:15;
        tint=left?mint:bright;
        if(uv.y>.241f) color+=bright*.027f;
    } else if(uv.y<.679f) {
        spread=float2(.103f,.398f);
        p=(uv-float2(.0365f,.269f))/spread;
        int col=int(floor(p.x));
        if(col>=0 && col<9) {
            uint chars[]={value/600000,value/60000%10,10u,value/10000%6,value/1000%10,11u,
                          value/100%10,value/10%10,value%10};
            glyph=chars[col];
        }
    } else if(f.race.w>0) {
        // Keep the previous lap on the small row while the race clock runs.
        uint last=uint(f.timing.w);
        if(last>0) {
            spread=float2(.071f,.234f);
            p=(uv-float2(.221f,.704f))/spread;
            int col=int(floor(p.x));
            if(col>=0 && col<9) {
                uint chars[]={last/600000,last/60000%10,10u,last/10000%6,last/1000%10,11u,
                              last/100%10,last/10%10,last%10};
                glyph=chars[col];
            }
            tint=mint;
            color+=mint*marking(face,s,float2(.15f,.823f),float2(.066f,.193f),0,14);
        } else {
            uint position=uint(f.race.y);
            for(uint j=0;j<=RivalCapacity;++j) {
                float2 q=abs(uv-float2(.211f+j*.116f,.817f));
                bool here=j+1==position;
                if(q.x<.05f && q.y<(here?.042f:.017f)) color+=here?mint*.86f:bright*.105f;
            }
        }
    } else if(phase==2 && f.comparison.y>0) {
        int diff=int(f.comparison.x);
        uint t=uint(abs(diff));
        tint=diff>0?float3(.92f,.114f,.016f):(diff<0?mint:bright);
        color+=tint*.034f;
        spread=float2(.088f,.284f);
        p=(uv-float2(.104f,.692f))/spread;
        int col=int(floor(p.x));
        if(col>=0 && col<9) {
            uint n=uint(diff<0?13:12);
            uint digits[]={t>=1000000?n:16u,t>=1000000?t/1000000:(t>=100000?n:16u),
                t>=100000?t/100000%10:(t>=10000?n:16u),t>=10000?t/10000%10:n,
                t/1000%10,11u,t/100%10,t/10%10,t%10};
            glyph=digits[col];
        }
    } else {
        float2 a=(uv-float2(.161f,.666f))/float2(.678f,.345f);
        if(a.x>0 && a.x<1 && a.y<1) {
            float2 at=float2((a.x+phase)*.25f,.25f+.25f*a.y);
            color+=float(face.sample(branches,at,level(1.f)).r)*(phase==3?float3(1,.08f,.007f):mint);
        }
    }
    if(glyph<16 && p.y>0 && p.y<1) {
        float2 at=(float2(glyph,0)+float2(fract(p.x),p.y))/float2(16,4);
        float2 scale=1.f/(spread*float2(16,4));
        color+=float(face.sample(branches,at,gradient2d(dx*scale*.77f,dy*scale*.77f)).r)*tint;
    }
    return color;
}
// Dark bonded cover lens. The daylight strip follows the reflected sightline
// to the side glazing. The dash is shaded by a hood, the timer is exposed.
float3 coverLens(float3 image,Raster in,constant FrameData& f,bool timer) {
    float3 view=normalize(f.eyeTime.xyz-in.p);
    float3 n=normalize(in.n);
    float3 r=reflect(-view,n);
    float side=abs(dot(r,f.model[Body][0].xyz));
    float height=dot(r,f.model[Body][1].xyz);
    float window=smoothstep(.22f,.82f,side)*smoothstep(-.46f,.15f,height);
    float fresnel=.025f+.41f*powr(1.f-saturate(dot(view,n)),4.f);
    float3 glass=f.sky.rgb*fresnel*(.017f+window*(timer?.38f:.11f));
    float2 edge=min(in.uv,1.f-in.uv)*float2(2.f,1.f);
    float seal=smoothstep(.001f,.034f,min(edge.x,edge.y));
    return glass+image*(.49f+.51f*seal);
}
