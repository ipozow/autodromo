// Original coachwork for the Cala R4, Filo V8 and Arco E. Wheel centres and the
// safety cell are shared with Bruma. Bumpers, fenders, ducts and aero are
// built directly on each car's continuous parametric skin.
#include "Bodywork.hpp"
#include "sim/Vehicle.hpp"
#include <algorithm>

namespace autodromo {
namespace {
constexpr V3 up{0,1,0},aft{0,0,1},across{1,0,0};
constexpr SurfaceStyle carbon{Carbon,0x20252B,Body},black{Matte,0x0A0E13,Body},
    trim{Polished,0xC9D4D9,Body}, grille{Grille,0x272C31,Body},
    lamp{HeadLight,0xE9F8FF,Body},tail{RearLight,0xFF1A0D,Body},
    stop{StopLight,0xF91004,Body},white{ReverseLight,0xAABBCC,Body};
float lobe(float x) {return std::exp(-x*x);}
// Split only the shared boundary of a paint band. A second surface
// hovering over the body can disappear into the metal at a deep crease.
// Both the lid and the bumper use the same rows as their own stripe.
void finishBand(Builder& m,std::size_t first,int columns,int left,int right,
                int begin,int end,SurfaceStyle finish) {
    auto& indices=m.mesh.indices;
    auto& vertices=m.mesh.vertices;
    int span=right-left+1;
    std::vector<U32> band(span*(end-begin+1));
    auto cell=[&](int i,int j){return first+6*(j*columns+i);};
    auto at=[&](int i,int j)->U32&{return band[(j-begin)*span+i-left];};
    for(int j=begin;j<=end;++j) for(int i=left;i<=right;++i) {
        // Builder::patch emits the four corners as A B C A C D.
        auto start=cell(std::min(i,right-1),std::min(j,end-1));
        U32 v=indices[start+(j==end?(i==right?2:5):(i==right?1:0))];
        if(i==left || i==right || (begin>0 && j==begin)) {
            vertices.push_back(vertices[v]);
            v=U32(vertices.size()-1);
        }
        vertices[v].tag=U32(finish.material)|(U32(finish.part)<<16);
        vertices[v].rgb=finish.color;
        at(i,j)=v;
    }
    for(int j=begin;j<end;++j) for(int i=left;i<right;++i) {
        U32 a=at(i,j),b=at(i+1,j),c=at(i+1,j+1),d=at(i,j+1);
        U32 corners[]={a,b,c,a,c,d};
        std::copy_n(corners,6,indices.begin()+cell(i,j));
    }
}
struct Skin {
    bool gt,electric;
    SurfaceStyle finish;
    float nose() const {return electric?-2.196f:gt?-2.274f:-2.091f;}
    float stern() const {return electric?2.166f:gt?2.235f:2.047f;}
    float sillHeight() const {return electric?.136f:gt?.115f:.164f;}
    float width(float z) const {
        float front=lobe((z+Vehicle::front)/.61f),rear=lobe((z-Vehicle::rear)/.62f);
        if(electric)
            return .925f+.077f*front+.092f*rear-.098f*square(saturate((-z-1.66f)/.545f))
                   -.076f*square(saturate((z-1.53f)/.626f));
        float center=gt?.932f:.899f;
        float shoulders=gt?.079f*front+.108f*rear:.068f*front+.078f*rear;
        float taper=gt?.112f*square(saturate((-z-1.72f)/.56f))+.062f*square(saturate((z-1.78f)/.46f))
                     :.105f*square(saturate((-z-1.53f)/.57f))+.108f*square(saturate((z-1.61f)/.47f));
        return center+shoulders-taper;
    }
    V3 upper(float x,float z) const {
        float u=std::abs(x);
        float f=lobe((z+1.31f)/.65f),r=lobe((z-1.38f)/.71f);
        if(electric) {
            // A recessed centre section with two inflections where the
            // bonnet rolls into the wheel arches. Keep a continuous crown
            // so moving studio highlights travel along the shoulders.
            float hood=.712f+.06f*std::tanh((z+.16f)*1.69f)-.159f*square(saturate((-z-1.17f)/1.03f))
                       +.091f*lobe((z-1.936f)/.902f);
            float rise=(.201f*f+.124f*r+.033f)*lobe((u-.847f)*4.2f)
                      -.026f*lobe((u-.487f)*9.f)*f+.023f*lobe((u-.959f)*11.f)*f;
            float edge=.051f*(1-std::sqrt(std::max(0.f,1-std::pow(u,17.f))));
            return {width(z)*x,hood+rise-.017f*x*x-edge+WheelPanels::shoulder(x,z),z};
        }
        float sill=.72f+.055f*std::tanh((z+.17f)*1.9f);
        float hood=gt?sill-.208f*square(saturate((-z-1.18f)/1.13f))+.063f*lobe((z-1.67f)/.74f)
                     :sill+.067f*lobe((z+1.47f)/.78f)-.091f*square(saturate((-z-1.58f)/.53f))+.084f*lobe((z-1.84f)/.59f);
        float shoulder=gt?(.239f*f+.16f*r)*lobe((u-.858f)*5.3f)-.052f*lobe((u-.478f)*6)*f
                         :(.121f*f+.087f*r)*lobe((u-.817f)*4.8f)+.031f*lobe(u*3)*f;
        return {width(z)*x,hood+shoulder-.021f*x*x-.049f*std::pow(u,21.f)+WheelPanels::shoulder(x,z),z};
    }
    float crease(float z) const {
        return gt?.294f-.13f*z:.341f-.153f*z;
    }
    float sideSample(float z,float v,int steps) const {
        float top=upper(1,z).y;
        float t=WheelPanels::sample(z,v,top,sillHeight());
        if(!gt && !electric) return t;
        // Centre a row on the shoulder crease. The two adjoining
        // intervals ease into the crest so a narrow reflected strip
        // does not jump between triangles as it crosses the door.
        float span=(top-WheelPanels::skirt(z,sillHeight()))/(top-sillHeight());
        float peak=std::min(.821f*span,std::max(.147f,crease(z)));
        constexpr float upperRows=8;
        float row=v*steps,q=0;
        if(row<=upperRows) {
            float f=row/upperRows;
            float slope=std::min(1.f,.0155f*upperRows/peak);
            q=peak*(f+(1-slope)*(2*f-1)*f*(1-f));
        } else {
            float f=(row-upperRows)/(steps-upperRows);
            float slope=std::min(1.f,.0155f*(steps-upperRows)/(span-peak));
            q=peak+(span-peak)*f*(slope+(1-slope)*f);
        }
        float blend=saturate((1.647f-std::abs(z))/.369f);
        return std::lerp(t,q/span,blend*blend*(3-2*blend));
    }
    float sideWidth(float z,float y) const {
        float top=upper(1,z).y,t=(top-y)/(top-sillHeight());
        // Feather the ends of the stamped crease into the shoulder. A
        // clamped linear taper put a hard kink in the reflected horizon.
        float character=lobe(std::max(0.f,std::abs(z)-1.31f)*3.84f)*(1-lobe(10*t));
        float waist=gt?.129f*lobe((z-.53f)*2.3f)*lobe((t-.62f)*4.f)
                      :.021f*lobe((z+.04f)*1.6f)*lobe((t-.7f)*4.f);
        float x=width(z)+WheelPanels::roll(z,t,top-sillHeight())-waist*saturate(12*t);
        if(gt) x+=.009f*lobe((t-crease(z))*21.f)*character;
        if(electric) {
            x-=saturate(12*t)*lobe((t-.68f)*4.f)*(.047f*lobe(z*1.47f)+.063f*lobe((z-.72f)*4.25f));
            x+=.011f*lobe((t-crease(z))*15.f)*character;
        }
        return x;
    }
    V3 flank(float s,float z,float t) const {
        float y=std::lerp(upper(s,z).y,WheelPanels::skirt(z,sillHeight()),t);
        return {s*sideWidth(z,y),y,z};
    }
    V3 face(float x,float v,bool rear=false,float lift=0) const {
        float z=rear?stern():nose();
        float curve=(gt?.061f:.045f)*std::sin(pi*v)*(1-.72f*x*x-.28f*std::pow(std::abs(x),16.f));
        auto side=flank(1,z,1-v);
        float y=std::lerp(sillHeight(),upper(x,z).y,v);
        return {side.x*x,y,z+(rear?1.f:-1.f)*(curve+lift)};
    }
    void shell(Builder& m) const {
        // Shared edges have matching vertex samples on all three panels.
        // Spend more transverse samples near the crown's small-radius fillet.
        int columns=electric?74:76,rows=electric?204:184,steps=electric?19:21;
        auto x=[&](float u){return electric?std::sin((u-.5f)*pi):2*u-1;};
        WheelPanels panels{nose(),stern(),rows};
        PanelCorners corners{nose(),stern(),sillHeight(),
            [&](float u,float z){return upper(u,z);},
            [&](float s,float z,float t){return flank(s,z,t);},
            [&](float u,float v,bool rear){return face(u,v,rear);}};
        U32 deck=U32(m.mesh.vertices.size());
        auto top=m.mesh.indices.size();
        SkinEdges edges{columns,rows,steps,top};
        m.patch(columns,rows,[&](float u,float v){return corners.deck(x(u),panels.z(v));},up,{Deck,finish.color,Body});
        int inset=electric?22:16;
        int last=separateBonnet(m,columns,rows,inset,finish);
        int middle=columns/2;
        auto stripes=[&](std::size_t panel,int start,int end) {
            for(int offset:{-6,1}) finishBand(m,panel,columns,middle+offset,middle+offset+5,
                                             start,end,{Paint,0xF4F3D9,Body});
        };
        if(gt) finishBand(m,top,columns,middle-4,middle+4,0,last,carbon);
        else if(!electric) stripes(top,0,last);
        auto cover=m.mesh.vertices.size();
        auto bumper=m.mesh.indices.size();
        edges.nose=bumper;
        m.patch(columns,steps,[&](float u,float v){return corners.cap(x(u),v);},-aft,finish);
        if(!gt && !electric) stripes(bumper,12,steps);
        markIsland(m,cover,BumperCover);
        noseCarrier(m,[&](float t,float v){return corners.cover(t,v);});
        edges.tail=m.mesh.indices.size();
        m.patch(columns,steps,[&](float u,float v){return corners.cap(x(u),v,true);},aft,finish);
        panels.floor(m,sillHeight()+.012f);
        for(float s:{-1.f,1.f}) {
            V3 out=across*s;
            U32 side=U32(m.mesh.vertices.size());
            (s<0?edges.left:edges.right)=m.mesh.indices.size();
            m.patch(rows,steps,[&](float u,float v){
                float z=panels.z(u);
                float t=corners.sideStation(z,v,sideSample(z,v,steps));
                return corners.wall(s,z,t);
            },out,finish);
            panels.normals(m,side,s,[&](float z,float y){return sideWidth(z,y);});
            panels.side(m,s,deck,columns,side,finish,gt?carbon:electric?finish:trim);
            auto returnStart=m.mesh.vertices.size();
            for(auto [a,b]:{std::pair{nose(),-Vehicle::front-.399f},
                            std::pair{-Vehicle::front+.399f,Vehicle::rear-.399f},
                            std::pair{Vehicle::rear+.399f,stern()}}) {
                m.patch(26,1,[&](float u,float v) {
                    auto p=corners.wall(s,std::lerp(a,b,u),1);
                    return p-v*(out*.316f+up*.012f);
                },-up,carbon);
            }
            markIsland(m,returnStart,WheelLiner);
            panels.doorLine(m,s,deck,columns,side,steps);
            Car model=gt?Car::filo:electric?Car::arco:Car::cala;
            doorTrim(m,model,s,[&](float z,float t){return flank(s,z,t);});
            coachEdge(m,[&](float u){return flank(s,-.86f+1.82f*u,.961f)+out*.006f;},28,gt?.031f:.016f,carbon);
        }
        edges.fair(m);
    }
    void cala(Builder& m) const {
        auto front=[&](float x,float t,float lift=.01f){return face(x,t,false,lift);};
        auto cover=m.mesh.vertices.size();
        // A single rounded lower intake and two chrome-rimmed projectors.
        auto mouth=[&](float u,float v){
            float a=u*2-1;
            return front(a*(.612f-.049f*v),.069f+.074f*a*a+v*(.443f-.113f*a*a));
        };
        m.patch(40,10,mouth,-aft,grille);
        for(float side:{0.f,1.f}) coachEdge(m,[&](float t){return mouth(t,side);},32,.009f,carbon);
        for(float v:{.23f,.45f,.67f,.86f}) coachEdge(m,[&](float t){return mouth(t,v)-aft*.006f;},21,.005f,carbon);
        auto chin=[&](float u,float v){
            float x=2*u-1;
            return V3{.836f*x,.16f+.014f*square(x*x)-.004f*v,nose()-.044f+.017f*x*x+.194f*v};
        };
        frontLip(m,chin,.018f,carbon,trim,.0037f);
        markIsland(m,cover,BumperCover);
        for(float s:{-1.f,1.f}) {
            auto surround=[&](float u,float v) {
                float a=tau*u;
                return front(s*(.763f+.174f*std::cos(a)*v),.702f+.263f*std::sin(a)*v,.012f);
            };
            auto projector=m.mesh.vertices.size();
            m.patch(48,7,surround,-aft,black);
            m.patch(40,1,[&](float u,float v){return surround(u,1)+aft*.046f*v;},-aft,black);
            for(auto [r,mat]:{std::pair{1.f,trim},std::pair{.812f,lamp},std::pair{.41f,trim}})
                coachEdge(m,[&](float t){return surround(t,r)-aft*.012f;},40,r>.5f?.011f:.005f,mat);
            // UV.x is the impact island. UV.y in [-2,-1] stores the
            // radial distance on the projector, excluding the outer guide.
            auto cap=m.mesh.vertices.size();
            m.patch(28,5,[&](float u,float v){return surround(u,v*.361f)-aft*(.025f-.01f*v*v);},-aft,lamp);
            for(auto i=cap;i<m.mesh.vertices.size();++i)
                m.mesh.vertices[i].v=float(RoundLens)-m.mesh.vertices[i].v;
            markIsland(m,projector,Projector);
            auto marker=m.mesh.vertices.size();
            lightGuide(m,[&](float t){return front(s*(.681f+.206f*t),.23f+.021f*t);},10,.012f,lamp,-aft);
            markIsland(m,marker,BumperCover);
            // Body-coloured rockers and a narrow aluminium lower trim.
            rockerRail(m,V3{s*.931f,.151f,-.876f},V3{s*.935f,.149f,.951f},.083f,.055f,finish);
            coachEdge(m,[&](float t){return flank(s,-.827f+1.71f*t,.815f)+across*s*.011f;},24,.006f,trim);
            for(int k=0;k<3;++k)
                coachEdge(m,[&](float t){return flank(s,-.75f+k*.061f+t*.041f,.20f+.256f*t)+across*s*.003f;},7,.013f,carbon);
        }
        coachBadge(m,front(0,.735f,.005f),-aft+.16f*up,.159f);
        auto rear=[&](float x,float t,float lift=.009f){return face(x,t,true,lift);};
        m.patch(48,8,[&](float u,float v){return rear((u*2-1)*.952f,.458f+.416f*v);},aft,carbon);
        for(float s:{-1.f,1.f}) {
            for(float off:{.51f,.772f}) {
                auto ring=[&](float t,float r) {
                    float a=tau*t;
                    return rear(s*(off+.115f*std::cos(a)*r),.67f+.145f*std::sin(a)*r,.031f);
                };
                auto bezel=m.mesh.vertices.size();
                m.patch(32,4,[&](float u,float v){return ring(u,v)-aft*.007f;},aft,black);
                m.patch(28,1,[&](float u,float v){return ring(u,1)-aft*(.007f+.041f*v);},aft,black);
                coachEdge(m,[&](float u){return ring(u,1.064f);},36,.007f,trim);
                coachEdge(m,[&](float u){return ring(u,.837f);},36,.013f,tail);
                coachEdge(m,[&](float u){return ring(u,.472f);},32,.013f,stop);
                if(off<.6f) coachEdge(m,[&](float u){return ring(u,.214f);},25,.008f,white);
                markIsland(m,bezel,off<.6f?TailInboard:TailOutboard);
            }
        }
        coachEdge(m,[&](float u){return rear((u*2-1)*.921f,.914f);},44,.008f,trim);
        lightGuide(m,[&](float u){return rear((u*2-1)*.215f,.942f);},14,.009f,stop,aft);
        m.patch(48,4,[&](float u,float v){return upper((u*2-1)*.925f,stern()-.11f*(1-v))+up*.031f*v;},up,finish);
        m.patch(48,2,[&](float u,float v){return upper((u*2-1)*.925f,stern())+up*.031f*v;},aft,finish);
        rearApron(m,Car::cala,rear);
        for(float s:{-1.f,1.f}) tailpipe(m,Car::cala,V3{s*.577f,.253f,stern()+.093f},.065f,.053f);
        coachBadge(m,rear(0,.748f,.021f),aft+.19f*up,.158f);
        plate(m,V3{0,.55f,stern()+.067f});
    }
    void arco(Builder& m) const {
        constexpr SurfaceStyle ice{HeadLight,0xC6F5FF,Body},smoke{Rim,0x192327,Body};
        auto front=[&](float x,float t,float lift=.009f){return face(x,t,false,lift);};
        auto rear=[&](float x,float t,float lift=.009f){return face(x,t,true,lift);};
        // The narrow signature spans a closed nose. Its outer ends flare
        // to house three inset projectors over each air curtain.
        auto strip=m.mesh.vertices.size();
        auto visor=[&](float x,float v) {
            float a=std::abs(x),w=.067f+.187f*a*a;
            return front(.983f*x,.854f+.109f*a*a-w*(1-v),.011f);
        };
        m.patch(76,6,[&](float u,float v){return visor(2*u-1,v);},-aft,smoke);
        lightGuide(m,[&](float t){return visor(1.913f*(t-.5f),.746f)-aft*.007f;},64,.006f,ice,-aft);
        markIsland(m,strip,LampCluster);
        auto cover=m.mesh.vertices.size();
        // A low radiator slot with recessed end caps and a return on the
        // underside of the splitter, leaving a large painted centre area.
        auto inlet=[&](float u,float v) {
            float x=2*u-1;
            return front(x*(.748f-.12f*v-.014f*x*x),.031f+.055f*x*x+v*(.276f-.098f*x*x));
        };
        m.patch(44,8,inlet,-aft,grille);
        for(float t:{0.f,1.f}) coachEdge(m,[&](float u){return inlet(u,t)-aft*.005f;},38,.009f,carbon);
        coachEdge(m,[&](float u){return inlet(u,.48f)-aft*.004f;},32,.005f,smoke);
        auto splitter=[&](float u,float v) {
            float x=2*u-1;
            return V3{.891f*x,.126f+.037f*square(x*x)-.015f*v,nose()-.101f+.101f*x*x+.221f*v};
        };
        frontLip(m,splitter,.021f,carbon,trim,.0042f);
        coachBadge(m,front(0,.491f,.004f),-aft,.156f);
        markIsland(m,cover,BumperCover);
        coachBadge(m,rear(0,.647f,.019f),aft+.099f*up,.153f);
        // The Kamm tail has a broad brake bar beneath an integrated lip.
        // An inverted lower arc follows the haunches around the sides.
        auto valance=[&](float x,float v) {
            return rear(.979f*x,.533f+.052f*x*x+(.324f+.02f*x*x)*v,.011f);
        };
        m.patch(72,10,[&](float u,float v){return valance(u*2-1,v);},aft,smoke);
        lightGuide(m,[&](float u){return valance(1.957f*(u-.5f),.812f)+aft*.009f;},60,.011f,tail,aft);
        lightGuide(m,[&](float u){return valance(1.87f*(u-.5f),.644f)+aft*.009f;},60,.008f,stop,aft);
        auto lip=[&](float u,float v) {
            float x=u*2-1;
            float w=1-.65f*x*x;
            float tip=w*v*v*(1-.98f*square(x*x));
            return upper(.961f*x,stern()-.29f*(1-v)*w)+V3{0,.07f*tip,.069f*tip};
        };
        m.patch(62,14,lip,up,finish);
        for(float s:{-1.f,1.f}) m.patch(14,1,[&](float u,float v){
            auto a=lip(.5f+s*.5f,u);
            return a+v*(upper(s*.961f,std::min(stern(),a.z))-up*.003f-a);
        },across*s,finish);
        m.patch(62,3,[&](float u,float v){
            auto a=lip(u,1),b=upper(.961f*(2*u-1),stern());
            return a+(b-a)*v;
        },aft,carbon);
        coachEdge(m,[&](float u){return lip(u,1);},54,.009f,carbon);
        coachEdge(m,[&](float u){return lip(.366f+.268f*u,1)+aft*.007f-up*.019f;},20,.007f,stop);
        rearApron(m,Car::arco,rear);
        plate(m,V3{0,.405f,stern()+.057f});
        for(float s:{-1.f,1.f}) {
            V3 out=across*s;
            auto lamps=m.mesh.vertices.size();
            for(int j=0;j<3;++j) {
                float x=.576f+.124f*j;
                auto projector=[&](float u,float v){
                    return visor(s*(x+.099f*u+.018f*v),.164f+.36f*v)-aft*.007f;
                };
                m.patch(5,2,projector,-aft,black);
                // Keep the rectangular aperture. The central optic protrudes
                // 1.7 mm and has a rounded rectangular retaining shoulder.
                auto first=m.mesh.vertices.size();
                auto radial=[](float u,float v){
                    return std::sqrt(std::hypot(square(2*u-1),square(2*v-1)));
                };
                m.patch(8,4,[&](float u,float v){
                    float r=radial(u,v);
                    return projector(.079f+.812f*u,.129f+.701f*v)-aft*(.004f+.0017f*saturate(1-r*r));
                },-aft,lamp);
                for(auto i=first;i<m.mesh.vertices.size();++i) {
                    auto& q=m.mesh.vertices[i];
                    q.v=float(MatrixLens)+radial(q.u,q.v);
                }
            }
            markIsland(m,lamps,LampCluster);
            auto vent=m.mesh.vertices.size();
            auto duct=[&](float u,float v){
                float x=.743f+.101f*v+.027f*std::sin(pi*v);
                return front(s*(x+(.214f-.093f*v)*u),.065f+.562f*v+.102f*u,.012f);
            };
            m.patch(16,15,duct,-aft,black);
            m.patch(8,11,[&](float u,float v){
                return duct(.21f+.683f*u,.069f+.837f*v)-aft*.003f;
            },-aft,grille);
            coachEdge(m,[&](float t){return duct(.023f,t)-aft*.01f;},16,.014f,carbon);
            coachEdge(m,[&](float t){return duct(.09f,t)-aft*.018f;},16,.005f,trim);
            lightGuide(m,[&](float t){return duct(.832f,.31f+.64f*t)-aft*.01f;},12,.008f,ice,-aft);
            markIsland(m,vent,BumperCover);
            // A swept rocker and an outlet on the door's trailing edge.
            auto rocker=[&](float u,float v) {
                float z=-.844f+1.809f*u;
                float h=.979f-(.092f+.475f*std::pow(u,6.f))*v;
                return flank(s,z,h)+out*(.009f+.049f*(1-v)*std::sin(pi*u));
            };
            m.patch(48,9,rocker,out,carbon);
            m.patch(48,3,[&](float u,float v){return rocker(u,0)-out*.221f*v-up*.033f*v;},-up,carbon);
            coachEdge(m,[&](float u){return rocker(u,.783f);},40,.006f,trim);
            m.patch(18,6,[&](float u,float v){
                return flank(s,.551f+.329f*u+.061f*v,.82f-v*(.041f+.218f*u))+out*.007f;
            },out,smoke);
            for(int j=0;j<6;++j) {
                float x=.51f+.067f*j;
                lightGuide(m,[&](float t){return valance(s*(x+.046f*t),.299f+.185f*t)+aft*.009f;},4,.007f,stop,aft);
            }
            lightGuide(m,[&](float t){return valance(s*(.57f+.412f*t),.127f+.26f*t*t*t)+aft*.01f;},20,.009f,tail,aft);
            lightGuide(m,[&](float t){return valance(s*(.312f+.151f*t),.258f)+aft*.013f;},10,.008f,white,aft);
        }
    }
    void filo(Builder& m) const {
        auto front=[&](float x,float t,float lift=.008f){return face(x,t,false,lift);};
        auto cover=m.mesh.vertices.size();
        auto grillePoint=[&](float u,float v){
            float x=(u*2-1)*(.97f-.044f*v);
            return front(x,.034f+.671f*v-.096f*v*x*x);
        };
        m.patch(56,11,grillePoint,-aft,grille);
        for(float edge:{0.f,1.f})
            coachEdge(m,[&](float u){return grillePoint(edge>0?.049f+.902f*u:u,edge)-aft*.003f;},36,.007f,carbon);
        auto lip=[&](float u,float v) {
            float x=u*2-1;
            return V3{x*(1.016f-.079f*square(v*x)),.094f+.014f*x*x+.056f*v*v,
                      -2.446f+.202f*x*x+.478f*v};
        };
        frontLip(m,lip,.023f,carbon,finish,.006f);
        markIsland(m,cover,BumperCover);
        for(float s:{-1.f,1.f}) {
            V3 out=across*s;
            auto intake=m.mesh.vertices.size();
            // A diagonal bridge splits the cooling mouth into three inlets.
            auto bridge=[&](float u,float v){
                return front(s*(.468f+.133f*v+.078f*u),.04f+.622f*v,.036f-.007f*square(u));
            };
            m.patch(4,14,bridge,-aft,finish);
            for(float edge:{0.f,1.f})
                m.patch(1,14,[&](float u,float v){
                    return bridge(edge,v)+aft*(.041f*u);
                },out*(2*edge-1),carbon);
            V3 rod=lip(.5f+.184f*s,.035f),brace=front(.373f*s,.648f,.021f);
            m.tube(rod,brace,.0068f,trim,9);
            m.tube(rod,rod+(brace-rod)*.102f,.013f,carbon,10);
            m.tube(brace,brace-aft*.012f,.019f,carbon,12);
            coachPin(m,brace-aft*.011f,-aft,.008f);
            for(int i=0;i<5;++i) {
                auto vane=[&](float t){return front(s*(.071f+i*(.08f+.01f*t)),.065f+.605f*t,.018f);};
                m.patch(1,9,[&](float u,float v){return vane(v)-out*(.012f*u);},-aft,carbon);
                m.patch(1,9,[&](float u,float v){return vane(v)+aft*(.017f*u);},out,carbon);
            }
            markIsland(m,intake,BumperCover);
            auto lamps=m.mesh.vertices.size();
            // The daytime running light turns down inside the air curtain.
            // Both lenses return into the panel along their outer edges.
            auto lens=[&](float u,float v) {
                float x=s*(.496f+.478f*u+.013f*v);
                return front(x,.725f+.052f*u+v*(.25f-.058f*u),.012f);
            };
            m.patch(24,5,lens,-aft,black);
            for(float edge:{0.f,1.f}) {
                m.patch(24,1,[&](float u,float v){return lens(u,edge)+aft*.017f*v;},up*(2*edge-1),carbon);
                m.patch(1,5,[&](float u,float v){return lens(edge,v)+aft*.017f*u;},out*(2*edge-1),carbon);
            }
            auto cheek=[&](float u,float v){
                return front(s*(.918f-.069f*v+.041f*(2*u-1)*(1-.21f*v)),
                             .849f-.623f*v+.029f*u,.012f);
            };
            m.patch(3,13,cheek,-aft,carbon);
            for(float v:{.27f,.73f}) {
                float span=v<.5f?.847f:.884f;
                lightGuide(m,[&](float t){return lens(.05f+span*t,v)-aft*.006f;},20,.008f,lamp,-aft);
            }
            lightGuide(m,[&](float t){return cheek(.50f,.061f+.88f*t)-aft*.008f;},14,.0108f,lamp,-aft);
            markIsland(m,lamps,LampCluster);
            // Each dive plane grows from the painted return at the corner.
            // Taper the tip into the wheel arch and close the exposed lip.
            for(int i=0;i<2;++i) {
                auto plane=[&](float u,float v){
                    float z=-2.242f+.392f*u+.038f*v;
                    float y=.205f+.111f*i+.085f*u*u+.018f*u-.017f*v;
                    float t=(upper(s,z).y-y)/(upper(s,z).y-sillHeight());
                    return flank(s,z,t)+out*(.098f*v*(1-.67f*u)-.008f);
                };
                m.patch(12,3,plane,up,carbon);
                m.patch(12,1,[&](float u,float v){return plane(u,1)-up*.008f*v;},out,carbon);
                m.patch(12,1,[&](float u,float v){return plane(u,v)-up*.008f;},-up,carbon);
                for(float edge:{0.f,1.f})
                    m.patch(1,1,[&](float u,float v){
                        return plane(edge,v)-up*.008f*u;
                    },aft*(2*edge-1),carbon);
            }
            // The blades sit in a shallow stamped frame. Their returns
            // catch the pad at both ends and cast a narrow contact shadow.
            for(int group=0;group<2;++group) {
                auto first=m.mesh.vertices.size();
                auto scoop=[&](float u,float v) {
                    // Draw air from the inner shoulder. Crossing the crown
                    // gave the row of blades the silhouette of tyre tread
                    // at bumper height. Keep the outer ridge in body colour.
                    float x=group?.627f+.024f*v+.124f*u*(.85f+.15f*std::sin(pi*v))
                                 :.158f+.341f*u+.055f*v;
                    float z=group?-1.768f+.531f*v+.057f*u:-1.98f+.147f*u+.545f*v;
                    return upper(s*x,z)+up*(group?.0037f:.0026f);
                };
                m.patch(12,15,scoop,up,black);
                for(float edge:{0.f,1.f}) {
                    m.patch(1,16,[&](float u,float v) {
                        return scoop(edge+(1-2*edge)*u*.027f,v)+up*(.005f*u-.0008f);
                    },up,carbon);
                    m.patch(12,1,[&](float u,float v){
                        return scoop(u,edge+(1-2*edge)*.021f*v)+up*(.004f*v-.0008f);
                    },up,carbon);
                }
                for(int i=0;i<7;++i) {
                    auto vane=[&](float u,float v) {
                        float lift=.004f+(group?.0038f:.0056f)*std::sin(pi*u);
                        return scoop(.024f+.952f*u,.043f+i*.136f+.095f*v)+up*(.0003f+lift*v*v);
                    };
                    m.patch(11,2,vane,up,carbon);
                    m.patch(11,1,[&](float u,float v){
                        return vane(u,1)-up*.011f*v;
                    },aft,black);
                }
                if(group==0) markIsland(m,first,Bonnet);
            }
            // A curved turning vane rises from the sill into the trailing
            // edge of the intake. Close both edges onto the rear quarter.
            auto scoop=[&](float u,float v){
                float z=.337f+.592f*u-.055f*v+.017f*std::cos(pi*v);
                float h=.854f-v*(.176f+.465f*u);
                return flank(s,z,h)+out*.007f;
            };
            m.patch(32,12,scoop,out,grille);
            for(float v:{0.f,1.f}) coachEdge(m,[&](float t){return scoop(t,v);},26,.014f,carbon);
            coachEdge(m,[&](float t){return scoop(0,t);},10,.012f,carbon);
            for(float v:{.21f,.4f,.59f,.78f}) coachEdge(m,[&](float t){return scoop(t,v);},24,.008f,carbon);
            auto vane=[&](float u,float v,float depth=0.f){
                float c=v*(2-v);
                float z=std::lerp(.498f+.452f*u,.804f+.095f*u,c);
                float h=.977f-(.761f+.04f*u)*v;
                auto p=flank(s,z,h);
                float nose=.034f+.013f*std::sin(pi*u)+.012f*std::sin(pi*v);
                p.x=std::lerp(1.032f*s,p.x+s*nose,1-square(1-v));
                return p-out*depth;
            };
            m.patch(6,14,[&](float u,float v){return vane(u,v);},out,carbon);
            for(float edge:{0.f,1.f}) {
                m.patch(1,14,[&](float u,float v){return vane(edge,v,u*(.221f-.19f*v));},
                    aft*(2*edge-1),carbon);
                m.patch(6,1,[&](float u,float v){return vane(u,edge,v*(.221f-.19f*edge));},
                    up*(2*edge-1),carbon);
            }
            coachEdge(m,[&](float t){return vane(.04f,t);},14,.005f,finish);
            rockerRail(m,V3{s*.973f,.126f,-.87f},V3{s*.994f,.121f,.953f},.115f,.06f,carbon);
            rockerRail(m,V3{s*1.028f,.12f,-.843f},V3{s*1.047f,.124f,.922f},.011f,.012f,finish);
        }
        auto rear=[&](float x,float t,float lift=.012f){return face(x,t,true,lift);};
        m.patch(55,14,[&](float u,float v){
            float x=.972f*(u*2-1);
            return rear(x,.226f+.678f*v+.042f*x*x);
        },aft,grille);
        for(float s:{-1.f,1.f}) {
            // Segmented flying chevrons and fine secondary brake LEDs.
            for(int i=0;i<9;++i) {
                float x=.284f+.074f*i;
                lightGuide(m,[&](float u){return rear(s*(x+.048f*u),.596f+.233f*u+.044f*x,.033f);},6,.015f,tail,aft);
                lightGuide(m,[&](float u){return rear(s*(x+.036f*u),.521f+.081f*u,.031f);},4,.01f,stop,aft);
            }
            lightGuide(m,[&](float u){return rear(s*(.24f+.712f*u),.894f+.044f*u,.03f);},27,.009f,tail,aft);
            lightGuide(m,[&](float u){return rear(s*(.316f+.144f*u),.415f,.031f);},9,.009f,white,aft);
        }
        rearApron(m,Car::filo,rear);
        for(float s:{-1.f,1.f}) tailpipe(m,Car::filo,V3{.131f*s,.344f,stern()+.147f},.085f,.062f);
        coachBadge(m,front(0,.86f,.004f),-aft+.463f*up,.147f);
        coachBadge(m,rear(0,.798f,.02f),aft+.192f*up,.151f);
        plate(m,V3{0,.566f,stern()+.091f});
        // Twin-element airfoil, swan-neck pylons and separate wing endplates.
        auto wingStart=m.mesh.vertices.size();
        for(float s:{-1.f,1.f}) {
            V3 point=upper(.476f*s,1.764f);
            m.beam(point-up*.014f,{s*.42f,1.295f,1.966f},.033f,.125f,carbon);
            m.beam({s*.42f,1.294f,1.966f},{s*.42f,1.213f,2.193f},.033f,.063f,carbon);
            m.tube(point-up*.021f,point+up*.012f,.059f,carbon,16);
            coachPin(m,point+up*.012f+across*s*.038f,up,.007f);
            wingFence(m,s,true,finish);
        }
        for(int i=0;i<2;++i) {
            auto blade=[&](float u,float v) {
                float x=u*2-1;
                return V3{x*1.028f,1.179f+.077f*i+.038f*v+.013f*x*x-.024f*std::sin(pi*v),
                          1.958f+.223f*i+(i?.146f:.251f)*v-.076f*x*x};
            };
            m.patch(48,9,blade,up,carbon);
            for(float t:{0.f,1.f}) coachEdge(m,[&](float u){return blade(u,t);},35,.012f,carbon);
        }
        markIsland(m,wingStart,RearWing);
    }
};
}

// Each end meets three independent panels. Match their samples and
// normals through the existing triangle indices, which include the
// duplicated vertices at the edge of a paint stripe or bonnet. The
// position is shared at rest only. Every joint retains its own island.
void SkinEdges::fair(Builder& m) const {
    auto& mesh=m.mesh;
    struct Knot {
        std::vector<U32> vertices;
        V3 normal{};
    };
    for(bool rear:{false,true}) {
        std::vector<Knot> rim(columns+2*steps+1);
        auto edge=[&](int i,std::size_t start,int cell,int a,int b) {
            for(int offset:{a,b}) {
                auto& knot=rim[i++];
                U32 id=mesh.indices[start+6*cell+offset];
                if(std::ranges::find(knot.vertices,id)!=knot.vertices.end()) continue;
                if(!knot.vertices.empty() && simd_distance(mesh.vertices[id].position(),
                        mesh.vertices[knot.vertices.front()].position())>.00001f)
                    throw std::logic_error("Open body panel seam");
                knot.vertices.push_back(id);
                knot.normal+=mesh.vertices[id].normal();
            }
        };
        // Traverse the U from the sill up the left flange, across the
        // top and down the right flange. Each quad is A B C A C D.
        auto cap=rear?tail:nose;
        for(int k=0;k<steps;++k) {
            int j=steps-1-k;
            edge(k,cap,k*columns,0,5);
            edge(k,left,j*rows+(rear?rows-1:0),rear?2:5,rear?1:0);
            edge(steps+columns+k,cap,(j+1)*columns-1,2,1);
            edge(steps+columns+k,right,k*rows+(rear?rows-1:0),rear?1:0,rear?2:5);
        }
        for(int i=0;i<columns;++i) {
            edge(steps+i,cap,(steps-1)*columns+i,5,2);
            edge(steps+i,deck,(rear?rows-1:0)*columns+i,rear?5:0,rear?2:1);
        }
        for(auto& k:rim) k.normal=unit(k.normal);
        for(unsigned i=0;i<rim.size();++i) {
            V3 n=rim[i].normal;
            if(i>0 && i+1<rim.size())
                n=unit(3*n+rim[i-1].normal+rim[i+1].normal);
            for(auto id:rim[i].vertices) {
                auto& v=mesh.vertices[id];
                v.nx=n.x;v.ny=n.y;v.nz=n.z;
            }
        }
    }
}

// Split a rectangular section out of the existing upper skin. At rest
// its perimeter still has exactly the same positions, normals and samples
// as the fenders. Keep just one copy of every non-boundary vertex.
int separateBonnet(Builder& m,int cols,int rows,int inset,SurfaceStyle paint) {
    auto& vertices=m.mesh.vertices;
    auto& indices=m.mesh.indices;
    U32 first=U32(vertices.size()-(cols+1)*(rows+1));
    auto start=indices.size()-6*cols*rows;
    int width=cols-2*inset;
    auto corner=[&](int i,int j) {return first+j*(cols+1)+inset+i;};
    int last=0;
    while(last<rows && vertices[corner(0,last)].z<-1.02f) ++last;
    for(int j=0;j<=last;++j) for(int i=0;i<=width;++i) {
        U32 v=corner(i,j);
        if(i==0 || i==width || j==last) {
            Vertex copy=vertices[v];
            vertices.push_back(copy);
            // Only the adjacent bonnet quads own this copy. The other
            // neighbours stay on the fixed gutter when the latch yields.
            for(int y=std::max(0,j-1);y<std::min(last,j+1);++y)
                for(int x=std::max(0,i-1);x<std::min(width,i+1);++x) {
                    auto base=start+6*(y*cols+x+inset);
                    for(int k=0;k<6;++k) if(indices[base+k]==v) indices[base+k]=U32(vertices.size()-1);
                }
            v=U32(vertices.size()-1);
        }
        vertices[v].u=float(Bonnet);
    }
    // The gasket follows the fixed gutter. Sample the same stations as
    // the deck so the line remains continuous up the fender crown.
    for(int col:{inset,cols-inset}) {
        for(int j=0;j<=last;++j) {
            auto p=vertices[first+j*(cols+1)+col];
            V3 n=p.normal(),centre=p.position()+n*.0017f;
            V3 edge=unit(across-n*n.x)*.0021f;
            U32 a=m.vertex(centre-edge,n,black);
            m.vertex(centre+edge,n,black);
            if(j) {
                m.tri(a-2,a-1,a+1);m.tri(a-2,a+1,a);
            }
        }
    }
    auto sample=[&](float u,float v) {
        float x=u*width,z=v*last;
        int i=std::min(width-1,int(x)),j=std::min(last-1,int(z));
        auto row=[&](int n) {
            auto a=vertices[corner(i,n)].position(),b=vertices[corner(i+1,n)].position();
            return a+(b-a)*(x-i);
        };
        return row(j)+(row(j+1)-row(j))*(z-j);
    };
    // Lower pan, gutter returns, top tie bar and latch hardware become
    // visible through the gap under the lifted front and outboard edges.
    auto tub=[&](V3 p){
        float d=square(.38f)-square(p.z+Vehicle::front)-square(std::abs(p.x)-Vehicle::halfAxle);
        if(d>0) p.y=std::max(p.y,Vehicle::radius+std::sqrt(d));
        return p;
    };
    m.patch(24,20,[&](float u,float v){return tub(sample(u,v)-up*.099f);},up,black);
    for(float s:{-1.f,1.f}) {
        m.patch(3,last,[&](float u,float v) {
            return tub(sample(s*.5f+.5f,v)-up*(.003f+.113f*u)-across*s*.014f*u);
        },-across*s,carbon);
    }
    auto rail=[&](float t){return sample(t,.055f)-up*.027f;};
    m.patch(32,3,[&](float u,float v){return rail(u)-up*.091f*v;},-aft,carbon);
    m.patch(32,2,[&](float u,float v){return rail(u)+aft*.046f*v;},up,black);
    coachEdge(m,[&](float u){return rail(u)+up*.002f;},24,.006f,{Rim,0x394045,Body});
    for(float t:{.08f,.206f,.794f,.92f}) {
        V3 p=rail(t)-up*.027f;
        m.tube(p,p-aft*.008f,.008f,trim,6);
    }
    auto catchPoint=rail(.5f)-up*.022f;
    m.box(catchPoint,{.081f,.046f,.018f},{Rim,0x585859,Body});
    m.box(catchPoint-aft*.012f,{.047f,.023f,.008f},black);
    // Finned cooling pack behind the crossmember. The crossmember and
    // pipework are attached to the chassis, independent of the moving lid.
    // Keep the top tank low and ahead of the first hood crease.
    auto radiator=[&](float u,float v) {
        float x=.136f+.728f*u,t=.164f+.074f*v;
        return sample(x,t)-up*(.101f-.038f*v);
    };
    m.patch(22,4,radiator,-aft,{Grille,0x576169,Body});
    m.patch(22,2,[&](float u,float v){return radiator(u,1)+aft*(.029f*v);},up,{Rim,0x798287,Body});
    for(float t:{0.f,.24f,.76f,1.f}) {
        auto a=radiator(t,0),b=radiator(t,1);
        m.beam(a,b,.016f,.011f,{Rim,0x7A8285,Body});
        m.tube(b,b+up*.006f,.009f,trim,6);
    }
    for(float s:{-1.f,1.f}) {
        auto feed=[&](float u) {
            float x=.5f+s*(.364f+.035f*std::sin(u*pi));
            return sample(x,.164f+.093f*u)-up*(.099f-.016f*u);
        };
        for(int i=0;i<6;++i)
            m.tube(feed(i/6.f),feed((i+1)/6.f),.016f,{Matte,0x39434A,Body},7,false);
        for(float t:{.16f,.718f}) m.tube(feed(t),feed(t+.061f),.018f,trim,8,false);
    }
    // Hemmed edge of the moving lid with a dark inner panel. Both
    // flanges stay attached through the whole range of motion.
    auto hem=vertices.size();
    m.patch(width,1,[&](float u,float v){return sample(u,0)+aft*.008f*v-up*.014f*v;},-aft,paint);
    m.patch(width,1,[&](float u,float v){return sample(u,0)+aft*(.008f+.027f*v)-up*.014f;},-up,carbon);
    for(float s:{-1.f,1.f}) {
        float edge=s*.5f+.5f;
        m.patch(1,last,[&](float u,float v){
            return sample(edge,v)-across*(s*.005f*u)-up*.017f*u;
        },s*across,carbon);
        // The inner stamping follows the same longitudinal rows as the
        // outer sheet. Keep the channels dark as the lid folds upright.
        m.patch(6,last-6,[&](float u,float v){
            auto p=sample(edge-s*(.004f+.264f*u),v*(last-6)/last);
            return p-up*(.017f+.022f*saturate(6*u)+.013f*square(std::sin(tau*u)));
        },-up,carbon);
    }
    markIsland(m,hem,Bonnet);
    return last;
}

int WheelPanels::start(float axle) const {
    // Distribute the remaining samples over the three straight sections.
    float density=(rows-2*opening)/(tail-nose-4*end);
    if(axle<0) return int(std::round((-Vehicle::front-end-nose)*density));
    return rows-opening-int(std::round((tail-Vehicle::rear-end)*density));
}
float WheelPanels::z(float u) const {
    float index=rows*u;
    int front=start(-1),rear=start(1);
    auto openingZ=[](float axle,float t) {
        if(t<2) return axle-std::lerp(end,radius,t*.5f);
        if(t>arc+2) return axle+std::lerp(radius,end,(t-arc-2)*.5f);
        return axle-radius*std::cos(pi*(t-2)/arc);
    };
    if(index<front) return std::lerp(nose,-Vehicle::front-end,index/front);
    if(index<=front+opening) return openingZ(-Vehicle::front,index-front);
    if(index<rear) return std::lerp(-Vehicle::front+end,Vehicle::rear-end,
                                    (index-front-opening)/(rear-front-opening));
    if(index<=rear+opening) return openingZ(Vehicle::rear,index-rear);
    return std::lerp(Vehicle::rear+end,tail,(index-rear-opening)/(rows-rear-opening));
}
float WheelPanels::skirt(float z,float sill) {
    float d=std::min(std::abs(z+Vehicle::front),std::abs(z-Vehicle::rear));
    if(d>=end) return sill;
    if(std::abs(d-radius)<.000001f) return Vehicle::radius;
    if(d>radius) return std::lerp(Vehicle::radius,sill,(d-radius)/(end-radius));
    return Vehicle::radius+std::sqrt(square(radius)-d*d);
}
float WheelPanels::sample(float z,float v,float top,float sill) {
    // Near a vertical end of an arch the lower edge changes height
    // abruptly. Keep the upper rings level instead of compressing every
    // row by the same amount. Relax to uniform spacing down the door.
    float d=std::min(std::abs(z+Vehicle::front),std::abs(z-Vehicle::rear));
    float span=(top-skirt(z,sill))/(top-sill);
    float slope=std::min(1.f,.425f/span);
    float mix=lobe(std::max(0.f,d-.42f)*9.f)*(1-slope);
    return v*(1-mix+mix*v*v);
}
float WheelPanels::roll(float z,float t,float height) {
    float d=std::min(std::abs(z+Vehicle::front),std::abs(z-Vehicle::rear));
    float inset=.041f-.029f*lobe(std::max(0.f,d-.32f)*7.3f);
    return .016f*(1-std::exp(-height*t/.039f))*(1-t)-inset*t*t;
}
float WheelPanels::shoulder(float lateral,float z) {
    // Preserve a continuous strip of metal above the top of the arch
    // even on the low front wing of the Cala.
    return .043f*lobe((z+Vehicle::front)*2.64f)*square(lateral*lateral*lateral);
}
void WheelPanels::side(Builder& m,float sign,U32 deck,int columns,U32 panel,
                       SurfaceStyle paint,SurfaceStyle lip) const {
    V3 out=sign*across;
    // The deck and side share positions but differ in material. Match
    // their shading normals along the fillet so highlights flow across it.
    for(int i=0;i<=rows;++i) {
        auto& p=m.mesh.vertices[deck+i*(columns+1)+(sign>0?columns:0)];
        auto& q=m.mesh.vertices[panel+i];
        auto n=unit(p.normal()+q.normal());
        p.nx=q.nx=n.x;p.ny=q.ny=n.y;p.nz=q.nz=n.z;
    }
    U32 hem=U32(m.mesh.vertices.size())-rows-1;
    for(float axle:{-Vehicle::front,Vehicle::rear}) {
        U32 base=hem+start(axle);
        float wall=axle<0?.452f:.612f;
        // The returned flange follows every station of the opening,
        // including the vertical lips at the two ends of the sill.
        auto station=[&](float u) {
            float h=u*opening;
            int j=std::min(opening-1,int(h));
            auto a=m.mesh.vertices[base+j].position(),b=m.mesh.vertices[base+j+1].position();
            return a+(b-a)*(h-j);
        };
        auto lipPoint=[&](float u,float depth,float rise) {
            float angle=saturate((u*opening-2)/arc)*pi;
            return station(u)+out*depth+V3{0,std::sin(angle),-std::cos(angle)}*rise;
        };
        auto bevel=[&](V2 a,V2 b,SurfaceStyle material) {
            m.patch(opening,1,[&](float u,float v){
                auto p=a+(b-a)*v;
                return lipPoint(u,p.x,p.y);
            },out,material);
        };
        bevel(V2{-.012f,.016f},V2{.004f,.009f},paint);
        bevel(V2{.004f,.009f},V2{.006f,-.003f},lip);
        bevel(V2{.006f,-.003f},V2{-.008f,-.006f},black);
        // A front tyre sweeps inboard at full lock. At the fixed rear
        // wheels extend the liner's crown over the tread so suspension
        // travel does not require moving a rear panel in a front impact.
        auto lining=m.mesh.vertices.size();
        auto liner=[&](float u,float v) {
            auto p=station(u);
            float x=std::lerp(.801f,wall,v);
            float inset=std::max(0.f,Vehicle::halfAxle-x-(axle<0?0.f:.086f));
            float span=std::sqrt(square(axle<0?.371f:.378f)-square(inset));
            p.x=sign*x;
            p.y=std::min(p.y,Vehicle::radius)+std::max(0.f,p.y-Vehicle::radius)*(span/radius);
            return p;
        };
        m.patch(opening,1,[&](float u,float v){
            auto p=lipPoint(u,-.008f,-.006f);
            return p+(liner(u,0)-p)*v;
        },-up,black);
        m.patch(opening,6,liner,-up,black);
        U32 anchor=m.vertex(out*wall+aft*axle+up*.221f,out,black);
        for(int i=0;i<=opening;++i) {
            U32 p=m.vertex(liner(float(i)/opening,1.f),out,black);
            if(i) m.tri(anchor,p-1,p);
        }
        m.tri(anchor,anchor+1,anchor+1+opening);
        markIsland(m,lining,WheelLiner);
    }
}
void WheelPanels::doorLine(Builder& m,float sign,U32 deck,int columns,U32 panel,int steps) const {
    // Lay the shut line on the actual tessellated rows. Using the
    // analytical skin for a 4 mm gasket causes it to vanish in a fillet.
    auto& vertices=m.mesh.vertices;
    for(float edge:{-.777f,.482f}) {
        U32 first=U32(vertices.size());
        auto sample=[&](U32 start,int stride,float z) {
            int lo=0,hi=rows;
            while(hi-lo>1) {
                int mid=(hi+lo)/2;
                if(vertices[start+mid*stride].z<z) lo=mid;
                else hi=mid;
            }
            auto a=vertices[start+lo*stride],b=vertices[start+hi*stride];
            float t=(z-a.z)/(b.z-a.z);
            V3 n=unit(a.normal()*(1-t)+b.normal()*t);
            return std::pair{a.position()*(1-t)+b.position()*t+n*.00146f,n};
        };
        auto strip=[&](U32 start,int stride,float z) {
            for(float d:{-.0022f,.0022f}) {
                auto [p,n]=sample(start,stride,z+d);
                m.vertex(p,n,black);
            }
            U32 a=U32(vertices.size())-2;
            if(a!=first) {
                m.tri(a-2,a-1,a+1);m.tri(a-2,a+1,a);
            }
        };
        U32 outer=deck+(sign>0?columns:0);
        int direction=sign>0?1:-1,span=1;
        while(span<columns/2 && std::abs(sample(outer-span*direction,columns+1,edge).first.x)>.792f) ++span;
        for(int i=span;i>=0;--i) {
            float q=float(i)/span;
            strip(outer-i*direction,columns+1,edge+(edge<0?-.042f:.053f)*q*q);
        }
        for(int i=1;i<=steps;++i) {
            float t=float(i)/steps;
            strip(panel+i*(rows+1),1,edge+.061f*t*t*(2-t));
        }
    }
}
void WheelPanels::floor(Builder& m,float height) const {
    // Leave the swept tyre volumes open. Short transverse bands let the
    // tray follow a bowed bumper instead of spanning its crushed centre.
    auto first=m.mesh.vertices.size();
    auto strip=[&](float a,float b,float half,int span,int length) {
        auto p=[&](float u,float v,float h) {
            return V3{half*(2*u-1),height+.026f*h,std::lerp(a,b,v)};
        };
        for(float side:{-1.f,1.f}) {
            float t=(side+1)*.5f;
            m.patch(span,length,[&](float u,float v){return p(u,v,side);},up*side,carbon);
            m.patch(span,1,[&](float u,float v){return p(u,t,2*v-1);},aft*side,carbon);
            m.patch(1,length,[&](float u,float v){return p(t,v,2*u-1);},across*side,carbon);
        }
    };
    strip(nose+.045f,-Vehicle::front-end,.74f,14,3);
    strip(-Vehicle::front-end,-Vehicle::front+end,.452f,2,2);
    strip(-Vehicle::front+end,Vehicle::rear-end,.74f,4,6);
    strip(Vehicle::rear-end,Vehicle::rear+end,.612f,2,2);
    strip(Vehicle::rear+end,tail-.045f,.74f,12,3);
    markIsland(m,first,WheelLiner);
}

void rockerRail(Builder& m,V3 a,V3 b,float width,float depth,SurfaceStyle style) {
    // Follow a local side hit instead of bridging the full door with a
    // single two-metre triangle. Preserve the box section at both ends.
    V3 along=unit(b-a),side=unit(simd_cross(up,along))*width*.5f;
    V3 height=unit(simd_cross(side,along))*depth*.5f;
    for(float s:{-1.f,1.f}) {
        auto strip=[&](V3 n,V3 e) {
            m.patch(24,1,[&](float u,float v){return a+(b-a)*u+s*n+e*(2*v-1);},s*n,style);
        };
        strip(side,height);strip(height,side);
        V3 p=s<0?a:b;
        m.quad(p-side-height,p+side-height,p+side+height,p-side+height,style,along*s);
    }
}

void moulding(Builder& m,std::span<const V3> path,float radius,SurfaceStyle style,int sides) {
    // A continuous section follows the bend without resetting its frame.
    // On a loop use a common reference to close the last ring on the first.
    int count=int(path.size())-1;
    bool closed=simd_distance_squared(path.front(),path.back())<1.e-10f;
    V3 guide=closed?unit(simd_cross(path[count/4]-path.front(),path[count/2]-path.front())):up;
    U32 first=U32(m.mesh.vertices.size());
    for(int i=0;i<=count;++i) {
        U32 row=U32(m.mesh.vertices.size());
        if(i==count && closed) row=first;
        else {
            V3 before=i?path[i-1]:closed?path[count-1]:path.front();
            V3 after=i<count?path[i+1]:path.back();
            V3 axis=unit(after-before);
            V3 x=unit(guide-axis*simd_dot(axis,guide),across);
            V3 y=simd_cross(axis,x);
            if(!closed) guide=x;
            for(int j=0;j<sides;++j) {
                float a=tau*j/sides;
                V3 n=x*std::cos(a)+y*std::sin(a);
                m.vertex(path[i]+n*radius,n,style);
            }
        }
        if(i) for(int j=0;j<sides;++j) {
            int k=(j+1)%sides;
            U32 prev=first+(i-1)*sides;
            m.tri(prev+j,prev+k,row+k);m.tri(prev+j,row+k,row+j);
        }
    }
    if(!closed) for(int i:{0,count}) {
        V3 axis=unit(path[i]-path[i?count-1:1]);
        U32 c=m.vertex(path[i],axis,style);
        U32 row=first+i*sides;
        for(int j=0;j<sides;++j) m.tri(c,row+j,row+(j+1)%sides);
    }
}
void lensSection(Builder& m,std::span<const V3> path,float radius,SurfaceStyle source,V3 normal) {
    // Recessed support, machined shoulders and a convex emitting strip.
    // The projected front normal rolls with the curvature of the panel.
    bool red=source.material==RearLight || source.material==StopLight;
    SurfaceStyle seat{Rim,red?0x260A0Du:0x101820u,Body};
    SurfaceStyle bevel{Anodized,red?0x6B1A19u:0x505D68u,Body};
    U32 previous=0;
    for(unsigned i=0;i<path.size();++i) {
        V3 tangent=unit(path[std::min<size_t>(i+1,path.size()-1)]-path[i?i-1:0]);
        V3 side=unit(simd_cross(normal,tangent)),out=simd_cross(tangent,side);
        auto at=[&](float width,float depth){return path[i]+radius*(side*width+normal*depth);};
        V3 profile[]={at(-1.42f,-2.55f),at(-1.19f,.21f),at(-.89f,.55f),at(0,.94f),
                      at(.89f,.55f),at(1.19f,.21f),at(1.42f,-2.55f)};
        U32 row=U32(m.mesh.vertices.size());
        for(int j=0;j<6;++j) {
            bool emitting=j==2 || j==3;
            auto material=emitting?source:j==0 || j==5?seat:bevel;
            V3 n=unit(simd_cross(tangent,profile[j+1]-profile[j]));
            if(simd_dot(n,out)<0) n=-n;
            U32 a=m.vertex(profile[j],j==3?out:n,material);
            m.vertex(profile[j+1],j==2?out:n,material);
            if(emitting && source.material==HeadLight) {
                // U is reserved for impact grouping. V spans 2..4 across
                // the diffuser with 3 on its curved centreline.
                m.mesh.vertices[a].v=float(StripLens+j-3);
                m.mesh.vertices[a+1].v=float(StripLens+j-2);
            }
            if(i) {
                U32 b=previous+2*j;
                m.tri(b,a,a+1);m.tri(b,a+1,b+1);
            }
        }
        previous=row;
        if(i==0 || i+1==path.size()) {
            V3 n=i?tangent:-tangent;
            U32 base=U32(m.mesh.vertices.size());
            for(auto p:profile) m.vertex(p,n,seat);
            for(int j=1;j<6;++j) m.tri(base,base+j,base+j+1);
        }
    }
}
void coachPin(Builder& m,V3 p,V3 normal,float radius) {
    auto n=unit(normal);
    m.tube(p-n*.004f,p+n*.001f,radius*1.32f,black,8);
    m.tube(p+n*.0006f,p+n*.004f,radius,{Anodized,0x939A9E,Body},6);
    U32 c=m.vertex(p+n*.0043f,n,black);
    auto x=unit(simd_cross(n,up),across),y=simd_cross(n,x);
    for(int i=0;i<=6;++i) {
        float a=i*tau/6;
        U32 r=m.vertex(p+n*.0043f+(x*std::cos(a)+y*std::sin(a))*radius*.48f,n,black);
        if(i) m.tri(c,r-1,r);
    }
}
void wingFence(Builder& m,float side,bool high,SurfaceStyle accent) {
    V3 out=across*side;
    auto fence=[&](float u,float v,float offset=0.f) {
        float y0=high?1.139f+.029f*u:.938f+.032f*u;
        float h=high?.16f+.063f*u:.108f+.028f*u;
        float z=high?1.821f+.512f*u:1.846f+.347f*u;
        float nose=.056f*square(square(1-u))*square(2*v-1);
        return out*((high?1.027f:.956f)+offset)+up*(y0+v*h)+aft*(z+nose-.025f*v);
    };
    for(float edge:{-1.f,1.f}) {
        m.patch(10,3,[&](float u,float v){return fence(u,v,edge*.007f);},edge*out,carbon);
        float t=(edge+1)*.5f;
        m.patch(10,1,[&](float u,float v){return fence(u,t,.014f*v-.007f);},up*edge,carbon);
        m.patch(1,4,[&](float u,float v){return fence(t,v,.014f*u-.007f);},aft*edge,carbon);
    }
    m.patch(10,1,[&](float u,float v){
        float t=.112f+.85f*u;
        return fence(t,.533f+.261f*u+v*(.1f-.071f*u),.0076f);
    },out,accent);
    coachPin(m,fence(.229f,high?.278f:.559f,.007f),out,.0075f);
    coachPin(m,fence(.786f,high?.559f:.509f,.007f),out,.0075f);
}

void coachBadge(Builder& m,V3 p,V3 normal,float size) {
    // Three bevelled strokes of the game emblem. Each embossed face has
    // a dark gasket that sits in the panel and a bright chamfer.
    V3 n=unit(normal),x=unit(simd_cross(up,n)),y=simd_cross(n,x);
    SurfaceStyle satin{Anodized,0xBEC6C9,Body};
    for(int j=-1;j<=1;++j) {
        auto stamp=[&](int k,float margin,float depth) {
            float a=(k==0 || k==3)?-1.f:1.f,b=k<2?-1.f:1.f;
            return p+size*(x*(.278f*j+a*(.083f+margin)+b*.113f)
                       +y*(b*(.199f+margin))+n*depth);
        };
        m.quad(stamp(0,0,.037f),stamp(1,0,.037f),stamp(2,0,.037f),stamp(3,0,.037f),
               j==0?trim:satin,n);
        for(int k=0;k<4;++k) {
            int l=(k+1)%4;
            auto a=stamp(k,.017f,.02f),b=stamp(l,.017f,.02f);
            m.quad(stamp(k,0,.037f),a,b,stamp(l,0,.037f),trim);
            m.quad(a,stamp(k,.027f,-.08f),stamp(l,.027f,-.08f),b,black);
        }
    }
}
// Cut the finished skin, grille and apron. This changes the index ranges
// used to fair the body, so it runs after the panel seams are complete.
// The sleeve hides the short chords left by clipping the panel triangles.
static void pipeSocket(Builder& m,V3 tip,float radius) {
    auto& mesh=m.mesh;
    auto& index=mesh.indices;
    const auto end=index.size();
    auto keep=std::size_t(mesh.glassCount);
    // Always solve from inside to out to match neighbouring edges.
    auto edge=[&](U32 inner,U32 outer) {
        const auto& a=mesh.vertices[inner];
        const auto& b=mesh.vertices[outer];
        auto p=a.position()-tip,d=b.position()-a.position();
        float length=simd_length(d.xy),along=simd_dot(p.xy,d.xy)/length;
        float h=square(radius)-simd_length_squared(p.xy);
        float t=saturate((std::sqrt(square(along)+h)-along)/length);
        auto n=unit(a.normal()+t*(b.normal()-a.normal()));
        return m.vertex(a.position()+t*d,n,{Material(a.tag&65535),a.rgb,Body});
    };
    auto inside=[&](U32 i) {
        return simd_distance_squared(mesh.vertices[i].position().xy,tip.xy)<square(radius);
    };
    // Compact in place. Splitting a clipped quad adds one triangle to
    // the end, outside the range being visited.
    for(std::size_t i=keep;i<end;i+=3) {
        U32 a=index[i],b=index[i+1],c=index[i+2];
        const auto& v=mesh.vertices[a];
        if((v.tag>>16)!=Body || v.z<tip.z-.16f || v.u==float(WheelLiner)) {
            index[keep++]=a;index[keep++]=b;index[keep++]=c;
            continue;
        }
        bool cut[]={inside(a),inside(b),inside(c)};
        U32 face[4]{};
        int n=0;
        for(int j=0;j<3;++j) {
            int k=(j+1)%3;
            U32 x=index[i+j],y=index[i+k];
            if(!cut[j]) face[n++]=x;
            if(cut[j]!=cut[k]) face[n++]=cut[j]?edge(x,y):edge(y,x);
        }
        if(n) {
            for(int j=0;j<3;++j) index[keep++]=face[j];
            if(n==4) m.tri(face[0],face[2],face[3]);
        }
    }
    index.erase(index.begin()+keep,index.begin()+end);
}
void tailpipe(Builder& m,Car model,V3 tip,float radius,float projection) {
    auto first=m.mesh.vertices.size();
    pipeSocket(m,tip,.91f*radius);
    bool sport=model==Car::filo,tourer=model==Car::cala;
    SurfaceStyle brushed{Anodized,sport?0x565970u:0x8E9297u,Body};
    SurfaceStyle steel{Polished,sport?0xADC0CAu:tourer?0xD5DADFu:0xBBBDBFu,Body};
    SurfaceStyle tint{Rim,sport?0x5F5248u:0x48474Au,Body};
    constexpr SurfaceStyle inner{Rim,0x242328,Body},soot{Matte,0x080707,Body};
    int slices=sport?32:24;
    auto point=[&](float u,float r,float depth) {
        float x=std::cos(tau*u),y=std::sin(tau*u);
        float rake=(sport?.151f:tourer?.025f:.085f)*radius*(1-r*y)*saturate(1-depth/projection);
        return tip+radius*r*(across*x+up*y)-(depth+rake)*aft;
    };
    auto cone=[&](float r0,float d0,float r1,float d1,SurfaceStyle finish) {
        m.patch(slices,1,[&](float u,float v){
            return point(u,std::lerp(r0,r1,v),std::lerp(d0,d1,v));
        },V3{},finish);
    };
    cone(1.072f,.15f,1.072f,projection-.006f,carbon);
    cone(1.072f,projection-.006f,.964f,projection-.003f,black);
    cone(.965f,projection+.009f,1.f,.005f,brushed);
    m.patch(slices,4,[&](float u,float v){
        return point(u,.936f+.064f*std::cos(pi*v),.005f*(1-std::sin(pi*v)));
    },V3{},steel);
    cone(.872f,.005f,.837f,.019f,tint);
    cone(.837f,.019f,.652f,.044f,inner);
    cone(.652f,.044f,.592f,.041f,tint);
    cone(.592f,.041f,.574f,.069f,inner);
    cone(.574f,.069f,.574f,.124f,soot);
    // Turn the pipe up behind the bumper. The upper bend closes the
    // line of sight up the pipe, including in a low-angle reflection.
    auto elbow=[&](float u,float v) {
        float t=.5f*pi*v;
        V3 vertical=std::cos(t)*up+std::sin(t)*aft;
        V3 centre=tip-aft*.124f+.086f*(up-vertical);
        return centre+.574f*radius*(across*std::cos(tau*u)+vertical*std::sin(tau*u));
    };
    m.patch(slices,3,elbow,V3{},soot);
    U32 centre=m.vertex(tip-aft*.21f+up*.086f,-up,soot);
    for(int i=0;i<=slices;++i) {
        auto p=m.vertex(elbow(float(i)/slices,1),-up,soot);
        if(i) m.tri(centre,p-1,p);
    }
    // Store the pipe axis in the sleeve and supporting flange UVs, so
    // both follow the same bend. A taller, narrower flange clears the
    // neighbouring tip on the Bruma.
    for(std::size_t i=0;i<m.mesh.vertices.size();++i) {
        auto& v=m.mesh.vertices[i];
        if(i<first) {
            if((v.tag>>16)!=Body || v.z<tip.z-.16f || v.u<0) continue;
            auto mat=v.tag&65535;
            if(mat!=Paint && mat!=Carbon && mat!=Grille && mat!=Anodized) continue;
            if(square(v.x-tip.x)+square(.84f*(v.y-tip.y))>=square(1.115f*radius)) continue;
        }
        v.u=float(Tailpipe)-tip.y;
        v.v=tip.x;
    }
}
void plate(Builder& m,V3 p,bool narrow) {
    // Stamp the label and the holder on the same grid, so both follow a
    // bent bumper without the centre of the plate disappearing into it.
    float width=narrow?.18f:.194f,height=narrow?.04f:.045f;
    auto holder=[&](float u,float v){
        return p+V3{(2*u-1)*(width+.012f),(1-2*v)*(height+.008f),narrow?.009f:.007f};
    };
    m.patch(16,4,holder,aft,carbon);
    m.patch(16,4,[&](float u,float v){
        return p+V3{(2*u-1)*width,(1-2*v)*height,narrow?.011f:.009f};
    },aft,{Plate,0x0E1319,Body});
    for(float s:{-1.f,1.f}) {
        float t=.5f*(1+s);
        m.patch(16,1,[&](float u,float v){return holder(u,t)-aft*.019f*v;},-s*up,carbon);
        m.patch(4,1,[&](float u,float v){return holder(t,u)-aft*.019f*v;},s*across,carbon);
        V3 pin=holder(t,.5f)-across*s*.006f;
        m.tube(pin,pin+aft*.004f,.003f,trim,7);
    }
}
float waistHeight(Car model,float x,float z) {
    Skin shell{model==Car::filo,spec(model).electric(),{}};
    return shell.upper(x/shell.width(z),z).y;
}
void buildSkin(Builder& m,Car model) {
    Skin body{model==Car::filo,spec(model).electric(),{Paint,paintColor(model),Body}};
    body.shell(m);
    if(body.gt) body.filo(m);
    else if(body.electric) body.arco(m);
    else body.cala(m);
}
}
