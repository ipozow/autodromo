#pragma once
#include "Device.hpp"
#include <filesystem>
#include <stdexcept>

namespace autodromo {
template<class T> using Owned=NS::SharedPtr<T>;
template<class T> Owned<T> adopt(T* ptr,const char* what,NS::Error* error=nullptr) {
    if(!ptr) throw std::runtime_error(std::string(what)+": "+(error ? error->localizedDescription()->utf8String() : "Metal no devolvió un objeto"));
    return NS::TransferPtr(ptr);
}
inline NS::String* label(const char* s){return NS::String::string(s,NS::UTF8StringEncoding);}
inline constexpr MTL::PixelFormat hdrFormat=MTL::PixelFormatRGBA16Float;
inline constexpr MTL::PixelFormat displayFormat=MTL::PixelFormatBGRA8Unorm;
inline constexpr MTL::PixelFormat depthFormat=MTL::PixelFormatDepth32Float;
inline constexpr MTL::PixelFormat motionFormat=MTL::PixelFormatRG8Snorm;

struct Pipelines {
#ifdef AUTODROMO_METAL3
    using Function=MTL::Function;
    using Specialized=MTL::Function;
    Owned<MTL::Device> compiler;
#else
    using Function=MTL4::LibraryFunctionDescriptor;
    using Specialized=MTL4::SpecializedFunctionDescriptor;
    Owned<MTL4::Compiler> compiler;
#endif
    Owned<MTL::Library> library;
    Owned<MTL::RenderPipelineState> shadow,landShadow,bodyShadow,reflection,landProbe,backdrop,world,sky,resolve,present,hud,studio,cyclorama,studioGlass;
    Owned<MTL::RenderPipelineState> worldMotion,skyMotion,resolveMotion;
    Owned<MTL::RenderPipelineState> roadReflection,venueReflection,dashboard,award,awardShadow;
    Owned<MTL::RenderPipelineState> coupe[2],deck[2],onboard[2],crowd[2];
    Owned<MTL::RenderPipelineState> ghostDepth[2],ghostColor[2],windows[2],masked[2],wire[2],trails[2],pane[2],frit[2];
    Owned<MTL::ComputePipelineState> visibility,gather,mip,reduce,oddRows,convolve,cloudDeck,cloudDepth,expose,highlights,bloomX,bloomY;
    Owned<MTL::DepthStencilState> depthWrite,sceneWrite,sceneRead,frontSurface;
    Pipelines(MTL::Device* device,const std::filesystem::path& path,unsigned samples);
private:
    enum class Surface { world, car, cabin };
    Owned<Function> function(const char* entry);
    Owned<Specialized> specialize(const char* entry,bool motion,bool coverage,Surface surface);
    Owned<MTL::RenderPipelineState> render(const char* vs,const char* fs,MTL::PixelFormat format,
                                          bool blend=false,unsigned samples=1,bool motion=false,bool coverage=false,
                                          Surface surface=Surface::world);
};
}
