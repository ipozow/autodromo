#include "MakeDriver.hpp"
#include "render/DriverRig.hpp"
using namespace autodromo;

namespace {
constexpr V3 X{1,0,0},Y{0,1,0},Z{0,0,1};
constexpr U32 graphite=0x292D35, black=0x151B24, flame=0xE94E17, pearl=0xDFDEDA;
float lobe(float x,float width) {return std::exp(-square(x/width));}
float super(float q,float n) {return std::copysign(std::pow(std::abs(q),n),q);}
void cushion(Builder& m,V3 p,V3 width,V3 raise,V3 depth,SurfaceStyle style,float curve=.78f,int cols=20) {
    auto start=m.mesh.vertices.size();
    m.patch(cols,12,[&](float u,float v){
        float a=tau*u,b=pi*(v-.5f);
        return p+(width*super(std::cos(a),curve)+depth*super(std::sin(a),curve))
            *super(std::max(0.f,std::cos(b)),curve)+raise*super(std::sin(b),curve);
    },V3{0,0,0},style);
    // Point the normals outwards even for a mirrored grip or a pole.
    for(auto j=start;j<m.mesh.vertices.size();++j) {
        auto& v=m.mesh.vertices[j];
        if(simd_dot(v.normal(),v.position()-p)<0) {v.nx=-v.nx;v.ny=-v.ny;v.nz=-v.nz;}
    }
}
// These patterns are cut in the coordinates of the glove, then lifted
// fractions of a millimetre off the same shaped surface as the underlay.
// Angles run around the member. The second coordinate follows its length.
template<class Shape>
struct Wrap {
    Builder& m;
    Shape point;
    float handedness;
    V3 normal(float a,float t) const {
        auto x=point(a+.008f,t,0)-point(a-.008f,t,0);
        auto y=point(a,saturate(t+.003f),0)-point(a,saturate(t-.003f),0);
        // Normalise the tangents before the cross, even the stitches and
        // fingertips need a stable normal on the submillimetre scale.
        return handedness*unit(simd_cross(unit(x),unit(y)));
    }
    void panel(int cols,int rows,auto pattern,float lift,SurfaceStyle material) const {
        for(int j=0;j<=rows;++j) for(int i=0;i<=cols;++i) {
            V2 uv{float(i)/cols,float(j)/rows};
            auto at=pattern(uv.x,uv.y);
            auto a=m.vertex(point(at.x,at.y,lift),normal(at.x,at.y),material,uv);
            if(j==0 || i==0) continue;
            auto b=a-cols-1;
            m.tri(b-1,b,a);m.tri(b-1,a,a-1);
        }
    }
    void band(int cols,int rows,float a0,float a1,float t0,float t1,float lift,SurfaceStyle material) const {
        panel(cols,rows,[&](float u,float v){return V2{std::lerp(a0,a1,u),std::lerp(t0,t1,v)};},lift,material);
    }
    void hem(int count,float t,V3 normalOut,SurfaceStyle material) const {
        auto p=[&](int i){return point(tau*i/count-pi,t,0);};
        auto center=m.vertex(.5f*(p(0)+p(count/2)),normalOut,material);
        for(int i=0;i<=count;++i) {
            auto next=m.vertex(p(i),normalOut,material);
            if(i) m.tri(center,next-1,next);
        }
    }
    void seam(auto path,int count,V2 offset,float lift,SurfaceStyle thread,float sink=.00023f) const {
        // Each thread rises out of the fabric, crosses a short span and
        // disappears under it. Round the ridge with a pair of long facets.
        for(int i=0;i<count;++i) {
            V2 a=path(float(i)/count),b=path((i+.727f)/count);
            auto n=normal(a.x,a.y);
            auto p=[&](V2 v){return point(v.x,v.y,lift);};
            auto raised=[&](V2 v){
                auto side=unit(p(v+offset)-p(v-offset));
                m.vertex(p(v-offset),unit(n-side*.69f),thread);
                m.vertex(p(v)+n*.00028f,n,thread);
                m.vertex(p(v+offset),unit(n+side*.69f),thread);
            };
            auto j=m.vertex(p(a)-n*sink,n,thread);
            raised(a+(b-a)*.18f);raised(b-(b-a)*.18f);
            m.vertex(p(b)-n*sink,n,thread);
            for(auto k:{j+1,j+2}) {
                m.tri(j,k,k+1);m.tri(k,k+3,k+4);
                m.tri(k,k+4,k+1);m.tri(k+4,k+3,j+7);
            }
        }
    }
};

// Cubic interpolation through hand-shaped sections in millimetres.
// xyz is the centre of the section, w the radius under the outer fabric.
template<std::size_t N>
V4 profile(const V4 (&sections)[N],float t) {
    float x=saturate(t)*(N-1);
    unsigned i=std::min(unsigned(x),unsigned(N-2));
    float f=x-i;
    V4 a=sections[i],b=sections[i+1];
    V4 v=(b-sections[i?i-1:0])*.5f,w=(sections[std::min(i+2,unsigned(N-1))]-a)*.5f;
    return (a+(v+((3*(b-a)-2*v-w)+(2*(a-b)+v+w)*f)*f)*f)*.001f;
}
void glove(Builder& m,float side,Part joint) {
    const auto textile=SurfaceStyle{Braid,graphite,joint},nappa=SurfaceStyle{Nappa,black,joint};
    const auto pad=SurfaceStyle{Suede,0x454B51,joint},red=SurfaceStyle{Braid,flame,joint};
    const auto piping=SurfaceStyle{Braid,pearl,joint},ivory=SurfaceStyle{Braid,0xD6D3CA,joint};
    auto local=[&](V3 p){return V3{p.x*side,p.y,p.z};};
    // Cross sections widen from the cuff to the row of metacarpal
    // joints. Tilt the long axis to lie flush against the steering rim.
    constexpr V4 sections[]={{22,-34,82,34},{21,-27,68,32},{16,-16,54,31},
                             {15,-6,42,29},{20,-1,31,24},{29,-1,18,13},{31,-1,12,5}};
    auto channel=[](float t){return .067f+.23f*(t-.406f);};
    auto palm=[&](float a,float t,float lift) {
        auto p=profile(sections,t);
        V3 across=unit(V3{0,.66f+.34f*t,.77f-.77f*t});
        float width=.034f+.014f*std::sin(t*pi*.74f)-.004f*t*t;
        float wrinkle=std::sin(54*t+2.6f*std::sin(2*a))*.00081f*square(1-t);
        // Metacarpal heads are offset along the grip. The tendons taper
        // towards the cuff and the thumb saddle folds into the first web.
        float spread=.023f*std::sin(2*a)+.033f*std::cos(a);
        float heads=lobe(a-.66f,.32f)+.92f*lobe(a-1.31f,.225f)
                   +.84f*lobe(a-1.758f,.226f)+.69f*lobe(a-2.31f,.264f);
        float knuckles=.0061f*heads*lobe(t-.684f-spread,.126f);
        // Angle the first two extensor tendons into the cuff. Their
        // spacing decreases as the flat knit opens over the knuckles.
        float pull=a+.89f*(.758f-t);
        float tensile=lobe(pull-.588f,.262f)+.85f*lobe(pull-1.237f,.242f);
        float tendon=.00242f*tensile*lobe(t-.487f,.248f);
        tendon-=.00123f*lobe(pull-.923f,.188f)*lobe(t-.547f,.224f);
        float web=a-channel(t);
        tendon-=.00245f*lobe(web,.131f)*lobe(t-.479f,.208f);
        float gather=t-.29f+.07f*std::sin(2*a);
        wrinkle+=lobe(a+.211f,.97f)*(.00108f*lobe(gather,.057f)-.0008f*lobe(gather+.061f,.042f));
        auto ca=super(std::cos(a),.85f),sa=super(std::sin(a),.85f);
        float saddle=lobe(t-.437f,.224f)*lobe(a+.815f,.432f);
        V3 thenar=V3{-.0108f,.003f,.004f}*saddle;
        float raised=lift+wrinkle+knuckles+tendon;
        float crest=lobe(t-.688f,.203f)*std::max(sa,0.f);
        V3 curl=V3{-.0016f,.0007f,.0037f}*crest;
        return local(xyz(p)+thenar+curl+X*sa*(p.w+raised)+across*ca*(width+raised)+Z*(.442f*knuckles));
    };
    // The yoke gathers between the padded rows, at the thumb web and
    // in the shallow channel under the centre seam. Keep the base hand
    // unchanged so the original palm still fits the leather grips.
    auto ribStart=[](float u){
        return .309f+.109f*(1-u)+.026f*std::sin(pi*u)+.007f*lobe(u-.623f,.158f);
    };
    auto yoke=[&](float a,float t,float h) {
        float u=(a+.491f)/1.311f;
        float edge=saturate(6.f*std::min(u+.093f,1.067f-u));
        float q=t-ribStart(u)+.009f*std::sin(a*7.f);
        auto crease=[](float dt) {return .00067f*lobe(dt,.032f)-.00041f*lobe(dt+.041f,.029f);};
        float ribs=edge*(crease(q-.058f)+crease(q-.179f));
        float fold=t-.275f+.078f*a+.027f*std::sin(5.f*a);
        float pinch=.00107f*lobe(fold,.037f)-.00037f*lobe(fold-.048f,.031f);
        float web=pinch*lobe(a+.296f,.419f);
        float seam=.00039f*lobe(a-channel(t),.068f)*lobe(t-.421f,.214f);
        return palm(a,t,h+ribs+web-seam);
    };
    Wrap back{m,yoke,side};
    // Blend the back of the hand into the gathered fabric at the wrist.
    // One continuous surface hides the joint when the sleeve and hand
    // point in different directions during a steering handover.
    auto lining=[&](float a,float t,float h) {
        return palm(a,t,h-.00102f*lobe(a-channel(t),.299f)*lobe(t-.486f,.208f));
    };
    constexpr int palmRows=22,knitRows=8;
    auto gathered=[&](float a,float v,float lift) {
        float row=(palmRows+knitRows)*v-knitRows;
        if(row>=0) return lining(a,row/palmRows,lift);
        float t=-row/knitRows;
        auto centre=local(xyz(profile(sections,0)));
        auto edge=lining(a,0,0)-centre;
        auto axis=unit(V3{0,-.77f,.66f});
        float fold=t+.074f*std::sin(2*a)-.062f*std::cos(a);
        float tuck=.0014f*lobe(fold-.14f,.127f)-.00165f*lobe(fold-.324f,.094f);
        float b=t*1.446f;
        return centre+edge*std::cos(b)+axis*(.023f*std::sin(b))
            +unit(edge)*(lift+tuck*std::sin(pi*t));
    };
    Wrap base{m,gathered,side};
    base.band(32,palmRows+knitRows,-pi,pi,0,1,0,textile);
    base.hem(32,0,unit(Z-Y),textile);
    base.hem(32,1,-Z,textile);
    // Bias-cut cream yoke, raised suede thumb saddle and piped welts.
    auto shoulder=[](float v){return .19f+.71f*v;};
    auto border=[](float v){return .822f+.233f*std::sin(v*pi)-.176f*v;};
    back.panel(26,29,[&](float u,float v){
        return V2{(2*u-1)*border(v),shoulder(v)-.036f*std::sin(pi*u)};
    },.00089f,ivory);
    auto stitch=[&](auto path,int count,V2 halfWidth,SurfaceStyle thread) {
        back.seam(path,count,halfWidth,.00124f,thread,.00069f);
    };
    for(float s:{-1.f,1.f}) {
        back.panel(2,16,[&](float u,float v){
            return V2{s*(border(v)-.035f+.084f*u),shoulder(v)};
        },.00135f,s>0?red:nappa);
        stitch([&](float v){return V2{s*(border(v)-.105f),shoulder(v)};},15,V2{.009f,0},pad);
    }
    // Both leaves of each rib return to the yoke on all four edges.
    // Follow the arch of the metacarpals and leave room to flex along
    // the seam between the index and middle finger.
    for(int j=0;j<3;++j) {
        float gutter=.426f+.021f*j;
        for(int k=0;k<2;++k) {
            auto leaf=[&](float u,float v,float h) {
                // Cluster samples along the rolled edges, leaving the
                // original chart coordinates for the line of stitches.
                auto arch=[](float t){return .766f*std::sin(pi*(t-.5f))+.234f*(2*t-1);};
                float x=arch(u),y=arch(v);
                float end=.038f*y*y;
                float s=std::lerp(k?gutter+.016f+end:end,k?1-end:gutter-.016f-end,.5f+.5f*x);
                float a=-.491f+1.311f*s,t=ribStart(s)+.121f*j+.034f*y*(1-.075f*x*x);
                float depth=std::sin(pi*u)*std::sin(pi*v)*(1+.436f*x*x+.378f*y*y);
                float bead=.000213f*lobe(v-.116f,.066f)-.000184f*lobe(v-.241f,.071f);
                return yoke(a,t,h+.000676f+.003364f*depth+bead*std::sin(pi*u));
            };
            Wrap quilt{m,leaf,side};
            quilt.band(9,8,0,1,0,1,0,j==2?red:pad);
            quilt.seam([](float t){return V2{.096f+.836f*t+.033f*std::sin(tau*t),.242f};},
                       k?6:5,V2{0,.0205f},.000123f,{Braid,j==2?0xF3986Cu:0x8B8D89u,joint},.00034f);
        }
    }
    stitch([&](float t) {
        float v=.223f+.514f*t;
        return V2{channel(v),v};
    },13,V2{.011f,0},{Braid,0x787973,joint});
    stitch([](float t){return V2{-.61f+1.23f*t,.242f-.026f*std::sin(pi*t)};},
           14,V2{0,.0043f},pad);
    auto digit=[&](const auto& curve,bool thumb,int index) {
        Part part=Part((thumb?ThumbLeft:DigitsLeft)+(joint==GloveRight));
        auto bind=[&](SurfaceStyle material){material.part=part;return material;};
        auto bone=[&](float t) {
            V4 p=profile(curve,t);
            if(!thumb) {
                // Follow the arc of the wheel. The little finger sits
                // lower, is shorter and tucks in before its neighbour.
                constexpr float heights[]{.0338f,.0118f,-.0101f,-.0313f};
                float h=heights[index];
                p.y+=h-.002f*t*index;
                p.x-=square(h)/.344f;
                p.z+=.0043f*std::abs(1-index)*square(1-t);
                // Leave the index clear of the instrument brow when the
                // knuckles lift and the fingertip swings around the rim.
                if(index==0) p.z+=.00173f*lobe(t-.644f,.107f);
                p.x+=(index==1?-.0015f:.0009f)*square(t);
                if(index==3) {
                    p.x+=.0076f*t*t;
                    p.z+=.0004f*t;
                    p.w*=.884f;
                }
            }
            return p;
        };
        // The final pad is a rounded cap. Align its frame once along the
        // distal phalanx so that the taper never curls back into itself.
        float cap=thumb?.919f:.8f;
        V4 end=bone(1.f),last=bone(cap);
        V3 distal=unit(xyz(end-last));
        auto skin=[&](float a,float t,float lift) {
            auto p=bone(t);
            V3 tangent=distal;
            if(t<cap) {
                float delta=thumb?.028f:.067f;
                auto axis=unit(xyz(bone(t+delta)-bone(saturate(t-delta))));
                float along=saturate((cap-t)/(thumb?.069f:.178f));
                tangent=unit(distal+(axis-distal)*along);
            } else {
                float arc=pi*.5f*(t-cap)/(1-cap);
                p=last+(end-last)*std::sin(arc);
                p.w=end.w+(last.w-end.w)*std::cos(arc);
            }
            V3 binormal=unit(simd_cross(tangent,Y)),top=simd_cross(binormal,tangent);
            float grip=thumb?-.63f:1.15f;
            float out=lobe(2*std::sin((a-grip)*.5f),1.084f);
            float flex=thumb?.453f:.327f;
            float jointRelief=.00145f*lobe(t-flex,.092f)-.00073f*lobe(t-flex-.104f,.049f);
            float padRelief=.00086f*lobe(t-.728f,.095f);
            float r=p.w+lift+out*(jointRelief+padRelief);
            // Slightly flattened contact surfaces and a rounded distal
            // pad instead of a circular tube tapering to a point.
            float exponent=1-.098f*lobe(t-.768f,.199f);
            float compression=thumb?(a>0?.905f:1.f)
                                   :1.f-(a>0?.252f:.09f)*lobe(t-.728f,.152f);
            float across=super(std::sin(a),exponent)*compression;
            float loft=super(std::cos(a),exponent)*(thumb?1.012f:1.f);
            return local(xyz(p)+(binormal*across+top*loft)*r);
        };
        Wrap finger{m,skin,side};
        int sides=thumb?19:14;
        finger.band(sides,thumb?30:24,-pi,pi,0,1,0,bind(nappa));
        finger.hem(sides,0,local(unit(xyz(bone(0)-bone(.02f)))),bind(nappa));
        finger.hem(sides,1,local(distal),bind(nappa));
        // The fourchettes between fingers are dark stretch fabric. Only
        // the backs of the digits have a second abrasion-resistant layer.
        float spin=thumb?-.63f:1.15f;
        finger.band(9,14,spin-1.09f,spin+1.09f,.03f,.716f,.00059f,bind(thumb?textile:index==0?ivory:pad));
        for(float s:{-1.f,1.f}) {
            float edge=spin+s*.926f;
            finger.band(1,14,edge-.057f,edge+.057f,.048f,.69f,.00097f,bind(s<0?red:piping));
        }
        if(thumb) {
            // A suede thumb cap, articulated pressure pads and an inset
            // crease at the interphalangeal joint.
            finger.band(11,8,spin-1.064f,spin+1.064f,.651f,.944f,.00078f,bind(pad));
            for(int k=0;k<2;++k) finger.panel(10,5,[&](float u,float v) {
                float y=.516f*k+.483f*v;
                float x=2*u-1;
                float w=.37f+.41f*std::sin(pi*std::pow(y,.77f))-.065f*square(2*v-1);
                return V2{spin+x*w,.458f+.31f*y+.019f*std::sin(pi*u)+x*x*(.014f-.026f*y)};
            },.00115f,bind(ivory));
            for(int j=0;j<2;++j) finger.panel(9,2,[&](float u,float v) {
                return V2{spin+(u-.5f)*1.44f,.316f+.072f*j+.031f*v+.026f*std::sin(pi*u)};
            },.00124f,bind(red));
            finger.seam([&](float t){return V2{spin-.779f,.151f+.154f*t};},
                        6,V2{.022f,0},.00128f,bind(piping));
            finger.seam([&](float t){return V2{spin-.835f,.48f+.279f*t};},
                        9,V2{.023f,0},.00122f,bind(piping));
        } else {
            finger.panel(8,5,[&](float u,float v){
                return V2{spin+(2*u-1)*(.54f+.24f*std::sin(pi*v)),.437f+.263f*v};
            },.00102f,bind(textile));
            for(int j=0;j<2;++j)
                finger.band(7,1,spin-.69f,spin+.69f,.32f+.061f*j,.351f+.061f*j,.0011f,bind(nappa));
        }
    };
    constexpr V4 fingers[]={{20,0,29,12},{30,0,23,11.9f},{35,0,11,11.5f},{36,0,-2,11.6f},
                            {31,0,-14,10.6f},{23,0,-23,10.6f},{9,0,-31,10.3f},{-4,0,-33.4f,9.6f},
                            {-11,0,-33.7f,8.2f},{-17,1,-31,6.f},{-19,2,-28.5f,.12f}};
    for(int i=0;i<4;++i) digit(fingers,false,i);
    constexpr V4 thumb[]={{6,-12,56,20},{-4,-2,55,20.8f},{-14,9,52,20},{-23,16,48,18.7f},
                          {-32,22,44,16.4f},{-39,27,38,16.2f},{-43,34,32,14.5f},{-46,42,26,13.4f},
                          {-47.8f,49,19,13.8f},{-48,53.5f,12,13.6f},{-47,56.5f,3,12.2f},
                          {-45.5f,57.4f,-3.5f,8.6f},{-44,57,-7,.14f}};
    digit(thumb,true,0);
}
void sleeve(Builder& m,Part joint,float length,bool wrist) {
    auto outside=SurfaceStyle{Braid,graphite,joint},dark=SurfaceStyle{Nappa,black,joint};
    auto red=SurfaceStyle{Braid,flame,joint},trim=SurfaceStyle{Braid,pearl,joint};
    float r0=wrist?.053f:.067f,r1=wrist?.041f:.054f;
    // A compressed weave first rises in front of a fold, then turns
    // into its shadow. Vary the bias across the circumference.
    auto pleat=[](float x) {return lobe(x+.84f,1.12f)-.79f*lobe(x-.48f,.78f);};
    auto point=[&](float a,float t,float extra) {
        float fold=.0024f*std::sin(25*t+2.9f*std::cos(a))+.0021f*std::sin(11*t+1.8f*std::sin(a));
        float elbow=t-.142f+.071f*std::cos(2*a)-.026f*std::sin(a);
        float twist=t-.316f-.072f*std::sin(a)-.037f*std::cos(3*a);
        fold+=.0036f*pleat(elbow/.042f)+.0031f*pleat(twist/.037f);
        if(wrist) {
            fold+=.0035f*pleat((t-.451f+.079f*std::sin(2*a))/.037f);
            fold+=.0028f*pleat((t-.498f-.037f*std::cos(3*a))/.034f);
        }
        float r=std::lerp(r0,r1,t)+fold*(1.f-.74f*t)+extra;
        // Cloth on the back of the upper arm is pressed against the
        // seat bolsters. Bias the profile towards the front of the suit.
        float depth=std::cos(a)*r*.94f;
        if(!wrist && depth<0) depth*=.57f;
        return V3{-std::sin(a)*r,depth,t*length};
    };
    Wrap fabric{m,point,1.f};
    int rows=wrist?24:23;
    float end=wrist?.813f:1.f;
    fabric.band(wrist?28:22,rows,-pi,pi,0,end,0,outside);
    if(!wrist) fabric.hem(22,1,Z,outside);
    cushion(m,V3{0,0,0},X*r0,Y*(wrist?r0:.056f),Z*(wrist?.035f:r0),outside,1.f,16);
    for(float s:{-1.f,1.f}) {
        fabric.band(4,rows,s*.69f,s*1.14f,0,end,.0012f,red);
        fabric.band(2,rows,s*.548f,s*.61f,0,end,.0013f,trim);
    }
    if(!wrist) return;
    // Flared gauntlet over the elastic sleeve. Its shape follows the
    // forearm through a steering handover independently of the glove.
    auto cuff=[&](float a,float t,float lift) {
        float wave=.0014f*std::sin(2*pi*t+2.f*std::sin(a))+.00067f*std::sin(17*t+1.84f*std::sin(2*a));
        float gather=t-.581f+.063f*std::sin(2*a)+.021f*std::cos(4*a);
        float flare=t-.17f-.064f*std::sin(2*a)+.019f*std::cos(3*a);
        wave+=.00212f*pleat(gather/.055f)+.00136f*pleat(flare/.058f);
        float bias=t-.337f-.091f*std::sin(2*a)-.029f*std::cos(3*a);
        wave+=.00165f*pleat(bias/.062f)*lobe(std::abs(a)-1.025f,.472f);
        wave+=.0035f*lobe(t-.993f,.036f)*(.67f+.33f*std::cos(a));
        float r=.054f-.0134f*t+.003f*t*t+wave+lift;
        // A biased cut draws the front of the cuff down over the suit.
        // The curve fades into the wrist so the palm can turn inside it.
        float hem=-.0047f*std::cos(2*a)+.00135f*std::cos(3*a)-.0021f*std::cos(a);
        float hook=joint==ForeLeft?-1.f:1.f;
        hem+=hook*.002f*std::sin(2*a);
        float closure=.0027f*std::sin(a*2+.7f)*lobe(t-.847f,.123f);
        float height=length*(.568f+.427f*t)+hem*square(1-t)+closure;
        return V3{-std::sin(a)*r,std::cos(a)*r*.932f,height};
    };
    Wrap guard{m,cuff,1.f};
    guard.band(36,22,-pi,pi,0,1,0,dark);
    // Roll the lower binding over the trimmed edge and continue its
    // underside into the sleeve. The opening is visible in a handover.
    auto foldOver=[&](float a,float t,float lift) {
        float angle=t*pi;
        return cuff(a,0,.00138f-.0024f*(1-std::cos(angle))+lift)-Z*(.0024f*std::sin(angle));
    };
    Wrap binding{m,foldOver,-1.f};
    binding.band(32,4,-pi,pi,0,1,0,red);
    auto inside=[&](float a,float t,float lift) {
        auto p=foldOver(a,1,lift),q=point(a,p.z/length+.029f,lift-.002f);
        return p+(q-p)*t;
    };
    Wrap facing{m,inside,-1.f};
    facing.band(32,1,-pi,pi,0,1,0,dark);
    // Curl the throat into the knit instead of presenting a flat cut.
    auto throat=[&](float a,float t,float lift) {
        float b=.5f*pi*t;
        return cuff(a,1,lift-.012f*(1-std::cos(b)))+Z*(.0034f*std::sin(b));
    };
    Wrap welt{m,throat,1.f};
    welt.band(36,3,-pi,pi,0,1,0,dark);
    welt.hem(36,1,Z,dark);
    for(float s:{-1.f,1.f}) {
        guard.panel(15,16,[&](float u,float v){
            return V2{s*(.36f+.185f*std::sin(v*pi)+1.41f*u),.075f+.614f*v+.056f*u};
        },.00085f,trim);
        guard.panel(2,15,[&](float u,float v){
            return V2{s*(.41f+.185f*std::sin(v*pi)+.105f*u),.083f+.618f*v};
        },.00142f,red);
        guard.seam([&](float t){return V2{s*(.32f+.185f*std::sin(t*pi)),.078f+.616f*t};},
                   19,V2{.009f,0},.00106f,trim);
    }
    // The three woven strokes are the same mark as the wheel boss.
    for(int i=-1;i<=1;++i)
        guard.panel(2,5,[&](float u,float v){
            return V2{.195f*i+.12f*(u-.5f)-.188f*(v-.5f),.274f+.212f*v};
        },.00138f,i==-1?red:trim);
    guard.band(32,2,-pi,pi,0,.064f,.00138f,red);
    guard.band(32,1,-pi,pi,.055f,.075f,.00192f,trim);
    // Turn both edges of the fastening back into the cuff. The rounded
    // hook-and-loop tab overlaps the band at the back of the wrist.
    auto strap=[&](float a,float t,float lift) {
        float edge=saturate(8*std::min(t,1-t));
        return cuff(a,.708f+.264f*t,lift-.0004f+.0027f*edge);
    };
    Wrap fastening{m,strap,1.f};
    fastening.band(36,8,-pi,pi,0,1,0,outside);
    guard.band(36,1,-pi,pi,.742f,.771f,.00286f,dark);
    guard.band(36,1,-pi,pi,.899f,.93f,.00292f,red);
    auto flap=[](float u,float v) {
        float tip=.356f-.179f*square(square(2*v-1));
        return V2{std::lerp(-1.54f,tip,u),.733f+.204f*v};
    };
    guard.panel(12,6,flap,.00352f,dark);
    guard.seam([&](float t){return flap(.051f+.798f*t,.177f);},
               18,V2{0,.0037f},.00412f,trim);
    guard.seam([&](float t){return flap(.971f,.115f+.799f*t);},
               5,V2{.009f,0},.00412f,trim);
    guard.seam([&](float t){return V2{.253f+1.46f*t,.759f};},
               17,V2{0,.0037f},.00351f,{Braid,0xA9AAA7,joint});
    guard.band(3,4,.073f,.186f,.759f,.91f,.00412f,red);
}
}
namespace {
void racer(Builder& m) {
    auto suit=SurfaceStyle{Braid,graphite,Torso},belt=SurfaceStyle{Braid,0x93331D,Torso};
    V3 chest{pilot::wheel.x,.73f,.393f};
    cushion(m,chest,X*.192f,Y*.175f,Z*.103f,suit,.68f);
    cushion(m,chest+Y*.133f,X*.103f,Y*.071f,Z*.094f,suit);
    for(float side:{-1.f,1.f}) {
        V3 a=chest+V3{side*.134f,.107f,-.064f};
        V3 b=chest+V3{side*.049f,-.145f,-.109f};
        m.beam(a,b,.056f,.012f,belt,Z);
        m.beam(a,a+Z*.162f+Y*.049f,.056f,.013f,belt);
        m.box(.65f*a+.35f*b-Z*.006f,V3{.061f,.034f,.013f},{Rim,0x6E6F72,Torso});
    }
}
void crashHelmet(Builder& m) {
    constexpr SurfaceStyle enamel{HelmetShell,0xE7E9F0,Helmet},smoke{Visor,0x263C52,Helmet},
        gasket{Rubber,0x10141B,Helmet},alloy{Polished,0x87959B,Helmet},
        carbon{Carbon,0x1A202A,Helmet},satin{Anodized,0xB6C4D1,Helmet};
    const auto p=pilot::helmet;
    // The guard projects below the visor. The occipital part retreats
    // at the same height to leave room for the collar and the headrest.
    auto shell=[&](float a,float h,float lift) {
        float sn=std::sin(a),cs=std::cos(a);
        float jaw=lobe(h+.60f,.31f);
        float r=std::pow(std::max(0.f,1-h*h),.413f);
        float width=.134f-.012f*jaw+.004f*lobe(h-.38f,.29f);
        float depth=.156f+.006f*cs+.026f*jaw*cs;
        V3 outward{sn*r,h,-cs*r};
        return p+V3{width*sn*r,.145f*h,-cs*depth*r-.018f*jaw}+outward*lift;
    };
    auto start=m.mesh.vertices.size();
    m.patch(68,30,[&](float u,float v) {
        return shell(pi-tau*u,std::sin(std::lerp(-1.21f,pi*.5f,v)),0);
    },V3{},enamel);
    for(auto j=start;j<m.mesh.vertices.size();++j) {
        auto& v=m.mesh.vertices[j];
        v.u=pi-tau*v.u;
        v.v=(v.y-p.y)/.145f;
        if(v.v>.999f) {v.nx=0;v.ny=1;v.nz=0;}
    }
    auto trim=[&](float h,float height,float lift,SurfaceStyle mat) {
        m.patch(60,3,[&](float u,float v){return shell(pi-tau*u,h+height*v,lift);},V3{},mat);
    };
    trim(-.929f,.112f,.0023f,gasket);
    trim(-.824f,.029f,.0029f,carbon);
    // Raised, curved polycarbonate. Taper both edges around the pivot.
    auto shield=[&](float a,float v,float margin,float lift) {
        float q=std::abs(a);
        float corner=saturate((q-1.03f)/.45f);
        float top=.343f-.079f*square(std::sin(a))-.117f*corner*corner;
        float base=-.177f-.105f*square(std::sin(a))+.191f*corner*corner;
        return shell(a,std::lerp(base-margin,top+margin,v),lift+.006f*std::cos(a)*std::sin(v*pi));
    };
    auto lens=[&](float arc,float margin,float depth,SurfaceStyle mat) {
        m.patch(54,10,[&](float u,float v){
            return shield((1.f-2.f*u)*arc,v,margin,depth);
        },V3{},mat);
    };
    lens(1.53f,.039f,.0038f,gasket);
    lens(1.49f,0,.0063f,smoke);
    // The extrusion of the clear panel is visible at both seals.
    for(float rim:{0.f,1.f}) {
        m.patch(54,1,[&](float u,float v){
            return shield((1.f-2.f*u)*1.49f,rim,.016f*v,.0063f-.0025f*v);
        },Y*(2*rim-1),carbon);
    }
    for(float side:{-1.f,1.f}) {
        V3 pivot=p+V3{side*.131f,.002f,-.008f};
        auto disc=[&](float from,float to,float radius,SurfaceStyle material,int sides=16){
            m.tube(pivot+X*side*from,pivot+X*side*to,radius,material,sides);
        };
        disc(0,.011f,.022f,gasket,22);
        disc(.010f,.013f,.016f,satin,20);
        disc(.012f,.014f,.0115f,carbon,20);
        disc(.013f,.016f,.0057f,alloy,8);
        disc(.015f,.0165f,.003f,gasket,6);
        auto tab=shield(side*.85f,.29f,0,.007f);
        V3 normal{side*.70f,0,-.71f};
        m.tube(tab,tab+normal*.004f,.004f,alloy);
        m.tube(tab+normal*.004f,tab+normal*.005f,.0057f,carbon);
        // Staggered vents on either side of the chin bar.
        for(int row=0;row<3;++row) {
            m.patch(7,2,[&](float u,float v) {
                float a=side*(.055f+u*(.233f-.036f*row));
                return shell(a,-.405f-.085f*row+.038f*v-.041f*u,.0019f);
            },-Z,gasket);
        }
        m.patch(11,3,[&](float u,float v) {
            return shell(side*(.50f+.49f*u),-.492f-.064f*u+.062f*v,.0021f);
        },-Z,carbon);
        // The upper extractors stand proud of the crown. Their front
        // edges are recessed into a black opening below the fairing.
        auto intake=[&](float u,float v,float extra) {
            auto a=side*(.436f+.27f*(u-.5f)+.32f*v);
            float h=.621f+.296f*v;
            return shell(a,h,.0013f+extra*(1.f-.8f*v)*std::sin(pi*u));
        };
        m.patch(10,8,[&](float u,float v){return intake(u,v,.0095f);},Y,carbon);
        m.patch(10,2,[&](float u,float v){return intake(u,0,v*.0095f);},-Z,gasket);
        // Attachment for the head-and-neck restraint.
        auto bolt=shell(side*2.36f,-.459f,.0025f);
        auto axis=V3{.68f*side,-.34f,.65f};
        m.tube(bolt-axis*.003f,bolt+axis*.005f,.011f,satin);
        m.tube(bolt+axis*.004f,bolt+axis*.006f,.0063f,carbon);
    }
}

}

void makeDriver(Builder& m) {
    racer(m);
    crashHelmet(m);
    for(int j=0;j<2;++j) {
        glove(m,j?1.f:-1.f,Part(GloveLeft+j));
        sleeve(m,Part(UpperLeft+j),pilot::upperLength,false);
        sleeve(m,Part(ForeLeft+j),pilot::foreLength,true);
    }
}
