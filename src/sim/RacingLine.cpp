#include "RacingLine.hpp"
#include "Vehicle.hpp"

namespace autodromo {
namespace {
// Minimise the sum of squared changes of tangent per metre on a periodic
// polyline. Move each node along its road normal, projecting it back into
// the available corridor on each iteration. No per-course waypoint lists.
struct Node {
    V2 axis,side,position,edge,gradient;
    float limit{},offset{},look{},length{};
};
std::vector<Node> refine(const Track& track,int count,const std::vector<Node>& seed,int iterations) {
    float h=track.length()/count;
    std::vector<Node> nodes(count);
    for(int i=0;i<count;++i) {
        auto st=track.at(i*h);
        auto& n=nodes[i];
        n.axis=st.point;
        n.side=rightOf(st.forward);
        n.limit=std::min(3.75f,st.width-2.55f);
        if(!seed.empty()) {
            int j=i/2;
            float offset=seed[j].offset;
            if(i%2) offset=.5f*(offset+seed[(j+1)%seed.size()].offset);
            n.offset=n.look=std::clamp(offset,-n.limit,n.limit);
        }
    }
    for(int iteration=0;iteration<iterations;++iteration) {
        for(auto& n:nodes) n.position=n.axis+n.look*n.side;
        for(int i=0;i<count;++i) {
            auto& n=nodes[i];
            auto delta=nodes[i+1<count?i+1:0].position-n.position;
            n.length=simd_length(delta);
            n.edge=delta/n.length;
            n.gradient={};
        }
        for(int i=0;i<count;++i) {
            auto& a=nodes[i==0?count-1:i-1];
            auto& b=nodes[i];
            float cosine=simd_dot(a.edge,b.edge);
            float inv=2.f/(a.length+b.length);
            float stretch=.5f*(1.f-cosine)*inv*inv;
            a.gradient+=(a.edge*cosine-b.edge)*(inv/a.length)-a.edge*stretch;
            b.gradient+=(b.edge*cosine-a.edge)*(inv/b.length)-b.edge*stretch;
        }
        float momentum=float(iteration)/(iteration+4.f);
        for(int i=0;i<count;++i) {
            auto& n=nodes[i];
            auto& prev=nodes[i==0?count-1:i-1];
            float step=std::min({prev.length,n.length,h});
            float grad=simd_dot(n.side,prev.gradient-n.gradient);
            float next=std::clamp(n.look-.047f*step*step*step*grad,-n.limit,n.limit);
            n.look=std::clamp(next+momentum*(next-n.offset),-n.limit,n.limit);
            n.offset=next;
        }
    }
    return nodes;
}
float bend(V2 a,V2 b,V2 c) {
    auto ab=b-a,bc=c-b;
    return 2.f*simd_dot(rightOf(ab),bc)/
        std::sqrt(simd_length_squared(ab)*simd_length_squared(bc)*simd_length_squared(c-a));
}
struct Sample {
    unsigned i,j;
    float fraction;
};
Sample sample(const Track& track,float station) {
    auto count=unsigned(track.stations().size());
    float x=wrapped(station,track.length())/track.spacing();
    auto i=std::min(unsigned(x),count-1);
    return {i,i+1<count?i+1:0,x-i};
}
}
RacingLine::RacingLine(const Track& t):track_(t),path_(t.stations().size()) {
    // Use long chords first so the path can open out a fast, wide
    // bend as well as resolve the successive apexes of a chicane.
    const int count=int(std::round(t.length()/23.2f));
    auto nodes=refine(t,count,{},92);
    nodes=refine(t,2*count,nodes,70);
    nodes=refine(t,4*count,nodes,60);
    auto road=t.stations();
    int size=int(road.size()),knots=int(nodes.size());
    auto lateral=[&](int i){return nodes[(i+knots)%knots].offset;};
    for(int i=0;i<size;++i) {
        float x=float(i*knots)/size;
        int j=int(x);
        float f=x-j;
        // Uniform cubic B-spline. Non-negative weights avoid overshooting
        // the bound where the path touches a kerb.
        float u=1-f;
        path_[i].offset=(u*u*u*lateral(j-1)+(4-6*f*f+3*f*f*f)*lateral(j)
                        +(4-6*u*u+3*u*u*u)*lateral(j+1)+f*f*f*lateral(j+2))/6.f;
    }
    for(int i=0;i<size;++i) {
        auto index=[&](int delta){return (i+size+delta)%size;};
        auto point=[&](int delta){
            auto j=index(delta);
            return road[j].at(path_[j].offset);
        };
        auto& entry=path_[i];
        auto center=point(0);
        entry.distance=simd_distance(road[i].world(entry.offset),
                                     road[index(1)].world(path_[index(1)].offset));
        entry.bend=bend(point(-4),center,point(4));
        float smooth=saturate(1.f-std::abs(entry.bend)*67);
        entry.bend=std::lerp(entry.bend,bend(point(-8),center,point(8)),smooth);
        entry.crest=(road[index(-5)].verticalCurve+road[index(5)].verticalCurve+
                     2*road[i].verticalCurve)*.25f;
    }
}

std::vector<RacingLine::Pace> RacingLine::speeds(Car model,const DriverSkill& skill,Weather weather) const {
    std::vector<Pace> result;
    plan(result,model,skill,weather,{});
    return result;
}
void RacingLine::plan(std::vector<Pace>& result,Car model,const DriverSkill& skill,
                      Weather weather,Capacity capacity) const {
    auto road=track_.stations();
    auto& car=spec(model);
    constexpr float g=9.80665f;
    const float mu=car.grip*Track::grip(Surface::asphalt)*capacity.tire;
    // Reserve longitudinal force for water on the braking line and the
    // additional steering corrections needed on a damp kerb.
    const float wet=wetness(weather);
    const float corner=mu*skill.corner*(1-.135f*wet);
    const float brakes=std::min(mu*.90f,car.brakeForce)*skill.braking*(1-.245f*wet)*capacity.brakes;
    auto gripAt=[&](float speed) {
        return Vehicle::weatherGrip(weather,Surface::asphalt,speed);
    };
    const float drag=.6125f*car.dragArea/car.mass*capacity.drag,down=.6125f*car.downArea/car.mass*capacity.downforce;
    int size=int(path_.size());
    result.resize(size);
    for(bool traffic:{false,true}) {
        auto speed2=[&](int i)->float& {return traffic?result[i].traffic:result[i].free;};
        auto k=[&](int i){return traffic?road[i].curvature:path_[i].bend;};
        auto vertical=[&](int i){return std::min(.00035f,path_[i].crest)+down;};
        auto bank=[&](int i){return std::copysign(1.f,k(i))*road[i].bank;};
        float grip=traffic?corner*.927f:corner;
        // Solve v² |curvature| + g * bank <= mu * (g + k_vertical * v²).
        // Keep a small reserve in tight turns for steering transients.
        for(int i=0;i<size;++i) {
            float tight=saturate((std::abs(k(i))-.010f)*82.f);
            float available=grip*(1-.052f*tight);
            float denom=std::abs(k(i))-available*vertical(i);
            speed2(i)=std::min(square(94.f),g*(available-bank(i))/std::max(.0001f,denom));
            if(weather!=Weather::dry) {
                // Water evacuation depends on speed. A constant wet factor
                // underestimates the lift at a fast crest and overestimates
                // it in a hairpin. Solve at setup, outside the driving loop.
                float low=5,high=std::sqrt(std::max(25.f,speed2(i)));
                for(int step=0;step<12;++step) {
                    float v=.5f*(low+high);
                    float load=std::max(.25f*g,g+v*v*vertical(i));
                    if(v*v*std::abs(k(i))+g*bank(i)<=available*gripAt(v)*load) low=v;
                    else high=v;
                }
                speed2(i)=square(low);
            }
        }
        // Integrate the braking envelope backwards in energy per unit mass.
        // Budget only the tyre force left after cornering. A second pass
        // carries the braking zone for turn one through the start line.
        for(int n=2*size-1;n>=0;--n) {
            int i=n%size,j=(i+1)%size;
            float v2=speed2(j);
            float load=std::clamp(g+v2*vertical(i),.25f*g,1.4f*g);
            float lateral=std::abs(k(i))*v2+bank(i)*g;
            float water=weather==Weather::dry?1.f:gripAt(std::sqrt(v2));
            float fraction=lateral/(load*mu*water*.945f);
            float decel=brakes*water*load*std::sqrt(std::max(.02f,1.f-square(fraction)))+drag*v2;
            float span=traffic?track_.spacing():path_[i].distance;
            float delta=2*(decel*span+g*(road[j].height-road[i].height));
            speed2(i)=std::min(speed2(i),std::max(25.f,v2+delta));
        }
        for(int i=0;i<size;++i) speed2(i)=std::sqrt(speed2(i));
    }
}
RacingLine::Point RacingLine::at(float station) const {
    auto [i,j,w]=sample(track_,station);
    const auto& a=path_[i];
    const auto& b=path_[j];
    return {std::lerp(a.offset,b.offset,w),std::lerp(a.bend,b.bend,w),
            std::lerp(a.distance,b.distance,w),std::lerp(a.crest,b.crest,w)};
}
RacingLine::Pace RacingLine::at(std::span<const Pace> speeds,float station) const {
    auto [i,j,w]=sample(track_,station);
    return {std::lerp(speeds[i].free,speeds[j].free,w),
            std::lerp(speeds[i].traffic,speeds[j].traffic,w)};
}
}
