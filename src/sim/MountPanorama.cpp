#include "Track.hpp"
#include <fstream>
#include <stdexcept>

namespace autodromo {
namespace {
// The order follows Motorsport Australia's circuit diagram. Distances are
// measured along the fitted 3D centreline, from the time-trial control line.
constexpr Turn mountTurns[]={
    {322,"Hell Corner"}, {1453,"Griffins Bend"}, {1839,"The Cutting"}, {1950,"The Cutting"},
    {2095,"Griffin's Mount"}, {2275,"Reid Park"}, {2380,"Reid Park"}, {2526,"Frog Hollow"},
    {2660,"Sulman Park"}, {2955,"McPhillamy Park"}, {3261,"Brock's Skyline"}, {3336,"The Esses"},
    {3399,"The Esses"}, {3475,"The Dipper"}, {3528,"The Esses"}, {3639,"The Esses"},
    {3718,"The Esses"}, {3841,"Forrest's Elbow"}, {4070,"Conrod Straight"}, {5195,"The Chase"},
    {5474,"The Chase"}, {5577,"The Chase"}, {6040,"Murray's Corner"}
};
constexpr Turn spaTurns[]={
    {232,"La Source"}, {904,"Eau Rouge"}, {998,"Raidillon"}, {1129,"Raidillon"},
    {2286,"Les Combes"}, {2332,"Les Combes"}, {2506,"Malmedy"}, {2915,"Bruxelles"},
    {3140,"Speaker's Corner"}, {3660,"Pouhon"}, {3929,"Pouhon"},
    {4375,"Fagnes"}, {4504,"Fagnes"}, {4785,"Stavelot"}, {5002,"Paul Frère"},
    {5759,"Blanchimont"}, {6056,"Blanchimont"}, {6600,"Bus Stop"}, {6654,"Bus Stop"}
};
static_assert(std::size(spaTurns)==circuitInfo(Circuit::spa).turns);
constexpr Turn bayTurns[]={
    {179,"El Faro"}, {367,"La Costanera"}, {553,"El Mirador"}, {714,"La Horquilla"},
    {931,"La Cantera"}, {1170,"Los Pinos"}, {1390,"El Espigón"}, {1651,"La Bahía"}
};
void expect(bool ok) {
    if(!ok) throw std::runtime_error("Datos del circuito incompletos o incompatibles");
}
template<class T> T read(std::istream& in) {
    T value{};
    expect(bool(in.read(reinterpret_cast<char*>(&value),sizeof(T))));
    return value;
}
float ease(float t) {
    t=saturate(t);
    return t*t*(3.f-2.f*t);
}
struct Grid {
    V2 root{},spacing{};
    int width{},height{};
    std::vector<std::int16_t> cells;
    void load(std::istream& in,int expectedW,int expectedH) {
        width=read<int>(in);
        height=read<int>(in);
        expect(width==expectedW && height==expectedH);
        root=read<V2>(in);
        spacing=read<V2>(in);
        expect(simd_length(root)<25000 && spacing.x>3.f && spacing.x<45.f && spacing.y>3.f && spacing.y<45.f);
        cells.resize(width*height);
        expect(bool(in.read(reinterpret_cast<char*>(cells.data()),cells.size()*sizeof(cells[0]))));
    }
    float sample(V2 location) const {
        auto p=simd_clamp((location-root)/spacing,V2{0,0},V2{float(width-1),float(height-1)});
        int x=std::min(width-2,int(p.x)),z=std::min(height-2,int(p.y));
        auto at=[&](int j){return std::lerp(float(cells[j]),float(cells[j+1]),p.x-x);};
        return std::lerp(at(z*width+x),at((z+1)*width+x),p.y-z)*.01f;
    }
};
}

class Landscape {
public:
    Grid nearGrid,farGrid;
    V2 origin{};
    float step{};
    std::vector<std::uint8_t> canopy;
    float height(V2 p) const {
        auto a=p-nearGrid.root;
        auto b=nearGrid.spacing*V2{float(nearGrid.width-1),float(nearGrid.height-1)}-a;
        float inset=simd_reduce_min(simd_min(a,b));
        if(inset>=110) return nearGrid.sample(p);
        if(inset<=0) return farGrid.sample(p);
        return std::lerp(farGrid.sample(p),nearGrid.sample(p),ease(inset/110));
    }
};

float Track::terrain(V2 p) const { return landscape_ ? landscape_->height(p) : 0.f; }
float Track::canopy(V2 p) const {
    if(!landscape_ || landscape_->canopy.empty()) return 0;
    V2 cell=(p-landscape_->origin)/landscape_->step;
    if(simd_reduce_min(cell)<0 || simd_reduce_max(cell)>=560) return .68f;
    return landscape_->canopy[int(cell.y)*560+int(cell.x)]/255.f;
}
std::span<const Turn> Track::turns() const {
    if(spa()) return spaTurns;
    if(mountain()) return mountTurns;
    return bayTurns;
}
std::array<float,3> Track::sectors() const {
    if(spa()) return {2243.5f,5112.7f,length_};
    if(mountain()) return {2414,3939,length_};
    return {615.f,1230.f,length_};
}

void Track::loadSurvey(const std::filesystem::path& assets) {
    auto name=spa()?"Spa.bht":"MountPanorama.bht";
    std::ifstream in(assets/name,std::ios::binary);
    if(!in) throw std::runtime_error(std::string("Falta ")+name);
    auto signature=read<std::array<char,8>>(in);
    expect(std::string_view(signature.data(),8)==(spa()?"SPA00001":"BATH0001"));
    int n=read<int>(in);
    length_=read<float>(in);
    expect(n==4096 && length_==(spa()?7004:6213));
    step_=length_/n;
    stations_.resize(n);
    for(int i=0;i<n;++i) {
        auto& s=stations_[i];
        s.distance=i*step_;
        s.point=read<V2>(in);
        s.height=read<float>(in);
        expect(simd_length(s.point)<2500 && std::abs(s.height)<200);
    }
    auto land=std::make_shared<Landscape>();
    if(spa()) {
        land->nearGrid.load(in,780,1170);
        land->farGrid.load(in,640,480);
        land->origin=read<V2>(in);
        land->step=read<float>(in);
        expect(simd_length(land->origin)<5000 && land->step>9 && land->step<11);
        land->canopy.resize(560*560);
        expect(bool(in.read(reinterpret_cast<char*>(land->canopy.data()),land->canopy.size())));
    } else {
        land->nearGrid.load(in,512,580);
        land->farGrid.load(in,630,585);
    }
    expect(in.peek()==std::char_traits<char>::eof());
    landscape_=land;
    auto st=[&](int i)->const Station& {return stations_[(i+n)%n];};
    for(int i=0;i<n;++i) {
        auto& s=stations_[i];
        const auto& a=st(i-1);
        const auto& b=st(i+1);
        expect(std::abs(simd_distance(a.world(),s.world())-step_)<.003f);
        expect(std::abs(s.height-a.height)<.27f);
        s.forward=simd_normalize(b.point-a.point);
        s.grade=(b.height-a.height)/simd_distance(a.point,b.point);
        // Widths and clearances are an interpretation, not survey attributes.
        float d=s.distance;
        if(spa()) {
            // Soft transitions between pit walls, forested straights and
            // the gravel traps. Keep the inside kerb clear of the hairpins.
            auto zone=[d](float from,float to,float fade) {
                return ease((d-from)/fade)*ease((to-d)/fade);
            };
            float pit=1-ease((std::abs(std::remainder(d,length_))-110.f)/100.f);
            float paddock=zone(260,810,90);
            float eau=zone(815,1325,110);
            float combes=zone(2050,2590,96);
            float pouhon=zone(3460,4020,126);
            float fagnes=zone(4130,4630,112);
            float blanchimont=zone(5630,6320,110);
            s.width=6.07f+.66f*pit+.38f*combes+.48f*fagnes+.33f*pouhon;
            s.leftWall=s.width+6.1f-3.45f*pit+6*eau+8*combes+7*fagnes+6*zone(2750,3070,85);
            s.rightWall=s.width+6.45f-2.8f*pit-3.2f*paddock+8*eau+7*combes+13*pouhon+6*fagnes+8*blanchimont;
            continue;
        }
        float mountain=ease((d-1530)/240)*ease((4090-d)/250);
        float pit=1.f-ease(std::abs(std::remainder(d,length_)-47.f)/310.f);
        float chase=ease((d-4970)/180)*ease((5840-d)/140);
        float cutting=ease((d-1740)/120)*ease((2180-d)/120);
        float esses=ease((d-3060)/160)*ease((3910-d)/160);
        s.width=5.63f-.89f*mountain-.35f*cutting+1.36f*pit+.46f*chase;
        float narrow=2.2f-.74f*cutting-.85f*esses;
        float side=std::lerp(3.68f,narrow,mountain);
        s.leftWall=s.width+side+4.8f*chase+2.45f*pit;
        s.rightWall=s.width+side+3.25f*chase;
    }
    for(int i=0;i<n;++i) {
        auto& s=stations_[i];
        float span=simd_distance(st(i+2).point,st(i-2).point);
        expect(span>5.7f);
        s.curvature=simd_dot(st(i+2).forward-st(i-2).forward,rightOf(s.forward))/span;
        s.verticalCurve=(std::atan(st(i+3).grade)-std::atan(st(i-3).grade))/(6*step_);
        expect(std::abs(s.curvature)<(spa()?.083f:.055f) && std::abs(s.verticalCurve)<.0045f);
    }
    for(int i=0;i<n;++i) {
        auto& s=stations_[i];
        float mean=0;
        for(int j=-15;j<=15;j++) mean+=(16-std::abs(j))*st(i+j).curvature/256.f;
        if(spa()) {
            float camber=.025f+.013f*ease((s.distance-3330)/190)*ease((4100-s.distance)/190);
            s.bank=-camber*std::tanh(54*mean);
            continue;
        }
        float adverse=ease((s.distance-1290)/118)*ease((1625-s.distance)/108);
        s.bank=-.036f*std::tanh(48*mean)*(1-1.97f*adverse);
    }
}
}
