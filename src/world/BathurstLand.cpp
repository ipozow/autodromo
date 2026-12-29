#include "BathurstLand.hpp"
#include "Foliage.hpp"
#include <fstream>

namespace autodromo::landscape {
namespace {
float smooth(float t) {
    t=saturate(t);
    return t*t*(3.f-2.f*t);
}
constexpr SurfaceStyle paddock{Pasture,0xAFA071};
constexpr float switchDistance=FullDetailRadius;
constexpr int localStep=CellMeters,distantStep=20,horizonStep=80;
constexpr int localPatch=16,ridgeX=9,ridgeZ=13;
static_assert(TileMeters%(localStep*localPatch)==0);
static_assert(2160==3*ridgeX*horizonStep && 3120==3*ridgeZ*horizonStep);
bool diagonalAC(float a,float b,float c,float d) {
    return std::abs(a-c)<std::abs(b-d);
}

// Uniform tiles share the same base DEM. Skirts hide the T-junctions when
// neighbouring tiles choose different LODs without adding a second road mesh.
void tile(SectorBuilder& m,const Ground& ground,int x0,int z0,int width,int height,int grid,bool remote,
          TerrainCover* cover=nullptr) {
    int w=width/grid,h=height/grid;
    U32 start=U32(m.mesh.vertices.size());
    for(int z=0;z<=h;++z) for(int x=0;x<=w;++x) {
        V2 p{float(x0+x*grid),float(z0+z*grid)};
        float y=remote?ground.track.terrain(p):ground.height(p,nullptr,grid>=distantStep);
        SurfaceStyle surface=paddock;
        if(ground.track.spa()) {
            // Use the sampled canopy to colour hills beyond the last tree LOD.
            float forest=ground.track.canopy(p);
            surface={Grass,(U32(145-91*forest)<<16)|(U32(160-80*forest)<<8)|U32(95-42*forest)};
        }
        m.vertex(xz(p,y),up,surface,p);
    }
    auto index=[&](int x,int z){return start+z*(w+1)+x;};
    auto pt=[&](int x,int z){return m.mesh.vertices[index(std::clamp(x,0,w),std::clamp(z,0,h))].position();};
    for(int z=0;z<=h;++z) for(int x=0;x<=w;++x) {
        auto& v=m.mesh.vertices[index(x,z)];
        V3 n=unit(simd_cross(pt(x,z+1)-pt(x,z-1),pt(x+1,z)-pt(x-1,z)));
        v.nx=n.x;v.ny=n.y;v.nz=n.z;
    }
    // Walk square patches within each tile. A 512-triangle visibility
    // range on the local grid is now 80 x 80 m instead of a 240 m strip.
    // Original corner samples, split diagonals and boundary skirts remain.
    const int dx=remote?ridgeX:cover?localPatch:w, dz=remote?ridgeZ:cover?localPatch:h;
    for(int z1=0;z1<h;z1+=dz) for(int x1=0;x1<w;x1+=dx) {
        for(int z=z1;z<z1+dz;++z) for(int x=x1;x<x1+dx;++x) {
            auto a=index(x,z),b=index(x+1,z),c=index(x+1,z+1),d=index(x,z+1);
            if(cover) {
                // A triangle cannot dip below its lowest vertex. Read the
                // same four corners that will be rasterized, on either diagonal.
                float low=std::min({pt(x,z).y,pt(x+1,z).y,pt(x,z+1).y,pt(x+1,z+1).y});
                float high=std::max({pt(x,z).y,pt(x+1,z).y,pt(x,z+1).y,pt(x+1,z+1).y});
                int col=(x0-int(cover->limits.x))/grid+x;
                int row=(z0-int(cover->limits.y))/grid+z;
                cover->cells[row*CellsAcross+col]=V4{low,low,low,high};
            }
            if(diagonalAC(pt(x,z).y,pt(x+1,z).y,pt(x+1,z+1).y,pt(x,z+1).y)) {
                m.tri(a,d,c);m.tri(a,c,b);
            } else {m.tri(b,a,d);m.tri(b,d,c);}
        }
    }
    auto seam=[&](V3 a,V3 b) {
        V3 gap=up*(remote?24.f:9.f);
        m.quad(a,b,b-gap,a-gap,ground.track.spa()?SurfaceStyle{Grass,0x566A3F}:paddock,up);
    };
    for(int x=0;x<w;++x) {
        seam(pt(x,0),pt(x+1,0)); seam(pt(x,h),pt(x+1,h));
    }
    for(int z=0;z<h;++z) {
        seam(pt(0,z),pt(0,z+1)); seam(pt(w,z),pt(w,z+1));
    }
}

// Separable minimum filters. Each level joins three adjacent intervals
// from the previous one, covering 3, 9 and 27 cells in each direction.
void filterTerrain(TerrainCover& terrain) {
    auto& cells=terrain.cells;
    std::vector<float> across(cells.size());
    for(int level=0,step=1;level<3;++level,step*=3) {
        int source=std::max(0,level-1);
        for(int z=0;z<CellsAlong;++z) for(int x=0;x<CellsAcross;++x) {
            int i=z*CellsAcross+x;
            across[i]=std::min({cells[i][source],cells[i-std::min(x,step)][source],
                                cells[i+std::min(CellsAcross-1-x,step)][source]});
        }
        for(int z=0;z<CellsAlong;++z) for(int x=0;x<CellsAcross;++x) {
            int i=z*CellsAcross+x;
            cells[i][level]=std::min({across[i],across[i-CellsAcross*std::min(step,z)],
                                      across[i+CellsAcross*std::min(step,CellsAlong-1-z)]});
        }
    }
}
}

Ground::Ground(const Track& t,const std::filesystem::path& assets)
    : track(t),origin(t.spa()?V2{-1200,-1440}:V2{-1200,-320}),neighbours_(rows*columns) {
    if(t.mountain()) {
        cover.resize(fieldWidth*fieldHeight);
        std::ifstream data(assets/"Bathurst.cover",std::ios::binary);
        if(!data.read(reinterpret_cast<char*>(cover.data()),cover.size()*sizeof(cover[0])) ||
           data.peek()!=std::char_traits<char>::eof())
            throw std::runtime_error("Cobertura del valle de Bathurst incompleta");
    }
    int i=0;
    for(const auto& station:t.stations()) {
        auto p=(station.point-origin)/float(cell);
        for(int z=int(p.y)-1;z<=int(p.y)+1;++z) for(int x=int(p.x)-1;x<=int(p.x)+1;++x)
            if(z>=0 && z<rows && x>=0 && x<columns) neighbours_[z*columns+x].push_back(i);
        ++i;
    }
}
V4 Ground::land(V2 point) const {
    if(cover.empty()) return V4{0,0,0,track.canopy(point)};
    int x=std::clamp(int((point.x+10240)/10),0,fieldWidth-1);
    int z=std::clamp(int((point.y+9600)/10),0,fieldHeight-1);
    auto cellData=cover[z*fieldWidth+x];
    return V4{float(cellData.x),float(cellData.y),float(cellData.z),float(cellData.w)}*
        V4{1/3.5f,1/3.5f,1/3.5f,1.2f}/255.f-V4{0,0,0,.2f};
}
int Ground::nearest(V2 point,float& closest) const {
    auto grid=(point-origin)/float(cell);
    if(grid.x<0 || grid.y<0 || grid.x>=columns || grid.y>=rows) return -1;
    const auto& list=neighbours_[int(grid.y)*columns+int(grid.x)];
    closest=square(40.f);
    int index=-1;
    // Stations enter each cell in route order. A strict comparison always
    // keeps the earlier station at an exact tie, including across the line.
    for(int j:list) {
        float d=simd_distance_squared(point,track.stations()[j].point);
        if(d<closest) {closest=d;index=j;}
    }
    return index;
}

V3 Ground::approach(V2 point) const {
    float closest{};
    auto hit=track.project(point,nearest(point,closest));
    float back=std::clamp(1.8f*std::abs(hit.offset),35.f,68.f);
    return track.at(hit.road.distance-back).world(0)+up*1.3f;
}

float Ground::height(V2 point,float* clearance,bool coarse) const {
    float raw=track.terrain(point);
    if(clearance) *clearance=10000;
    float closest{};
    int index=nearest(point,closest);
    if(index<0) return raw;
    auto& st=track.stations()[index];
    float side=simd_dot(point-st.point,rightOf(st.forward));
    float gap=std::sqrt(closest)-st.boundary(side);
    if(clearance) *clearance=gap;
    float floor=st.height+simd_dot(st.gradient(),point-st.point);
    float road=floor-.38f-.038f*std::max(0.f,-gap);
    // The elevation raster predates the excavated lane in both paddocks.
    // Extend the road cut below the apron and building slab, feathering
    // the ends into natural ground. Keep the opposite bank untouched.
    float cut=0;
    if((track.spa()?side:-side)>0) {
        float s=std::remainder(st.distance,track.length());
        float first=track.spa()?-274.f:-103.f,last=track.spa()?111.f:188.f;
        float weight=smooth((s-first+17.f)/17.f)*smooth((last+17.f-s)/17.f);
        cut=weight*std::max(0.f,35.f-st.boundary(side));
    }
    float fade=smooth((gap-cut-1.f)/13.f);
    float natural=std::lerp(road,raw,fade);
    if(coarse) natural-=3.f*(1-smooth((gap-6.f)/15.f));
    return natural;
}

float Ground::surface(V2 point,bool distant) const {
    // All three grids meet on multiples of their cell size. At the valley
    // boundary a few groves extend east onto the 80 m horizon mesh.
    float z0=track.spa()?-1440.f:-480.f;
    bool remote=point.x<-1200 || point.x>=960 || point.y<z0 || point.y>=z0+3120;
    float step=remote?horizonStep:(distant?distantStep:localStep);
    V2 lower=V2{std::floor(point.x/step),std::floor(point.y/step)}*step;
    V2 uv=(point-lower)/step;
    auto sample=[&](float x,float z) {
        V2 p=lower+V2{x,z}*step;
        return remote?track.terrain(p):height(p,nullptr,distant);
    };
    float a=sample(0,0),b=sample(1,0),c=sample(1,1),d=sample(0,1);
    if(diagonalAC(a,b,c,d)) {
        if(uv.y<uv.x) return a+uv.x*(b-a)+uv.y*(c-b);
        return a+uv.y*(d-a)+uv.x*(c-d);
    }
    if(uv.x+uv.y<1) return a+uv.x*(b-a)+uv.y*(d-a);
    return c+(1-uv.x)*(d-c)+(1-uv.y)*(b-c);
}

U32 valley(SectorBuilder& m,const Ground& field,TerrainCover& terrain) {
    int z0=field.track.spa()?-1440:-480;
    static_assert(CellsAcross*CellMeters==9*TileMeters && CellsAlong*CellMeters==13*TileMeters);
    terrain.limits=V4{-1200.f,float(z0),1.e6f,-1.e6f};
    terrain.cells.resize(CellsAcross*CellsAlong);
    // 23 km of horizon around the mountain. Coarse patches are also used to
    // render the distant environment map once, before the first frame.
    for(int j=-4;j<=4;++j) for(int i=-4;i<=4;++i) {
        if(!i && !j) continue;
        int ox=-1200+i*2160,oz=z0+j*3120;
        tile(m,field,ox,oz,2160,3120,horizonStep,true);
        m.finish(0,17000);
        // Keep the ridge's original LOD anchor. Each of its nine
        // patches can now fail the view test on its own. The last
        // range holds only the skirt joining the neighbouring ridges.
        auto strip=m.batches.back();
        m.batches.pop_back();
        constexpr unsigned stride=ridgeX*ridgeZ*6;
        for(unsigned k=0;k<9;++k) {
            auto patch=strip;
            patch.count=stride;
            m.batches.push_back(patch);
            strip.first+=stride;
            strip.count-=stride;
        }
        m.batches.push_back(strip);
    }
    auto base=m.batches.size();
    for(int j=0;j<13;++j) for(int i=0;i<9;++i) {
        tile(m,field,-1200+i*TileMeters,z0+j*TileMeters,TileMeters,TileMeters,distantStep,false);
        m.finish(switchDistance,17000);
    }
    auto ridges=U32(m.mesh.indices.size());
    for(int j=0;j<13;++j) for(int i=0;i<9;++i) {
        tile(m,field,-1200+i*TileMeters,z0+j*TileMeters,TileMeters,TileMeters,localStep,false,&terrain);
        m.finish(0,switchDistance);
        unify(m.batches[base++],m.batches.back());
        float center=m.batches.back().sphere.y;
        terrain.limits.z=std::min(terrain.limits.z,center);
        terrain.limits.w=std::max(terrain.limits.w,center);
    }
    filterTerrain(terrain);
    return ridges;
}

namespace {
void gum(SectorBuilder& m,Tree t,Random& rng,V3 observer) {
    t.tint=standTint(t);
    // Irregular, pale branches with low forks and hanging sprays.
    float h=t.height;
    auto polar=[](float theta){return V3{std::cos(theta),0,std::sin(theta)};};
    auto bend=polar(t.seed);
    V3 fork=t.base+(up*.36f+bend*.063f)*h;
    V3 shoulder=fork+(up*.184f-bend*.045f)*h;
    constexpr U32 bark[]={0x635543,0x796B58,0x968776,0xAA9D8C,0xB4A89A};
    auto limb=[&](V3 p,V3 q,V3 bow,float r,float end,int n) {
        auto d=unit(q-p);
        auto a=unit(simd_cross(d,south)),b=simd_cross(d,a);
        U32 start=U32(m.mesh.vertices.size());
        // Bark colors and normals wrap at the seam. Share those vertices
        // so each small branch has room for a bend without more geometry.
        p-=d*(r*.67f);
        q+=d*(end*.42f);
        int sections=simd_length_squared(bow)>0?2:1;
        for(int i=0;i<n;++i) {
            float angle=tau*i/n;
            auto normal=std::cos(angle)*a+std::sin(angle)*b;
            float ridge=std::sin(angle*3+t.seed)+.51f*std::cos(angle*2);
            for(int j=0;j<=sections;++j) {
                float f=float(j)/sections;
                auto center=p+(q-p)*f+(j==1?bow:V3{});
                float radius=std::lerp(r,end,f)*(1+.065f*ridge);
                float light=.46f+.22f*ridge+.23f*f;
                auto color=bark[std::clamp(int(5*light),0,4)];
                m.vertex(center+normal*radius,normal,{Trunk,color},{float(i)/n,f});
                if(j) {
                    U32 x=start+(sections+1)*i+j-1,y=start+(sections+1)*((i+1)%n)+j-1;
                    m.tri(x,x+1,y);m.tri(y,x+1,y+1);
                }
            }
        }
    };
    auto knee=bend*(h*.021f),neck=polar(t.seed+1.2f)*(h*.017f);
    limb(t.base,fork,knee,h*.018f,h*.011f,6);
    limb(fork,shoulder,neck,h*.012f,h*.007f,5);
    for(int i=0;i<8;++i) {
        auto dir=polar(t.seed+i*2.4f),across=simd_cross(up,dir);
        float u=i<3?.82f+.09f*i:.32f+.17f*(i-3);
        auto start=i<3?t.base+(fork-t.base)*u:fork+(shoulder-fork)*u;
        start+=(i<3?knee:neck)*(1-std::abs(2*u-1));
        auto joint=start+dir*t.radius*(.28f+.35f*rng())+up*h*(.082f+.136f*rng());
        // The highest three joints sit inside the crown.
        auto bendOut=i<5?h*(dir*.020f+across*(.036f*std::sin(1.31f*i+t.seed))):V3{};
        limb(start,joint,bendOut,h*.008f,h*.0036f,3);
        for(int j=0;j<3;++j) {
            float angle=t.seed+float(i*3+j)*2.4f;
            auto top=joint+dir*(.2f+.21f*rng())*t.radius+up*(.21f+.13f*rng())*h
                           +across*(j-1)*t.radius*.21f;
            auto span=polar(angle)*t.radius*(.48f+rng()*.33f)+up*(.062f*h*std::sin(angle*1.31f));
            auto base=j==1?(joint+start)*.5f+bendOut:joint;
            if(j==1) top-=up*(h*.067f);
            span=branchSpan(span,base,top,observer-.5f*(base+top));
            auto uv=Foliage::spray((i+j)%2?Spray::gum:Spray::willow,j==1);
            m.quad(base-span,base+span,top+span,top-span,{Bough,t.tint},
                   unit(dir+up*.54f),uv.root,uv.tip);
        }
    }
}

// Original rows of eucalypts and columnar farm trees. The ends of each
// planting follow a field boundary, but trunks need not sit on a ruler.
void windbreaks(SectorBuilder& m,const Ground& field) {
    struct Row {V2 a,b; float spacing,scale;};
    constexpr Row rows[]={
        {{-204,-97},{-97,-61},6.4f,1.18f},{{-90,-58},{31,-37},8.9f,.97f},
        {{-58,-114},{63,-95},5.7f,1.22f},{{-195,156},{-88,177},8.1f,1.f},
        {{41,170},{106,316},6.5f,1.23f},{{-256,312},{-196,416},4.1f,1.43f},
        {{-18,659},{39,744},6.2f,1.1f},{{-368,837},{-312,668},7.1f,1.23f},
        {{-651,972},{-615,1134},8.4f,1.24f},{{-813,1460},{-716,1474},6.3f,1.f},
        {{192,2309},{277,2185},7.f,1.1f},{{260,2166},{363,2099},5.8f,1.f},
        {{292,2027},{412,2061},7.3f,.89f},{{72,1787},{157,1726},6.8f,1.3f},
        {{400,1618},{524,1660},6.f,1.2f},{{364,1403},{472,1321},8.1f,1.3f},
        {{174,1237},{247,979},8.8f,1.2f},{{478,978},{587,1004},5.6f,1.3f},
        {{573,684},{665,790},7.4f,1.18f},{{604,627},{663,419},6.9f,1.39f},
        {{572,472},{587,315},5.5f,1.24f},{{382,286},{338,331},5.f,.94f},
        {{541,219},{651,229},8.f,1.1f},{{659,71},{631,-47},5.9f,1.4f}
    };
    constexpr U32 tints[]={0x454D2E,0x444E34,0x515F3D,0x384630,0x576035,0x475B39};
    Random rng{0x7DCED903u};
    for(auto& row:rows) {
        V2 axis=simd_normalize(row.b-row.a);
        float span=simd_distance(row.a,row.b);
        bool columnar=rng()<.31f;
        float t=0;
        for(;t<span;t+=row.spacing*(.72f+.64f*rng())) {
            if(rng()<(columnar?.106f:.245f)) continue;
            V2 p=row.a+axis*t+rightOf(axis)*(rng()-.5f)*(columnar?2.5f:9.f);
            float clearance;
            field.height(p,&clearance);
            if(clearance<26.f) continue;
            float h=(columnar?7.4f+6.1f*rng():4.2f+8.3f*rng())*row.scale;
            float radius=h*(columnar?.11f:.21f+.085f*rng());
            float type=columnar?rng()*3:3.f+rng()*5;
            Tree tree{xz(p,field.surface(p)-.41f),h,radius,
                      (type+8*int(19*rng()))/31.f,tints[int(6*rng())]};
            rootedCrown(m,field,tree);
        }
        m.finish(0,1970);
    }
}

void groves(SectorBuilder& m,const Ground& field) {
    Random seed{0xACDC3921u},branches{0xB4A7297u};
    constexpr U32 tint[]={0x404D32,0x43553C,0x58663F,0x6C724B,0x515F43,0x364836,0x6B7044};
    for(int j=0;j<16;++j) for(int i=0;i<12;++i) {
        std::vector<Tree> near,far;
        for(int k=0;k<224;++k) {
            float x=-1150+178*(i+seed()),z=-250+178*(j+seed());
            if(x>-22 && x<540 && z>-82 && z<204) continue;
            if(x>485 && x<566 && z>329 && z<505) continue; // hotel forecourt
            if(x>-555 && x<-197 && z>1510 && z<1854) continue; // hillside lettering
            float clearance;
            field.height(V2{x,z},&clearance);
            bool mountain=z>930 && x<110;
            bool lookout=(z>1670 && z<2020 && x>-513 && x<265);
            V4 albedo=field.land(V2{x,z});
            float forest=smooth((.079f-albedo.x)/.047f)*smooth((albedo.w-.31f)/.33f);
            float density=(mountain?.09f:.026f)+.94f*forest;
            if(lookout) density*=.22f;
            if(x>305 && z<930) density*=.53f;
            if(clearance<12 && !lookout) density+=mountain?.23f:.085f;
            if(clearance<2.8f || seed()>density) continue;
            float height=4.f+seed()*seed()*13.f;
            if(clearance<6 && seed()<.49f) height=2.85f;
            float angle=(int(seed()*24)*8+(seed()<.73f?4:6)+seed())/31.f;
            float ground=field.surface(V2{x,z});
            Tree t{V3{x,ground-.41f,z},height,height*(.213f+.121f*seed()),angle,tint[int(seed()*7)]};
            (clearance<42 && height>4.5f?near:far).push_back(t);
        }
        if(!near.empty()) {
            for(auto& t:near) gum(m,t,branches,field.approach(horizontal(t.base)));
            m.finish(0,236);
            auto index=m.batches.size()-1;
            for(auto t:near) rootedCrown(m,field,t);
            m.finish(236,1800);
            unify(m.batches[index],m.batches.back());
        }
        for(auto t:far) rootedCrown(m,field,t);
        m.finish(0,1940);
    }
}

void town(SectorBuilder& m,const Ground& field) {
    Random rng{0x45ABC7u};
    constexpr U32 shades[]={0xCAB7A0,0xABA793,0xDDD7C8,0xA59E8D,0xC3AE95,0xBBC1BE};
    constexpr U32 roofs[]={0x7F8990,0x966554,0x625C59,0xD1CBBE,0x5D686B,0xB6BCBB};
    // Distant blocks of the town to the north and low farm buildings beside
    // the valley. Layout is scenery, not cadastral or surveyed buildings.
    for(int j=0;j<10;++j) for(int i=0;i<14;++i) {
        float x=-1600+i*325.f,z=-3420+j*320.f;
        if(std::hypot(x-825.f,.88f*(z+1810.f))>2650.f) continue;
        float busy=(x>50 && x<1380 && z<-1170)?.86f:.49f;
        for(int a=0;a<9;++a) for(int b=0;b<6;++b) {
            if(rng()>busy) continue;
            float dx=a*33.f,dz=b*49.f;
            V2 point{x+dx+.28f*dz,z+dz-.28f*dx};
            if(field.land(point).w>.41f) continue;
            float y=field.track.terrain(point);
            float h=rng()<.05f?13+rng()*12:3+rng()*4;
            float r=4.9f+3.7f*rng(),w=7+4.4f*rng();
            auto p=xz(point,y+h);
            V3 across{r,0,-r*.28f},along{w*.28f,0,w};
            auto style=SurfaceStyle{Matte,shades[int(6*rng())]};
            V3 down=up*(h+4.f);
            m.quad(p-across-along,p+across-along,p+across+along,p-across+along,
                   {Matte,roofs[int(6*rng())]},up);
            for(float side:{-1.f,1.f}) {
                auto edge=p+across*side;
                m.quad(edge-along,edge+along,edge+along-down,edge-along-down,style,across*side);
            }
            auto edge=p+along;
            m.quad(edge-across,edge+across,edge+across-down,edge-across-down,style,along);
        }
        if(i%4==3) m.finish(0,7500);
    }
    m.finish(0,7500);
}

void hillSign(SectorBuilder& m,const Ground& field) {
    // Individual strokes follow the terrain, so the letters foreshorten with
    // the actual hillside when viewed from Mountain Straight.
    auto point=[&](float x,float z) {
        V2 p{-377.f+x,1789.f+z};
        return xz(p,field.surface(p)+.54f);
    };
    auto stroke=[&](float x0,float z0,float x1,float z1) {
        V2 a{x0,z0},b{x1,z1};
        int n=int(std::ceil(simd_distance(a,b)/4));
        for(int j=0;j<n;++j) {
            auto p=a+(b-a)*(float(j)/n),q=a+(b-a)*(float(j+1)/n);
            auto normal=rightOf(simd_normalize(q-p));
            auto v=[&](V2 center,float sign){
                auto pos=center+normal*(1.23f*sign);
                return point(pos.x,pos.y);
            };
            m.quad(v(p,-1),v(p,1),v(q,1),v(q,-1),{Matte,0xFAFBF2},unit(V3{0,1,-.32f}));
        }
    };
    const char* legend="MOUNT PANORAMA";
    for(int i=0;legend[i];++i) {
        // Positive x is east, to the viewer's left when facing the hillside.
        float origin=(6.5f-i)*18.f+6.6f;
        auto line=[&](int a,int b,int c,int d){stroke(origin-a,b*2.84f,origin-c,d*2.84f);};
        auto sides=[&]{line(0,0,0,12);line(13,0,13,12);};
        switch(legend[i]) {
            case 'M': sides();line(0,12,7,5);line(7,5,13,12);break;
            case 'O': sides();line(0,0,13,0);line(0,12,13,12);break;
            case 'U': sides();line(0,0,13,0);break;
            case 'N': sides();line(0,12,13,0);break;
            case 'T': line(6,0,6,12);line(0,12,13,12);break;
            case 'P':case 'R':
                line(0,0,0,12);line(0,12,13,12);line(13,12,13,6);line(13,6,0,6);
                if(legend[i]=='R') line(7,6,13,0);
                break;
            case 'A': line(0,0,6,12);line(6,12,13,0);line(3,5,10,5);break;
            default:break;
        }
    }
    m.finish();
}
}
void bushland(SectorBuilder& m,const Ground& field) {
    town(m,field);
    groves(m,field);
    windbreaks(m,field);
    hillSign(m,field);
    grassVerges(m,field.track,&field);
}
}
