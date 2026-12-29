#pragma once
#include "Pipelines.hpp"
#include "Irradiance.h"
#include "Bindings.hpp"
#include <vector>

namespace autodromo {
// Non-overlapping views share their parent's allocation and residency.
// Keep the views alive until Metal finishes the last dispatch using them.
inline Owned<MTL::Texture> mipView(MTL::Texture* map,unsigned first,unsigned count) {
    const unsigned faces=map->textureType()==MTL::TextureTypeCube?6:1;
    return adopt(map->newTextureView(map->pixelFormat(),map->textureType(),
                 NS::Range::Make(first,count),NS::Range::Make(0,faces)),"Mip levels");
}

// The material pass runs once during circuit loading. The pyramids all
// halve in width exactly, while a rectangular atlas can have an odd height.
class MaterialLevels {
    std::vector<Owned<MTL::Texture>> levels_;
public:
    void encode(api::ComputeCommandEncoder* enc,Bindings* table,
                const Pipelines& pipes,MTL::Texture* map) {
        for(unsigned i=0;i<map->mipmapLevelCount();++i) {
            levels_.push_back(mipView(map,i,1));
            if(!i) continue;
            auto* dst=levels_.back().get();
            auto* src=levels_[levels_.size()-2].get();
            if(src->width()!=2*dst->width() || src->height()<2)
                throw std::runtime_error("Tamaño de textura incompatible con el filtro de materiales");
            table->setTexture(gpuTexture(src),0);
            table->setTexture(gpuTexture(dst),1);
            enc->setComputePipelineState((src->height()%2?pipes.oddRows:pipes.reduce).get());
            applyBindings(enc,table);
            if(i>1) dispatchBarrier(enc);
            enc->dispatchThreads(MTL::Size(dst->width(),dst->height(),1),MTL::Size(16,16,1));
        }
    }
};

// A single dispatch covers every roughness level of a reflection. Allocate
// the two views with the cube and reuse them for the lifetime of its slot.
class CubeLevels {
    Owned<MTL::Texture> source_,destination_;
public:
    void bind(MTL::Texture* map) {
        if(map->textureType()!=MTL::TextureTypeCube || map->width()!=ProbeExtent ||
           map->mipmapLevelCount()!=ProbeLevels)
            throw std::runtime_error("Dimensiones incorrectas en la sonda de reflejos");
        source_=mipView(map,0,1);
        destination_=mipView(map,1,ProbeLevels-1);
    }
    void encode(api::ComputeCommandEncoder* enc,Bindings* table,const Pipelines& pipes) const {
        static_assert(ProbeExtent==256 && ProbeLevels==6);
        queueBarrier(enc,MTL::StageFragment,MTL::StageDispatch);
        table->setTexture(gpuTexture(source_.get()),0);
        table->setTexture(gpuTexture(destination_.get()),1);
        enc->setComputePipelineState(pipes.mip.get());
        applyBindings(enc,table);
        enc->dispatchThreadgroups(MTL::Size(ProbeExtent/32,ProbeExtent/32,6),MTL::Size(256,1,1));
    }
};
}
