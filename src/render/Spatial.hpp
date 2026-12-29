#pragma once
#include "Pipelines.hpp"
#include "core/Jobs.hpp"
#include <MetalFX/MetalFX.hpp>
#include <array>
#include <chrono>
#include <cstdio>

namespace autodromo {
#ifdef AUTODROMO_METAL3
using SpatialFilter=MTLFX::SpatialScaler;
using SpatialCompiler=MTL::Device;
#else
using SpatialFilter=MTL4FX::SpatialScaler;
using SpatialCompiler=MTL4::Compiler;
#endif
struct Resolution {
    unsigned inputW{},inputH{},outputW{},outputH{};
    bool operator==(const Resolution&) const = default;
};

// One instance per frames-in-flight ring. The caller uses the spatial MSL
// reconstruction while a new size compiles. No worker touches live attachments.
template<unsigned Count>
class SpatialCache {
    struct Set {
        Resolution size;
        std::array<Owned<SpatialFilter>,Count> scalers;
    };
    Set prepared_;
    std::future<Set> job_;
    static Set prepare(MTL::Device* device,SpatialCompiler* compiler,Resolution size) {
        auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        auto desc=NS::TransferPtr(MTLFX::SpatialScalerDescriptor::alloc()->init());
        desc->setInputWidth(size.inputW); desc->setInputHeight(size.inputH);
        desc->setOutputWidth(size.outputW); desc->setOutputHeight(size.outputH);
        // The tone mapper has already converted the scene to display-referred sRGB.
        // The linear/HDR scaler paths produced non-finite blocks on our M1 Pro.
        desc->setColorTextureFormat(displayFormat);
        desc->setOutputTextureFormat(displayFormat);
        desc->setColorProcessingMode(MTLFX::SpatialScalerColorProcessingModePerceptual);
        Set result{size,{}};
        for(auto& fx:result.scalers) {
#ifdef AUTODROMO_METAL3
            (void)compiler;
            fx=NS::TransferPtr(desc->newSpatialScaler(device));
#else
            fx=NS::TransferPtr(desc->newSpatialScaler(device,compiler));
#endif
            if(!fx) {
                std::fprintf(stderr,"MetalFX no disponible para esta resolución. Se usará escalado MSL.\n");
                return {size,{}};
            }
        }
        return result;
    }
public:
    ~SpatialCache() { if(job_.valid()) job_.wait(); }
    void clear() {
        if(prepared_.size.inputW) prepared_={};
        if(job_.valid() && job_.wait_for(std::chrono::seconds(0))==std::future_status::ready)
            (void)job_.get();
    }
    SpatialFilter* acquire(MTL::Device* device,SpatialCompiler* compiler,Resolution size,
                                   unsigned index,bool offline) {
        if(prepared_.size==size) return prepared_.scalers[index].get();
        if(job_.valid()) {
            if(!offline && job_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
                return nullptr;
            prepared_=job_.get();
            if(prepared_.size==size) return prepared_.scalers[index].get();
        }
        if(offline) {
            prepared_=prepare(device,compiler,size);
            return prepared_.scalers[index].get();
        }
        // At most one size can be building, even during a continuous window resize.
        job_=assetJob([d=NS::RetainPtr(device),c=NS::RetainPtr(compiler),size] {
            return prepare(d.get(),c.get(),size);
        });
        return nullptr;
    }
};
}
