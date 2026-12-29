#include "Track.hpp"
#include "PitLane.hpp"
#include <array>
#include <limits>

namespace autodromo {
namespace {
// Bahía Clara. The start line is at s = 0, before the north hairpin.
constexpr V2 knots[] = {{0,0}, {0,-102}, {5,-179}, {43,-237}, {115,-270},
    {198,-263}, {257,-220}, {271,-151}, {225,-94}, {151,-65}, {118,-13},
    {145,49}, {221,75}, {302,29}, {358,37}, {400,99}, {388,160}, {309,207},
    {212,221}, {111,225}, {47,202}, {6,150}, {0,85}};
V2 curve(int k, float t) {
    constexpr int count = int(std::size(knots));
    V2 a = knots[(k+count-1)%count], b = knots[k], c = knots[(k+1)%count], d = knots[(k+2)%count];
    return .5f * (2*b + t*((c-a) + t*((2*a-5*b+4*c-d) + t*(3*(b-c)+d-a))));
}
}
Track::Track(Circuit id,const std::filesystem::path& assets) : id_(id) {
    if(elevated()) { loadSurvey(assets); bounds(); return; }
    constexpr int n = int(std::size(knots));
    constexpr int sub = 96;
    std::array<float, n*sub+1> arc{};
    V2 last = knots[0];
    for (int i = 1; i <= n*sub; ++i) {
        V2 p = curve(i/sub % n, float(i%sub)/sub);
        arc[i] = arc[i-1] + simd_distance(p, last);
        last = p;
    }
    length_ = arc.back();
    int count = int(std::ceil(length_ / 1.6f));
    step_ = length_ / count;
    stations_.resize(count);
    for (int i=0; i<count; ++i) {
        float s = i * step_;
        int j = int(std::upper_bound(arc.begin(), arc.end(), s) - arc.begin()) - 1;
        float f = (s - arc[j]) / (arc[j+1] - arc[j]);
        auto& st = stations_[i];
        st.point = curve(j/sub, (j%sub+f)/sub);
        st.distance = s;
    }
    for (int i=0; i<count; ++i) {
        V2 a = stations_[(i+count-1)%count].point, b = stations_[(i+1)%count].point;
        auto& st = stations_[i];
        st.forward = simd_normalize(b-a);
        st.curvature = simd_dot((b-st.point)-(st.point-a), rightOf(st.forward)) / square(step_);
    }
    bounds();
}
Track::Track(TestCourse course):id_(Circuit::bahia) {
    if(course==TestCourse::handlingPad) {
        // Analytic flat asphalt for measured steering inputs. The car may
        // drive an arbitrary slalom, spiral or reversing manoeuvre.
        handlingPad_=true;
        step_=length_=stripLength;
        mapSize_={length_,length_};
        Station flat{{0,0},{0,-1}};
        flat.width=flat.leftWall=flat.rightWall=.5f*length_;
        stations_.push_back(flat);
        return;
    }
    // Keep the test vehicle clear of the joins, including the final
    // stop after a mile of cooling. Both circles are mirror images.
    bool straight=course==TestCourse::dragStrip;
    float direction=course==TestCourse::counterClockwise?-1.f:1.f;
    float side=straight?stripLength:0.f;
    float r=skidRadius;
    length_=2*(side+pi*r);
    int count=straight?int(std::ceil(length_/1.25f)):768;
    step_=length_/count;
    stations_.reserve(count);
    for(int i=0;i<count;++i) {
        float station=i*step_;
        bool returning=2*i>=count;
        float d=station-(returning?.5f*length_:0.f);
        float angle=std::max(0.f,d-side)/r;
        float sine=std::sin(angle),cosine=std::cos(angle);
        V2 p{-r*cosine,-std::min(d,side)-r*sine},f{sine,-cosine};
        if(returning) {
            p={-p.x,-side-p.y};
            f=-f;
        }
        p.x*=direction;
        f.x*=direction;
        stations_.push_back({p,f,station,d<side?0:direction/r});
    }
    bounds();
}
void Track::bounds() {
    V2 lo=stations_[0].point,hi=lo;
    for(const auto& st:stations_) {
        lo=simd_min(lo,st.point);
        hi=simd_max(hi,st.point);
    }
    mapSize_=hi-lo;
    mapCenter_=.5f*(hi+lo);
}

Station Track::at(float s) const {
    if(handlingPad_) {
        auto station=stations_.front();
        station.distance=s;
        station.point={0,-s};
        return station;
    }
    s = wrapped(s, length_);
    float q = s/step_;
    int i = std::min(int(q), int(stations_.size())-1);
    float f = q-i;
    auto& a = stations_[i];
    auto& b = stations_[(i+1)%stations_.size()];
    Station st{a.point+(b.point-a.point)*f, simd_normalize(a.forward+(b.forward-a.forward)*f),
               s, std::lerp(a.curvature,b.curvature,f)};
    if(elevated()) {
        st.height=std::lerp(a.height,b.height,f);
        st.grade=std::lerp(a.grade,b.grade,f);
        st.bank=std::lerp(a.bank,b.bank,f);
        st.verticalCurve=std::lerp(a.verticalCurve,b.verticalCurve,f);
        st.width=std::lerp(a.width,b.width,f);
        st.leftWall=std::lerp(a.leftWall,b.leftWall,f);
        st.rightWall=std::lerp(a.rightWall,b.rightWall,f);
    }
    return st;
}

Contact Track::project(V2 p, int hint) const {
    if(handlingPad_) return {at(-p.y),p.x,0,Surface::asphalt};
    const int n = int(stations_.size());
    bool local = hint>=0 && hint<n;
    float best = std::numeric_limits<float>::max(), frac{};
    int segment{};
    for (int j=local ? hint-5 : 0; j<(local ? hint+6 : n); ++j) {
        int i = (j+n)%n;
        V2 a = stations_[i].point, delta = stations_[(i+1)%n].point-a;
        float f = saturate(simd_dot(p-a,delta) / simd_length_squared(delta));
        float dist = simd_length_squared(p-a-f*delta);
        if (dist < best) { best=dist; segment=i; frac=f; }
    }
    if (local && (segment==(hint+n-5)%n || segment==(hint+5)%n || best>square(spa()?33.f:wall+3)))
        return project(p);
    Station atPoint = at((segment+frac) * step_);
    float x = simd_dot(p-atPoint.point, rightOf(atPoint.forward));
    auto surface=surfaceAt(x,atPoint.width);
    if(surface==Surface::gravel) {
        float s=stations_[segment].distance;
        surface=!elevated() && x>0 && PitLane::apron(std::remainder(s,length_))?
            Surface::runoff:outerSurface(s);
    }
    return {atPoint,x,segment,surface};
}
Surface Track::outerSurface(float s) const {
    if(spa()) {
        if(s<750 || s>6510 || (s>1070 && s<1290) || (s>2140 && s<2450))
            return Surface::runoff;
        if((s>1310 && s<2120) || (s>4700 && s<6200)) return Surface::grass;
    }
    if(mountain()) {
        if(s>length_-150 || s<236) return Surface::runoff;
        if((s>422 && s<1348) || (s>3923 && s<5136)) return Surface::grass;
    }
    return Surface::gravel;
}
Surface Track::surfaceAt(float x,float width) {
    x = std::abs(x)+(halfWidth-width);
    if (x <= halfWidth) return Surface::asphalt;
    if (x <= halfWidth+kerbWidth) return Surface::kerb;
    return x <= shoulder ? Surface::runoff : Surface::gravel;
}
float Track::elevation(float offset,float width) {
    float x=std::abs(offset)+(halfWidth-width);
    if(x<kerbPeak) return kerbHeight*saturate((x-halfWidth)/(kerbPeak-halfWidth));
    if(x<=shoulder) return kerbHeight*saturate((halfWidth+kerbWidth-x)/(halfWidth+kerbWidth-kerbPeak));
    return -gravelFall*saturate((x-shoulder)/(gravelEnd-shoulder));
}
float Track::grip(Surface surface) {
    switch (surface) {
        case Surface::asphalt: return 1.22f;
        case Surface::kerb: return .96f;
        case Surface::runoff: return .85f;
        case Surface::gravel: return .50f;
        case Surface::grass: return .44f;
    }
    return 0;
}
}
