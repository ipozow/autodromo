// Original app mark, drawn at every pixel density. All coordinates are local to this artwork.
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <array>
#include <filesystem>
#include <string>
#include <cstdio>

namespace {
using Color=std::array<CGFloat,4>;
void gradient(CGContextRef c,CGColorSpaceRef space,CGPoint a,CGPoint b,Color top,Color bottom) {
    const CGFloat colors[]={top[0],top[1],top[2],top[3],bottom[0],bottom[1],bottom[2],bottom[3]};
    auto g=CGGradientCreateWithColorComponents(space,colors,nullptr,2);
    CGContextDrawLinearGradient(c,g,a,b,kCGGradientDrawsBeforeStartLocation|kCGGradientDrawsAfterEndLocation);
    CGGradientRelease(g);
}
void slat(CGContextRef c,CGFloat x,CGFloat y,CGFloat w,CGFloat h) {
    CGContextMoveToPoint(c,x,y);
    CGContextAddLineToPoint(c,x+w,y);
    CGContextAddLineToPoint(c,x+w+h*.44,y+h);
    CGContextAddLineToPoint(c,x+h*.44,y+h);
    CGContextClosePath(c);
}
bool image(unsigned pixels,const std::filesystem::path& file,bool phone=false) {
    auto space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    auto c=CGBitmapContextCreate(nullptr,pixels,pixels,8,pixels*4,space,phone?kCGImageAlphaNoneSkipLast:kCGImageAlphaPremultipliedLast);
    if(!c) { CGColorSpaceRelease(space); return false; }
    CGContextScaleCTM(c,pixels/1024.,pixels/1024.);
    if(phone) {
        CGContextSetRGBFillColor(c,.025,.045,.065,1);
        CGContextFillRect(c,CGRectMake(0,0,1024,1024));
        CGContextScaleCTM(c,1024./840.,1024./840.);
        CGContextTranslateCTM(c,-92,-92);
    }
    auto outline=CGPathCreateWithRoundedRect(CGRectMake(92,92,840,840),194,194,nullptr);
    CGContextSaveGState(c);
    CGContextSetShadow(c,{0,-13},15);
    CGContextSetRGBFillColor(c,.04,.055,.065,1);
    CGContextAddPath(c,outline);
    CGContextFillPath(c);
    CGContextRestoreGState(c);
    CGContextAddPath(c,outline);
    CGContextClip(c);
    gradient(c,space,{220,955},{677,118},{.21,.26,.31,1},{.016,.034,.048,1});
    if(pixels>=64) {
        for(int j=0;j<12;++j) for(int k=-5;k<13;++k) {
            if((j+k)%2==0) continue;
            CGFloat y=j*80;
            CGContextSetRGBFillColor(c,.83,.9,1,.025+.036*(j/12.));
            slat(c,80*k+.44*y,y,80,80);
            CGContextFillPath(c);
        }
    }
    CGContextAddPath(c,outline);
    CGContextSetRGBStrokeColor(c,.91,.95,1,.36);
    CGContextSetLineWidth(c,9);
    CGContextStrokePath(c);
    CGPathRelease(outline);
    for(int i=0;i<3;++i) {
        CGFloat x=176+172*i;
        CGContextSaveGState(c);
        CGContextSetShadow(c,{0,-16},18);
        CGContextSetRGBFillColor(c,.57,.075,.016,1);
        slat(c,x,286,122,432);
        CGContextFillPath(c);
        CGContextRestoreGState(c);
        CGContextSaveGState(c);
        slat(c,x,302,122,432);
        CGContextClip(c);
        gradient(c,space,{x+240,732},{x,299},{1,.60-.084*i,.138,1},{.976,.104,.022,1});
        CGContextSetRGBFillColor(c,1,.9,.65,.63);
        CGContextFillRect(c,CGRectMake(x,727,370,10));
        CGContextSetRGBFillColor(c,1,.96,.81,.18);
        slat(c,x,302,9,432);
        CGContextFillPath(c);
        CGContextRestoreGState(c);
    }
    auto bitmap=CGBitmapContextCreateImage(c);
    CGContextRelease(c);
    CGColorSpaceRelease(space);
    auto url=CFURLCreateFromFileSystemRepresentation(nullptr,reinterpret_cast<const UInt8*>(file.c_str()),file.native().size(),false);
    auto output=url?CGImageDestinationCreateWithURL(url,CFSTR("public.png"),1,nullptr):nullptr;
    if(url) CFRelease(url);
    if(bitmap && output) CGImageDestinationAddImage(output,bitmap,nullptr);
    bool ok=bitmap && output && CGImageDestinationFinalize(output);
    if(bitmap) CGImageRelease(bitmap);
    if(output) CFRelease(output);
    return ok;
}
}
int main(int argc,char** argv) {
    if(argc==3 && std::string(argv[1])=="--iphone") return image(1024,argv[2],true)?0:2;
    if(argc!=2) return 1;
    std::filesystem::path folder{argv[1]};
    std::filesystem::create_directories(folder);
    for(unsigned size:{16,32,128,256,512}) for(unsigned scale:{1,2}) {
        auto base=std::to_string(size);
        auto filename="icon_"+base+"x"+base+(scale==1?".png":"@2x.png");
        if(!image(size*scale,folder/filename)) {
            std::fprintf(stderr,"Fallo al generar %s\n",filename.c_str());
            return 2;
        }
    }
}
