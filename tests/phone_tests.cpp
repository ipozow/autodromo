#include "iphone/Wheel.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>
using namespace autodromo::phone;
#define REQUIRE(x) do { if(!(x)) {std::fprintf(stderr,"Line %d failed: %s\n",__LINE__,#x);return 1;} } while(false)
int main() {
    for(double sign:{-1.,1.}) {
        Wheel wheel;
        REQUIRE(!wheel.update(.1,.1,1,1));
        REQUIRE(!wheel.update(0,-1,1,1));
        REQUIRE(wheel.update(.9*sign,0,2,2.01));
        REQUIRE(wheel.value()==0);
        REQUIRE(wheel.update(.9*sign,.01*sign,3,3.01) && wheel.value()==0);
        REQUIRE(wheel.update(.7*sign,.35*sign,4,4.01));
        float right=wheel.value();
        REQUIRE(right>.90f && right<.92f);
        REQUIRE(wheel.update(.7*sign,-.35*sign,5,5.01));
        REQUIRE(std::abs(wheel.value()+right)<.0001);
        REQUIRE(wheel.update(.2*sign,.8*sign,6,6.01) && wheel.value()==1);
        REQUIRE(!wheel.update(1,0,5.99,6));
        REQUIRE(!wheel.update(1,0,6,6.4));
        REQUIRE(!wheel.update(std::numeric_limits<double>::quiet_NaN(),0,7,7));
        REQUIRE(wheel.update(-.9*sign,0,8,8.01) && wheel.value()==0);
        REQUIRE(wheel.update(-.7*sign,-.35*sign,8.5,8.51) && std::abs(wheel.value()-right)<.0001f);
        wheel.reset();
        REQUIRE(wheel.update(.8*sign,.2*sign,9,9) && wheel.value()==0);

        // Sweep both directions from a non-level calibration. Changing the
        // screen pitch must not change the steering angle.
        auto tilt=[&](double degrees,double projection) {
            double angle=std::atan2(.2,.8)+degrees*std::numbers::pi/180;
            return wheel.update(sign*projection*std::cos(angle),sign*projection*std::sin(angle),10,10);
        };
        float previous=0;
        for(int i=0;i<=160;++i) {
            double degrees=i*.25;
            REQUIRE(tilt(degrees,.85));
            float value=wheel.value();
            REQUIRE(value>=previous && value<=1 && value-previous<.012f);
            if(degrees<=1.25) REQUIRE(value<1e-6f);
            if(degrees==5) REQUIRE(value>.09f && value<.11f);
            if(degrees==15) REQUIRE(value>.46f && value<.49f);
            if(degrees>=30) REQUIRE(value==1);
            REQUIRE(tilt(-degrees,.5));
            REQUIRE(std::abs(wheel.value()+value)<1e-6f);
            previous=value;
        }
        REQUIRE(tilt(0,.7) && wheel.value()==0);
    }
    for(auto s:{Screen{844,390,47,0,47,21},Screen{667,375},Screen{812,375,50,0,50,21},
                Screen{932,430,59,0,59,21},Screen{568,320}}) {
        for(auto page:{Page::drive,Page::pause,Page::times,Page::replay,Page::broadcast})
        for(auto settings:{DrivingLayout{},DrivingLayout{true,false,true},
                           DrivingLayout{true,true,true},DrivingLayout{true,true,true,true}}) {
            Layout layout(s,page,settings);
            REQUIRE(layout.count>0 && layout.count<=layout.items.size());
            for(unsigned i=0;i<layout.count;++i) {
                auto [k,b]=layout.items[i];
                REQUIRE(b.x>=s.left && b.y>=s.top && b.w>=44 && b.h>=40);
                REQUIRE(b.x+b.w<=s.width-s.right+.01f && b.y+b.h<=s.height-s.bottom+.01f);
                REQUIRE(layout.hit(b.x+b.w/2,b.y+b.h/2)==k);
                for(unsigned j=0;j<i;++j) {
                    auto a=layout.items[j].box;
                    REQUIRE(a.x+a.w<=b.x+.01f || b.x+b.w<=a.x+.01f ||
                            a.y+a.h<=b.y+.01f || b.y+b.h<=a.y+.01f);
                }
            }
        }
        using enum Action;
        Contacts touches;
        Layout l(s,Page::drive);
        auto t=l.box(throttle),b=l.box(brake),a=l.box(steer);
        REQUIRE(touches.begin(1,l,t.x+2,t.y+1)==throttle);
        REQUIRE(touches.value(throttle)==1);
        REQUIRE(touches.begin(2,l,b.x+1,b.y+b.h*.6f)==brake);
        REQUIRE(touches.value(brake)>.45f && touches.value(brake)<.55f);
        REQUIRE(touches.begin(3,l,t.x+2,t.y+1)==none);
        touches.move(2,t.x,t.y);
        REQUIRE(touches.value(brake)==1);
        REQUIRE(touches.end(1)==throttle && touches.value(throttle)==0);
        REQUIRE(touches.begin(4,l,a.x,a.y+1)==steer && touches.value(steer)==-1);
        touches.move(4,a.x+a.w+10,a.y);
        REQUIRE(touches.value(steer)==1);
        touches.clear();
        REQUIRE(!touches.held(brake) && !touches.held(steer) && touches.end(4)==none);

        Layout manual(s,Page::drive,{true,true,true});
        auto tap=[&](unsigned id,Action k,float fraction=.5f) {
            auto box=manual.box(k);
            return touches.begin(id,manual,box.x+box.w*.5f,box.y+box.h*fraction)==k;
        };
        REQUIRE(tap(1,clutch,.12f) && tap(2,brake) && tap(3,downshift) && tap(4,steer));
        REQUIRE(touches.end(1)==clutch && touches.end(3)==downshift);
        auto state=touches.poll();
        REQUIRE(state.shift==-1 && state.clutch==1 && !state.pit);
        state=touches.poll();
        REQUIRE(!state.shift && !state.clutch && !state.pit);
        REQUIRE(tap(5,pit) && touches.end(5)==pit);
        REQUIRE(touches.poll().pit && !touches.poll().pit);
        REQUIRE(tap(6,upshift));
        REQUIRE(touches.poll().shift==1 && touches.poll().shift==1);
        REQUIRE(touches.end(6)==upshift && !touches.poll().shift);
        REQUIRE(tap(5,downshift));
        touches.clear();
        REQUIRE(!touches.poll().shift);
    }
    REQUIRE(renderScale(2,true)==renderScale(0,false) && renderScale(1,false)==.67f);
    std::puts("Both landscape orientations, stale motion, safe areas, multitouch and thermal cap passed");
}
