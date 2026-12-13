#include "Capture.hpp"
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <vector>
#include <stdexcept>

namespace autodromo {
void writePNG(MTL::Texture* source,const std::filesystem::path& path) {
    if(!source || source->storageMode()!=MTL::StorageModeShared || source->pixelFormat()!=MTL::PixelFormatBGRA8Unorm)
        throw std::runtime_error("Se requiere una imagen BGRA8 fuera de pantalla");
    auto width=source->width(),height=source->height();
    std::vector<unsigned char> bgra(width*height*4);
    source->getBytes(bgra.data(),width*4,MTL::Region::Make2D(0,0,width,height),0);
    auto space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    auto provider=CGDataProviderCreateWithData(nullptr,bgra.data(),bgra.size(),nullptr);
    CGBitmapInfo info=static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Little)|static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst);
    auto image=CGImageCreate(width,height,8,32,width*4,space,info,provider,nullptr,false,kCGRenderingIntentDefault);
    CGColorSpaceRelease(space);
    CGDataProviderRelease(provider);
    auto url=CFURLCreateFromFileSystemRepresentation(nullptr,reinterpret_cast<const UInt8*>(path.c_str()),path.native().size(),false);
    auto destination=url?CGImageDestinationCreateWithURL(url,CFSTR("public.png"),1,nullptr):nullptr;
    if(url) CFRelease(url);
    if(image && destination) CGImageDestinationAddImage(destination,image,nullptr);
    bool ok=image && destination && CGImageDestinationFinalize(destination);
    if(destination) CFRelease(destination);
    if(image) CGImageRelease(image);
    if(!ok) throw std::runtime_error("No se pudo guardar "+path.string());
}
}
