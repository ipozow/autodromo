#include "Check.hpp"
#include "render/DriverRig.hpp"
using namespace autodromo;
int main() {
    float maxTravel=0;
    for(int i=-4700;i<=4700;++i) {
        float steer=i*.001f;
        auto left=pilot::solve(steer,-1),right=pilot::solve(steer,1);
        CHECK(left.release*right.release<.0001f);
        CHECK(simd_distance(left.wrist,right.wrist)>.138f);
        for(float side:{-1.f,1.f}) {
            auto& pose=side<0?left:right;
            auto root=pilot::shoulder(side);
            auto wrist=xyz(pose.hand*vec4(pilot::cuff(side),1));
            CHECK(simd_distance(wrist,pose.wrist)<.00001f);
            CHECK(simd_distance(xyz(pose.fore*V4{0,0,pilot::foreLength,1}),wrist)<.0001f);
            CHECK(simd_distance(xyz(pose.upper*V4{0,0,pilot::upperLength,1}),pose.elbow)<.0001f);
            CHECK(std::abs(simd_distance(pose.elbow,wrist)-pilot::foreLength)<.002f);
            CHECK(std::abs(simd_distance(pose.elbow,root)-pilot::upperLength)<.002f);
            CHECK(pose.elbow.x>-.723f && pose.elbow.x<.03f && pose.elbow.y>.386f);
            CHECK(std::abs(simd_determinant(pose.hand)-1)<.0001f);
            CHECK(std::abs(simd_determinant(pose.fore)-1)<.01f);
            CHECK(std::abs(simd_determinant(pose.upper)-1)<.01f);
            maxTravel=std::max(maxTravel,simd_distance(wrist,pilot::solve(steer+.001f,side).wrist));
        }
    }
    std::printf("Max wrist travel per mrad %.3f mm\n",1000*maxTravel);
    CHECK(maxTravel<.001f);
}
