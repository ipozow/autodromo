#pragma once
#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <string>
#include <array>
#include <cmath>
#include <stdexcept>

namespace spot {
struct Color {
    double r,g,b,a=1;
    constexpr Color alpha(double value) const {return {r,g,b,a*value};}
};
constexpr Color white{.99,1,1},ice{.78,.89,.93},flame{1,.32,.105},aqua{.27,.953,.996},ink{.010,.034,.064};
constexpr auto heavy="AvenirNext-HeavyItalic",bold="AvenirNext-Bold",book="AvenirNext-DemiBold",
    title="AvenirNextCondensed-HeavyItalic",numeric="HelveticaNeue-CondensedBlack";

struct Art {
    CGContextRef ctx{};
    CGColorSpaceRef space{};
    double w,h;
    static CFStringRef string(const char* s) {
        return CFStringCreateWithCString(kCFAllocatorDefault,s,kCFStringEncodingUTF8);
    }
    Art(void* pixels,unsigned width,unsigned height,bool wide):w(wide?1920:1080),h(wide?1080:1350) {
        space=CGColorSpaceCreateDeviceRGB();
        ctx=CGBitmapContextCreate(pixels,width,height,8,4*width,space,
            CGBitmapInfo(kCGBitmapByteOrder32Little)|CGBitmapInfo(kCGImageAlphaNoneSkipFirst));
        if(!ctx) throw std::runtime_error("No se pudo crear la mesa de títulos");
        CGContextTranslateCTM(ctx,0,height);
        CGContextScaleCTM(ctx,width/w,-double(height)/h);
        CGContextSetShouldAntialias(ctx,true);
        CGContextSetShouldSmoothFonts(ctx,false);
        CGContextSetTextMatrix(ctx,CGAffineTransformIdentity);
        CGContextSetLineJoin(ctx,kCGLineJoinRound);
    }
    Art(const Art&)=delete;
    ~Art() {CGContextRelease(ctx);CGColorSpaceRelease(space);}
    void save(){CGContextSaveGState(ctx);}
    void restore(){CGContextRestoreGState(ctx);}
    void alpha(double a) {CGContextSetAlpha(ctx,std::clamp(a,0.,1.));}
    void offset(double x,double y) {CGContextTranslateCTM(ctx,x,y);}
    void color(Color c) {CGContextSetRGBFillColor(ctx,c.r,c.g,c.b,c.a);}
    void rect(double x,double y,double dx,double dy,Color c) {
        color(c); CGContextFillRect(ctx,CGRectMake(x,y,dx,dy));
    }
    void line(double x0,double y0,double x1,double y1,double wt,Color c) {
        CGContextSetRGBStrokeColor(ctx,c.r,c.g,c.b,c.a);
        CGContextSetLineWidth(ctx,wt);
        CGContextBeginPath(ctx);
        CGContextMoveToPoint(ctx,x0,y0); CGContextAddLineToPoint(ctx,x1,y1);
        CGContextStrokePath(ctx);
    }
    void circle(double x,double y,double r,Color c) {
        color(c);
        CGContextFillEllipseInRect(ctx,CGRectMake(x-r,y-r,2*r,2*r));
    }
    void bar(double x,double y,double width,double height,double shear,Color c) {
        color(c);
        CGContextBeginPath(ctx); CGContextMoveToPoint(ctx,x+shear,y);
        CGContextAddLineToPoint(ctx,x+width+shear,y); CGContextAddLineToPoint(ctx,x+width,y+height);
        CGContextAddLineToPoint(ctx,x,y+height); CGContextClosePath(ctx);CGContextFillPath(ctx);
    }
    void shade(double x0,double y0,double x1,double y1,Color a,Color b) {
        const CGFloat values[]={a.r,a.g,a.b,a.a,b.r,b.g,b.b,b.a};
        auto grad=CGGradientCreateWithColorComponents(space,values,nullptr,2);
        CGContextDrawLinearGradient(ctx,grad,{x0,y0},{x1,y1},kCGGradientDrawsBeforeStartLocation|kCGGradientDrawsAfterEndLocation);
        CGGradientRelease(grad);
    }
    void type(const char* text,const char* face,double x,double y,double size,Color c,
              double align=0,double spacing=0,double slant=0,double fit=0) {
        auto utf=string(text);
        auto name=string(face);
        auto font=CTFontCreateWithName(name,size,nullptr);
        auto kern=CFNumberCreate(kCFAllocatorDefault,kCFNumberDoubleType,&spacing);
        const void* keys[]={kCTFontAttributeName,kCTForegroundColorFromContextAttributeName,kCTKernAttributeName};
        const void* values[]={font,kCFBooleanTrue,kern};
        auto attributes=CFDictionaryCreate(kCFAllocatorDefault,keys,values,3,
            &kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
        auto run=CFAttributedStringCreate(kCFAllocatorDefault,utf,attributes);
        auto line=CTLineCreateWithAttributedString(run);
        save();
        auto box=CTLineGetBoundsWithOptions(line,kCTLineBoundsUseGlyphPathBounds);
        double scaleX=fit>0?fit/box.size.width:1.;
        offset(x-slant*box.size.height*.5,y);
        CGContextConcatCTM(ctx,CGAffineTransformMake(scaleX,0,slant,-1,0,0));
        color(c);
        CGContextSetTextPosition(ctx,-box.origin.x-box.size.width*align,0);
        CTLineDraw(line,ctx);
        restore();
        CFRelease(line);CFRelease(run);CFRelease(attributes);CFRelease(kern);CFRelease(font);
        CFRelease(name);CFRelease(utf);
    }
    void mark(double x,double y,double d,double u=1) {
        for(int k=0;k<3;++k) {
            double progress=std::clamp(1.65*u-k*.25,0.,1.);
            bar(x+.30*d*k+.35*d*(1-progress),y,d*.207,d*progress,.35*d*progress,flame);
        }
    }
};
} // namespace spot
