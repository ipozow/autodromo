#pragma once
// The model tests evaluate the same rest-space deformation as the race,
// shadow, reflection, inspection and ghost passes. Distances are in metres.
#ifndef __METAL_VERSION__
#include "core/Math.hpp"
#include "render/Materials.h"
namespace autodromo::impact {
using float2=V2;
using float3=V3;
using float4=V4;
using std::abs;
using std::cos;
using std::floor;
using std::sin;
using std::sqrt;
using std::max;
using std::min;
inline float dot(float3 a,float3 b) {return simd_dot(a,b);}
inline float smoothstep(float a,float b,float x) {
    float t=saturate((x-a)/(b-a));
    return t*t*(3-2*t);
}
#endif

// Peak normal delta V is in m/s. At or below the head-on retirement
// threshold the supplemental deformation is exactly zero, even after
// many smaller impacts add up to a fully compressed panel.
inline float failureLoad(float peakDeltaV) {
    return smoothstep(17.f,44.f,peakDeltaV);
}
inline float3 foldedMirror(float3 p,float side,float damage,float peakDeltaV=0.f) {
    if(damage==0) return p;
    // Under a brush the complete bracket pivots at the foot. Once the
    // inner mount fails the load transfers to the outer part of the stem.
    // Swing the lens, gasket and shell about the same hinge.
    float hit=smoothstep(.03f,.96f,damage);
    float failed=failureLoad(peakDeltaV)*smoothstep(.58f,.96f,damage);
    float3 foot={side*(.753f+.035f*failed),.765f+.011f*failed,-.668f+.013f*failed};
    float3 q=p-foot;
    float yaw=.54f*hit-.353f*failed,roll=.244f*hit+.754f*failed;
    float c=cos(yaw),s=sin(yaw);
    float x=c*side*q.x-s*q.z,z=s*side*q.x+c*q.z;
    c=cos(roll);s=sin(roll);
    return foot+float3{side*(c*x+s*q.y),c*q.y-s*x,z};
}

inline float3 bentWing(float3 p,float4 panels) {
    if(panels.y==0) return p;
    // Both decks carry their pylons just aft of the glass. Pitch the
    // whole aerofoil about those mounts rather than crushing its tips.
    float3 mount={0,.839f,1.774f};
    float3 q=p-mount;
    float hit=panels.y;
    float c=cos(.136f*hit),s=sin(.136f*hit);
    float y=c*q.y-s*q.z,z=s*q.y+c*q.z;
    float yaw=.068f*hit*(panels.w-panels.z);
    c=cos(yaw);s=sin(yaw);
    return mount+float3{c*q.x+s*z,y+.026f*hit,c*z-s*q.x-.079f*hit};
}

// Compact, non-periodic folds. The support distance varies with the
// direction of the impact, without introducing an oscillating edge.
inline float buckle(float d,float halfWidth) {
    return max(0.f,1.f-abs(d)/halfWidth);
}
inline float flankLoad(float z,float4 panels) {
    float center=.82f*(panels.y-panels.x);
    return 1.f-.83f*smoothstep(.28f,2.48f,abs(z-center));
}
inline float3 shellPoint(float3 p,unsigned material,float2 uv,float4 panels,float4 tyres,float peakDeltaV=0.f) {
    if(max(max(panels.x,panels.y),max(panels.z,panels.w))<=0) return p;
    float u=uv.x;
    float x=abs(p.x),d=abs(p.z);
    float side=p.x<0?-1.f:1.f;
    float flank=p.x<0?panels.z:panels.w;
    if(u==float(DoorMirror) || (material==Mirror && x>.5f)) return foldedMirror(p,side,flank,peakDeltaV);
    bool liner=u==float(WheelLiner);
    if(material==Glass || u==float(SafetyCell) || (!liner && x<.79f && p.z>=-1.09f && p.z<=1.54f)) return p;
    if(u==float(RearWing)) return bentWing(p,panels);

    bool front=p.z<0;
    float hit=front?panels.x:panels.y;
    float skew=panels.w-panels.z;
    float failure=front?failureLoad(peakDeltaV)*smoothstep(.61f,.986f,hit):0.f;
    // Round lamp cans have a rigid bezel. Sample the support panel at
    // each mounting centre so the lens can tip into the crushed housing.
    bool lamp=u==float(Projector) || u==float(TailInboard) || u==float(TailOutboard);
    float3 offset={0,0,0};
    if(lamp) {
        if(hit<=0) return p;
        float3 centre=front?float3{side*.622f,.498f,-2.124f}:
            (u==float(TailInboard)?float3{side*.42f,.621f,2.11f}:float3{side*.636f,.637f,2.1f});
        offset=p-centre;
        p=centre;x=abs(p.x);d=abs(p.z);
    } else if(u<float(Tailpipe)) {
        if(hit<=0) return p;
        offset=float3{p.x-uv.y,p.y-(float(Tailpipe)-u),0};
        p-=offset;x=abs(p.x);
    }
    float3 q=p;
    if(hit>0 && d>(front?1.09f:1.54f)) {
        // Compression follows the front or rear rails. Leave more room
        // around the wheel pockets, tapering to zero at the safety cell.
        float arch=smoothstep(.48f,.83f,x);
        float pressure=hit*(.96f+.28f*skew*p.x);
        float upper=smoothstep(.345f,.638f,p.y);
        float core=front?.474f*smoothstep(1.09f,2.37f,d):.319f*smoothstep(1.54f,2.38f,d);
        float outer=front?.017f*smoothstep(1.09f,1.725f,d)+.278f*smoothstep(1.707f,2.382f,d)
                         :.227f*smoothstep(1.78f,2.36f,d);
        float travel=core+(outer-core)*smoothstep(.403f,.645f,x);
        // The bumper bows between the rails. One diagonal crush line
        // crosses the grille and splitter, strongest on the loaded side.
        float fascia=smoothstep(1.76f,2.12f,d);
        float line=p.x-.276f*skew+.643f*(p.y-.36f);
        float crease=buckle(line,.296f);
        float bow=.042f*crease-.027f*buckle(line+.32f,.221f);
        travel+=fascia*(bow+.035f*(.51f-upper))*hit;
        q.z+=(front?1.f:-1.f)*pressure*travel;
        q.y+=pressure*fascia*((.028f+.056f*crease+.036f*skew*p.x)*(1-upper)-.031f*upper);

        // A broad buckle meets the cowl at zero slope. The sharp ridge
        // develops only once the hood or deck has used its elastic travel.
        float apex=front?1.614f:1.964f;
        float ridge=d-apex+.083f*p.x-.143f*skew*p.x+.074f*x;
        float swell=1.f-smoothstep(.015f,front?.527f:.403f,abs(ridge));
        float fold=.107f*swell+hit*(.097f*buckle(ridge,.207f)-.035f*buckle(ridge-.276f,.142f));
        float hinge=smoothstep(front?1.09f:1.54f,front?1.36f:1.79f,d);
        q.y+=pressure*upper*hinge*(1.f-.764f*arch)*fold*(front?1.f:.619f);
        // A glancing blow compresses the shoulder diagonally. The
        // lower edge turns upward after the splitter exhausts its travel.
        if(front && hit>.365f) {
            float load=flank*smoothstep(.365f,.97f,hit);
            float diagonal=d-1.862f+.421f*(p.y-.489f)+.291f*(x-.877f);
            float flange=load*smoothstep(.716f,.949f,x)*smoothstep(.233f,.495f,p.y);
            float inward=buckle(diagonal,.177f);
            q.x-=side*.038f*flange*inward;
            q.y+=flange*(.032f*buckle(diagonal-.113f,.156f)-.046f*inward);
            if(!liner) {
                float bridge=smoothstep(.437f,.607f,x)*(1.f-smoothstep(.649f,.878f,x));
                q.y+=.032f*load*upper*bridge*hinge*(1.f-smoothstep(.051f,.255f,abs(d-1.31f)));
            }
            float tip=load*smoothstep(.716f,1.022f,x)*smoothstep(1.665f,2.146f,d);
            q.y+=.107f*tip*(1.f-smoothstep(.105f,.439f,p.y));
        }
        if(u==float(Bonnet)) {
            // Once the latch yields the leading edge comes free, with
            // a larger opening on the impacted side. Keep the hinges
            // seated at the base of the windscreen.
            float release=smoothstep(.31f,.98f,hit)*smoothstep(1.14f,1.96f,d);
            q.y+=release*(.097f+.093f*skew*p.x+.024f*crease);
            q.z+=release*(.041f+.016f*skew*p.x);
            q.x-=release*.018f*skew;
            float diagonal=d-1.909f+(.247f-.114f*skew)*p.x+.057f*x;
            float returnFold=.061f*(1.f-smoothstep(.008f,.165f,abs(diagonal)))-
                             .018f*(1.f-smoothstep(.006f,.146f,abs(diagonal+.165f)));
            q.y+=release*returnFold*(1.f-smoothstep(.452f,.62f,x));
            if(failure>0) {
                float roll=1.f-smoothstep(.015f,.29f,abs(ridge));
                // The free leading edge turns down at the loaded rail.
                // A diagonal kink crosses the crown, stopping short of
                // the return on the unloaded side and both hinges.
                float axis=p.x-.054f-.208f*skew+(.103f-.574f*skew)*(d-1.635f);
                float rail=smoothstep(.281f,.585f,x)*saturate(.42f+.84f*skew*p.x);
                float cut=buckle(axis,.255f);
                float rise=.84f+.316f*skew*p.x;
                float crest=.104f*rise-.086f*cut-.053f*rail;
                float lip=.043f*rise-.068f*rail-.027f*cut+.021f*buckle(axis+.236f,.171f);
                q.y+=failure*(roll*hinge*crest+release*lip);
                q.z+=failure*.051f*release;
            }
        }
    }

    // As the rail yields the wheel is pushed towards the sill. Carry
    // the lower quarter with the loaded upright instead of folding
    // either lip through the tread. The opposite arch gets little travel.
    if(hit>0 && (liner || x>.79f) && d>.496f && d<2.32f) {
        unsigned tire=(front?0u:2u)+(p.x>0?1u:0u);
        float edge=liner?smoothstep(.436f,.642f,x):smoothstep(.79f,.868f,x);
        float press=hit*max(flank,tyres[tire])*edge;
        float shift=press*smoothstep(.496f,.821f,d)*(1.f-smoothstep(front?1.69f:1.79f,2.32f,d));
        q.z+=(front?.11f:-.11f)*shift*(1.f-smoothstep(.519f,.812f,p.y));
        q.y+=.034f*press*smoothstep(.344f,.68f,p.y)*(1.f-smoothstep(.216f,.459f,abs(d-(front?1.29f:1.39f))));
    }
    if(liner && p.y>.511f && x<.895f) {
        float inset=smoothstep(.511f,.672f,p.y)*(1.f-smoothstep(.736f,.895f,x));
        float tuck=front?tyres[p.x<0?0:1]*(1.f-smoothstep(.233f,.441f,abs(d-1.206f))):0.f;
        tuck*=smoothstep(.601f,.701f,x);
        q.y+=inset*hit*(.018f-.061f*tuck);
    }
    if(flank>0 && x>.79f) {
        // A wide intrusion below the window waist, with two local folds
        // meeting the sill. Keep the door card and upper safety cell clear.
        float weight=flank*smoothstep(.79f,1.025f,x)*flankLoad(p.z,panels);
        float h=p.y-.405f-.085f*p.z;
        float seam=p.z+.344f+.59f*(panels.x-panels.y)+.61f*h;
        float line=buckle(h+.16f*abs(seam),.127f);
        float dent=.052f+.04f*buckle(h,.369f)+.022f*line+.032f*buckle(seam,.195f);
        q.x-=side*weight*dent;
        float sill=.054f*flank*buckle(seam,.416f)*(1.f-smoothstep(.152f,.41f,p.y));
        q.y+=weight*(.028f*line-.023f*smoothstep(.164f,.428f,p.y)+sill);
    }
    float corner=0;
    if(failure>0 && d>1.58f) {
        float weight=.514f+.486f*flank-.342f*max(0.f,-side*skew);
        corner=failure*weight*smoothstep(.287f,.821f,abs(q.x));
        float panel=failure*flank*smoothstep(.58f,.865f,abs(q.x));
        float dent=-q.z-1.806f+.243f*(abs(q.x)-.849f)+.207f*(q.y-.356f);
        float angular=.024f*buckle(dent,.122f)-.043f*buckle(dent-.143f,.168f);
        q.y+=panel*angular*smoothstep(.129f,.399f,q.y);
        if(u==float(BumperCover)) {
            // The bumper skin remains attached near the centre and at
            // the splitter. Peel its outer upper corner clear of the
            // light carrier, revealing the inner panel and reinforcer.
            float top=smoothstep(.134f,.542f,q.y);
            q+=float3{side*.047f,-.119f,-.053f}*(corner*top);
            // The outboard splitter tip curls back against the return.
            float tuck=corner*smoothstep(.817f,1.072f,abs(q.x));
            q+=float3{-side*.079f,.019f,.034f}*tuck;
        } else if(u==float(LampCluster) || lamp) {
            // The outboard mount has let go. The failed optical unit
            // tucks down and back into the housing behind the cover.
            q+=float3{-side*.024f,-.118f,.082f+(lamp?.043f:0.f)}*corner;
        }
    }
    if(lamp) {
        float angle=(front?.525f+.097f*skew*side:(u==float(TailInboard)?-.133f:-.24f))*hit;
        angle+=.428f*corner;
        float c=cos(angle),s=sin(angle);
        float xTurn=c*offset.x+side*s*offset.z,zTurn=c*offset.z-side*s*offset.x;
        float pitch=(front?-.14f:.05f)*hit-.368f*corner;
        c=cos(pitch);s=sin(pitch);
        q+=float3{xTurn,c*offset.y-s*zTurn,c*zTurn+s*offset.y+(front?-.011f:.01f)*hit};
    } else if(u<float(Tailpipe)) q+=offset;
    return q;
}

inline float3 shellPoint(float3 p,unsigned material,float2 uv,float4 panels) {
    return shellPoint(p,material,uv,panels,float4{0,0,0,0});
}
// One short sector of the outside rim and rubber bead folds inwards.
// Work in spinning wheel space and keep the rotor, tread radius and
// load-bearing contact patch independent of the cosmetic bend.
inline float3 bentRim(float3 p,unsigned wheel,float deflation,float peakDeltaV) {
    if(peakDeltaV<=17.f || deflation<=0) return p;
    float side=(wheel&1u)?1.f:-1.f;
    float x=side*p.x-.814f;
    if(x<=.071f) return p;
    float y=p.y-.344f,z=p.z-(wheel<2?-1.29f:1.39f);
    float r=sqrt(y*y+z*z);
    if(r<=.19f || r>=.299f) return p;
    float arc=smoothstep(.803f,.986f,(.35f*y-.936f*z)/r);
    float band=smoothstep(.19f,.245f,r)*(1.f-smoothstep(.264f,.299f,r));
    float fold=deflation*failureLoad(peakDeltaV)*smoothstep(.071f,.13f,x)*arc*band;
    return p-float3{side*.014f,.017f*y/r,.017f*z/r}*fold;
}
// Match Suspension::load. The mesh radius already includes the static
// corner load. Only the difference from that load moves the footprint.
// A bent, tilted rim sets a hard lower bound for a fully crushed sidewall.
inline float flatRadius(float weight,float preload,float compression) {
    return max(.269f+.020f*weight,.344f-.051f*weight+preload-compression);
}
inline float3 flatTyre(float3 p,unsigned wheel,float3 localUp,float weight=1.f,
                      float preload=0.f,float compression=0.f) {
    if(weight<=0 && preload<=0 && compression<=0) return p;
    float3 hub={(wheel&1u)?.814f:-.814f,.344f,wheel<2?-1.29f:1.39f};
    float3 q=p-hub;
    float depth=-dot(q,localUp);
    if(weight<=0 && depth<=.145f) return p;
    float r=sqrt(q.y*q.y+q.z*q.z);
    float wall=smoothstep(.262f,.331f,r);
    float radius=flatRadius(weight,preload,compression);
    float travel=.344f-.051f*weight+preload-radius;
    // Release the full preload even at half a facet of wheel rotation.
    float contact=smoothstep(.145f,min(radius,.341f),depth);
    // The water channels retain their molded depth as the lands flatten.
    float channel=min(.005f,max(0.f,.344f-r))*(1.f-smoothstep(.094f,.111f,abs(q.x)));
    q.x*=1.f+wall*(weight*(.024f+.19f*contact)+min(travel,.038f)*1.74f*contact);
    q.yz*=1.f+wall*(-.026f*weight+contact*(preload-.60f*travel)/.344f);
    // Round the edges of a planar contact patch. Keep the bead, caliper
    // and hub at the locations dictated by the unsprung mass.
    float through=-dot(q,localUp)-radius+channel;
    float width=max(.00001f,.013f*weight+.16f*travel);
    float shoulder=min(2.f*width,max(0.f,through+width));
    float lift=max(0.f,through-width)+shoulder*shoulder/(4.f*width);
    return hub+q+localUp*lift;
}

// The bottom of the windscreen and its pillar feet meet above the
// inner shoulder. Push only the rubber that reaches their sloping
// support towards the wheel axis. The outer face and the lower half
// of the tyre are untouched, even when the suspension rebounds.
inline float3 pinchedShoulder(float3 p,unsigned wheel,float3 bodyPoint,float rise,float load) {
    if(wheel>=2 || bodyPoint.y<=.53f || abs(bodyPoint.x)>=.852f || rise<=.01f) return p;
    float overlap=bodyPoint.y-.586f+.536f*(bodyPoint.z+1.057f);
    if(overlap<=0) return p;
    float y=p.y-.344f,z=p.z+1.29f;
    float r=sqrt(y*y+z*z);
    if(r<=.268f) return p;
    float inner=1.f-smoothstep(.768f,.852f,abs(bodyPoint.x));
    float press=inner*smoothstep(.53f,.598f,bodyPoint.y)*smoothstep(.15f,.42f,load);
    float scale=press*min(.91f*(r-.268f)/r,.93f*overlap/rise);
    return p-float3{0,y*scale,z*scale};
}
// Rubber transfer stays in body space around the failing tyre. The
// narrow drag marks follow the arch. Loose flecks trail back towards
// the sill. Suppress detail smaller than a pixel to prevent shimmer.
inline float tyreResidue(float3 p,float4 tyres,float pixel) {
    bool front=p.z<0;
    unsigned tire=(front?0u:2u)+(p.x>0?1u:0u);
    float load=tyres[tire];
    if(load<=.18f || pixel>.028f || p.y>.815f || abs(p.x)<.775f) return 0;
    float z=p.z-(front?-1.29f:1.39f)-(front?.086f:-.086f)*load;
    float h=p.y-.344f+.022f*load;
    if(z<-.415f || z>.868f) return 0;
    float r=sqrt(h*h+z*z);
    float aft=smoothstep(.11f,.394f,z)*(1.f-smoothstep(.487f,.868f,z));
    float skirt=1.f-smoothstep(.052f,.198f,abs(h+.064f+.292f*(z-.36f)));
    float spray=aft*skirt;
    float arch=1.f-smoothstep(.368f,.482f,r);
    float mask=smoothstep(.18f,.92f,load)*smoothstep(.775f,.846f,abs(p.x));
    if(arch+spray<=0) return 0;
    float u=112.f*z+31.f*h,v=166.f*h+42.f*z;
    float seed=(floor(u)+float(tire)*41.f)*.1031f+floor(v)*.0973f;
    seed-=floor(seed);
    seed*=seed*(seed+33.33f)*19.71f;
    float grit=seed-floor(seed);
    float x=u-floor(u)-.5f+.379f*(seed*2.391f-floor(seed*2.391f)-.5f);
    float y=v-floor(v)-.5f+.425f*(seed*5.21f-floor(seed*5.21f)-.5f);
    y+=(grit-.5f)*x*.837f;
    float detail=1.f-smoothstep(.0011f,.006f,pixel);
    float flakes=smoothstep(.427f,.814f,grit)*(1.f-smoothstep(.006f,.107f,x*x+1.35f*y*y));
    float band=r-.397f+.008f*sin(h*38.f+z*24.f);
    float drag=1.f-smoothstep(.0015f,.012f,abs(band));
    float smudge=arch*(.123f+.41f*drag)*(.364f+.636f*aft)+spray*.155f;
    float specks=(.718f*spray+.346f*arch)*(.054f+detail*(flakes-.054f));
    return mask*(1.f-smoothstep(.009f,.028f,pixel))*min(1.f,smudge+specks);
}
inline float panelStress(float3 p,float4 panels) {
    float end=p.z<0?panels.x*smoothstep(1.08f,1.71f,-p.z):panels.y*smoothstep(1.53f,1.95f,p.z);
    float side=(p.x<0?panels.z:panels.w)*smoothstep(.741f,.876f,abs(p.x))*flankLoad(p.z,panels);
    return max(end,side)*(1.f-smoothstep(.943f,1.223f,p.y));
}

#ifdef __METAL_VERSION__
inline float3 impactVertex(Vertex v,float4 panels,float4 tyres,constant float4x4* transforms,
                           constant TyrePatch& patch,float peakDeltaV=0.f) {
    uint node=v.tag>>16,material=v.tag&65535u;
    if(node==Body) return shellPoint(v.position,material,v.uv,panels,tyres,peakDeltaV);
    if(node<FrontLeft || node>RearRight) return v.position;
    uint i=node-FrontLeft;
    float3 p=bentRim(v.position,i,tyres[i],peakDeltaV);
    if(material!=Rubber) return p;
    bool squeezed=i<2 && panels.x>.15f;
    float4 up=patch.up[i];
    p=flatTyre(p,i,up.xyz,tyres[i],patch.preload[i],up.w);
    if(!squeezed) return p;
    float4x4 wheel=transforms[node];
    float4x4 body=transforms[Body];
    float3 y=body[1].xyz,z=body[2].xyz;
    float3 delta=(wheel*float4(p,1)).xyz-body[3].xyz;
    float3 bodyPoint=float3(dot(delta,body[0].xyz),dot(delta,y),dot(delta,z));
    float3 radial=wheel[1].xyz*(p.y-.344f)+wheel[2].xyz*(p.z+1.29f);
    return pinchedShoulder(p,i,bodyPoint,dot(radial,y+.536f*z),panels.x);
}
#else
}
#endif
