#pragma once
#include "Check.hpp"
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <cmath>
#include <vector>
#include <algorithm>
#include <cstring>

namespace frame_checks {
// Analyse the exported pixels, including the final compositing and PNG colour path.
// Checks use regions and ranges to accommodate rounding differences between GPUs.
struct Pixel { std::uint8_t r,g,b,a; };
struct Image {
    unsigned width,height;
    std::vector<Pixel> pixels;
    Image(const char* name,unsigned w,unsigned h) : width(w),height(h),pixels(w*h) {
        auto url=CFURLCreateFromFileSystemRepresentation(nullptr,reinterpret_cast<const UInt8*>(name),std::strlen(name),false);
        CHECK(url);
        auto source=CGImageSourceCreateWithURL(url,nullptr);
        CFRelease(url);
        CHECK(source);
        auto image=CGImageSourceCreateImageAtIndex(source,0,nullptr);
        CFRelease(source);
        CHECK(image && CGImageGetWidth(image)==width && CGImageGetHeight(image)==height);
        auto space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        auto context=CGBitmapContextCreate(pixels.data(),width,height,8,width*4,space,kCGImageAlphaPremultipliedLast);
        CGColorSpaceRelease(space);
        CHECK(context);
        CGContextDrawImage(context,CGRectMake(0,0,width,height),image);
        CGContextRelease(context);
        CGImageRelease(image);
        // Our daylight scenes have no solid black tiles. A whole-image mean
        // missed a missing 32x32 region when the scaler raced the MSAA resolve.
        constexpr unsigned side=12;
        std::vector<unsigned> darkRun(width);
        double sum=0,sum2=0;
        for(unsigned i=0;i<pixels.size();++i) {
            const auto& p=pixels[i];
            const unsigned x=i%width;
            darkRun[x]=(p.r|p.g|p.b)==0?darkRun[x]+1:0;
            if(darkRun[x]>=side && x+1>=side &&
               std::all_of(darkRun.begin()+x+1-side,darkRun.begin()+x+1,[](unsigned run){return run>=side;})) {
                std::fprintf(stderr,"%s: black %ux%u at (%u,%u)\n",name,side,side,x+1-side,i/width+1-side);
                CHECK(false);
            }
            double light=(p.r*.2126+p.g*.7152+p.b*.0722);
            sum+=light;
            sum2+=light*light;
        }
        double mean=sum/pixels.size();
        double contrast=std::sqrt(sum2/pixels.size()-mean*mean);
        std::printf("%s mean %.2f, contrast %.2f\n",name,mean,contrast);
        CHECK(mean>12 && mean<235 && contrast>16);
    }
    double difference(const Image& b) const {
        CHECK(width==b.width && height==b.height);
        double sum=0;
        for(unsigned i=0;i<pixels.size();++i) {
            auto p=pixels[i],q=b.pixels[i];
            sum+=std::abs(p.r-q.r)+std::abs(p.g-q.g)+std::abs(p.b-q.b);
        }
        return sum/(pixels.size()*3.);
    }
    std::vector<bool> emblem() const {
        std::vector<bool> mask;
        for(unsigned y=47;y<91;++y) for(unsigned x=46;x<106;++x) {
            auto c=pixels[width*y+x];
            mask.push_back(c.r>246 && c.g>=86 && c.g<=96 && c.b>=26 && c.b<=35);
        }
        return mask;
    }
};
inline void verify() {
    Image chase("chase.png",1440,900);
    Image reduced("scaled.png",1440,900);
    Image cabin("cabin.png",1440,900);
    Image quarter("quarter.png",1440,900);
    Image nose("nose.png",1176,728);
    Image pause("pause.png",1176,728);
    auto mark=chase.emblem();
    CHECK(std::count(mark.begin(),mark.end(),true)>330);
    CHECK(mark==reduced.emblem());
    CHECK(chase.difference(reduced)<25);
    CHECK(chase.difference(cabin)>25);
    CHECK(chase.difference(quarter)>18);
    CHECK(nose.difference(pause)>16);
    Image moving("motion.png",1440,900);
    Image still("fast.png",1440,900);
    CHECK(still.emblem()==moving.emblem());
    auto motionChange=still.difference(moving);
    std::printf("Motion mean absolute change %.3f/255\n",motionChange);
    CHECK(motionChange>.25 && motionChange<17);
    unsigned vermilion=0;
    for(unsigned y=460;y<755;++y) for(unsigned x=510;x<930;++x) {
        auto p=chase.pixels[chase.width*y+x];
        if(p.r>110 && p.r>p.g*1.6 && p.r>p.b*1.6) ++vermilion;
    }
    CHECK(vermilion>13000);
}
}
