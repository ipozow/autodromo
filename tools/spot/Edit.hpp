#pragma once
#include "Take.hpp"

namespace spot {
// Each cut starts on a 120 bpm downbeat or subdivision. Time is always the
// simulation clock in seconds, except in the aligned replay (clip cursor).
inline constexpr int hook=0, wheel=75, grid=105, mountain=165, pass=225, cockpit=300,
           live=360, sync=435, line=495, apex=555, sprint=660, high=690,
           logo=720, end=810;
constexpr std::array cuts{hook,wheel,grid,mountain,pass,cockpit,live,sync,line,apex,sprint,high,logo,end};
constexpr double duration=end/double(fps);

inline float ease(float x) {x=saturate(x);return x*x*(3-2*x);}
inline Take cutAt(float n,bool wide) {
    auto progress=[&](int a,int b){return saturate((n-a)/(b-a));};
    auto gate=[&](Take s,float zoom,float y=.5f,float x=.5f) {
        s.zoom=zoom; s.x=x; s.y=y;
        return s;
    };
    constexpr Camera follow=Camera::trackside;
    constexpr Light gold=Light::sunset;
    auto cursor=.60+(n-sync)/fps;
    if(n<wheel) {
        float u=progress(hook,wheel);
        float theta=std::lerp(.77f,1.63f,u);
        Eye eye{6.54f*std::cos(theta),4.72f*std::sin(theta),1.82f+2.84f*u};
        return gate({3,4.4+n/(fps*2),follow,Light::day,false,eye},
                    wide?1.f:1.195f,wide?.50f:.622f,wide?.669f:.450f+.093f*ease(u*1.5f));
    }
    if(n<grid) {
        float t=progress(wheel,grid);
        return gate({1,97.35+(n-wheel)/60.,follow,gold,false,
                    {2.7f-t*1.28f,-2.0f,.42f+.17f*t}},wide?1.68f:1.89f,.52f,.57f);
    }
    if(n<mountain) {
        float t=progress(grid,mountain);
        return gate({0,2.22+(n-grid)/30.,follow,gold,false,{-4.7f-1.83f*t,3.f-2.48f*t,.78f+.82f*t}},
                    wide?1.39f:1.50f,wide?.59f:.614f,wide?.588f:.58f);
    }
    if(n<pass) return gate({1,27.34+(n-mountain)/30.,Camera::cabin,gold},wide?1.08f:1.16f,.50f,wide?.5f:.47f);
    if(n<cockpit) return gate({2,1.90+(n-pass)/30.,Camera::chase},wide?1.1f:1.35f,wide?.52f:.56f);
    if(n<live) return gate({2,103.12+(n-cockpit)/30.,Camera::cabin},wide?1.08f:1.16f,.51f,wide?.5f:.472f);
    if(n<sync) return {2,108.40+(n-live)/30.,Camera::chase,Light::day,true};
    if(n<line) return gate({3,cursor,follow},wide?1.6f:1.83f,.49f);
    if(n<apex) {
        float t=progress(line,apex);
        return gate({3,cursor,follow,Light::day,false,{2.4f-t*2.2f,4.52f,5.15f+1.52f*t}},
                    wide?1.088f:1.26f,.46f,.492f);
    }
    if(n<sprint) {
        float t=progress(apex,sprint);
        if(n>615) cursor-=(n-615)/60.;
        return gate({3,cursor,follow,Light::day,false,{-4.76f-2.2f*t,-3.88f+t*.42f,2.50f+.56f*t}},
                    wide?1.18f:1.26f,wide?.457f:.478f,.478f);
    }
    if(n<high) {
        float t=progress(sprint,high);
        return gate({1,147.80+(n-sprint)/30.,follow,gold,false,{-3.15f-t*.68f,-2.5f,.5f}},
                    wide?1.58f:1.43f,.51f);
    }
    if(n<logo) return gate({1,153.48+(n-high)/30.,Camera::cabin,gold},wide?1.14f:1.18f,.5f,wide?.5f:.453f);
    float t=progress(logo,end);
    return gate({1,97.23+(n-logo)/60.,follow,gold,false,
                {3.85f+1.39f*t,-3.8f+1.96f*t,.82f+.32f*t}},
                wide?1.25f:1.52f,wide?.599f:.596f,.537f);
}
} // namespace spot
