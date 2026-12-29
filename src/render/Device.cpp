#define NS_PRIVATE_IMPLEMENTATION
#define CA_PRIVATE_IMPLEMENTATION
#define MTL_PRIVATE_IMPLEMENTATION
#define MTLFX_PRIVATE_IMPLEMENTATION
#include <Foundation/Foundation.hpp>
#include <QuartzCore/QuartzCore.hpp>
#include <Metal/Metal.hpp>
#include <MetalFX/MetalFX.hpp>
#include "Device.hpp"
#include <cstdio>
#include <stdexcept>

namespace autodromo {
Capabilities queryDevice(MTL::Device* d) {
    if (!d) throw std::runtime_error("Metal no encontró una GPU. Revise el acceso a la sesión gráfica de macOS.");
    Capabilities c;
    c.name = d->name()->utf8String();
    for (auto family : {MTL::GPUFamilyApple10, MTL::GPUFamilyApple9,
                        MTL::GPUFamilyApple8, MTL::GPUFamilyApple7}) {
        if (d->supportsFamily(family)) {
            c.appleFamily = int(family) - int(MTL::GPUFamilyApple7) + 7;
            break;
        }
    }
    c.unified = d->hasUnifiedMemory();
#ifndef AUTODROMO_METAL3
    c.metal4 = d->supportsFamily(MTL::GPUFamilyMetal4);
#endif
    c.rayAPI = d->supportsRaytracing();
    c.rayRenderAPI = d->supportsRaytracingFromRender();
#ifdef AUTODROMO_METAL3
    c.spatial=MTLFX::SpatialScalerDescriptor::supportsDevice(d);
#else
    c.spatial = MTLFX::SpatialScalerDescriptor::supportsMetal4FX(d);
    c.temporal = MTLFX::TemporalScalerDescriptor::supportsMetal4FX(d);
    c.denoise = MTLFX::TemporalDenoisedScalerDescriptor::supportsMetal4FX(d);
    c.interpolate = MTLFX::FrameInterpolatorDescriptor::supportsMetal4FX(d);
#endif
    return c;
}
void Capabilities::print() const {
    std::printf("GPU %s | Apple%d%s | unified=%d Metal4=%d RT-api=%d RT-render-api=%d\n"
                "Scaler support | spatial=%d temporal=%d denoised=%d interpolation=%d\n",
                name.c_str(), appleFamily, appleFamily == 10 ? "+" : "", unified, metal4, rayAPI,
                rayRenderAPI, spatial, temporal, denoise, interpolate);
}
}
