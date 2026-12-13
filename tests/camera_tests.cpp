#include "Check.hpp"
#include "render/View.hpp"
#include "render/CornerPlan.hpp"
#include <cstdio>
using namespace autodromo;
void checkPlan(const Track& track) {
    for(auto turn:track.turns()) {
        TurnTrace trace;
        trace.start=turn.apex-65.f;
        trace.length=120;
        trace.apex=turn.apex;
        for(unsigned i=0;i<trace.count;++i) {
            trace.lap[i].lateral=-1;
            trace.reference[i].lateral=i==22?11.f:1.f;
        }
        CornerPlan shape(track,trace,true);
        auto scale=shape.unitsPerMetre;
        CHECK(scale>.5f && scale<8.f);
        for(unsigned i=0;i<trace.count;++i) {
            auto& p=shape.samples[i];
            auto u=float(i)/(trace.count-1);
            for(V2 xy:{p.left,p.right,p.own,p.reference}) {
                CHECK(xy.x>=-.01f && xy.x<=shape.width+.01f);
                CHECK(xy.y>=-.01f && xy.y<=shape.height+.01f);
            }
            auto st=track.at(trace.start+u*trace.length);
            CHECK(std::abs(simd_distance(p.left,p.right)/scale-2*st.width)<.001f);
            CHECK(std::abs(simd_distance(p.own,p.reference)/scale-(i==22?12.f:2.f))<.001f);
            CHECK(simd_dot(p.right-p.left,p.reference-p.own)>0);
            CHECK(simd_distance(shape.at(u,&CornerPlan::Point::own),p.own)<.001f);
        }
        auto mid=[](const auto& p){return (p.left+p.right)*.5f;};
        auto baseline=mid(shape.samples.back())-mid(shape.samples.front());
        CHECK(baseline.x>1 && std::abs(baseline.y)<.005f);
    }
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    Atmosphere sun{.sun=unit(V3{1,1,0})};
    unsigned tests=0;
    for(auto id:{Circuit::panorama,Circuit::bahia}) {
        Track track(id,argv[1]);
        checkPlan(track);
        Request req;
        req.width=1920;req.height=1080;
        Vehicle vehicle(track);
        float minimum=1000;
        for(float d=0;d<track.length();d+=17) {
            auto road=track.at(d);
            float heading=std::atan2(road.forward.x,-road.forward.y);
            for(float side:{-1.f,1.f}) {
                vehicle.reset(d,(road.boundary(side)-1.26f)*side);
                req.pose=vehicle.state();
                for(int i=0;i<16;++i) {
                    req.pose.heading=heading+i*tau/16.f;
                    req.pose.yawRate=side*1.31f;
                    for(auto lens:{Camera::chase,Camera::quarter,Camera::front}) {
                        req.camera=lens;
                        auto frame=makeFrame(req,sun,V3{0,0,0},1920,1080,track,vehicle.contact().segment);
                        auto eye=xyz(frame.eyeTime);
                        auto hit=track.project(horizontal(eye),vehicle.contact().segment);
                        minimum=std::min(minimum,hit.road.boundary(hit.offset)-std::abs(hit.offset));
                        CHECK(eye.y>hit.height()+1.12f);
                        V4 center=frame.vp*(frame.vehicle+V4{0,.6f,0,0});
                        CHECK(center.w>1 && std::abs(center.x)<center.w && std::abs(center.y)<center.w);
                        ++tests;
                    }
                }
            }
        }
        std::printf("%s | minimum lateral clearance %.3f m\n",track.name(),minimum);
        CHECK(minimum>.44f);
    }
    std::printf("%u camera poses\n",tests);
}
