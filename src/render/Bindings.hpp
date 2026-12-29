#pragma once
#include <Metal/Metal.hpp>
#include <array>

namespace autodromo {
// The shader layout is identical on both APIs. A slice identifies an offset
// into a mesh or the per-camera uniform arena. No lookup by GPU address.
#ifdef AUTODROMO_METAL3
namespace api=MTL;
struct BufferSlice { MTL::Buffer* buffer; NS::UInteger offset; };
inline BufferSlice gpuSlice(MTL::Buffer* buffer,NS::UInteger offset=0) {return {buffer,offset};}
inline MTL::Texture* gpuTexture(MTL::Texture* texture) {return texture;}

// Metal 3 tracks hazards between encoders. A compute encoder is serial,
// with an explicit texture barrier between dependent mip/bloom levels.
inline void queueBarrier(MTL::CommandEncoder*,MTL::Stages,MTL::Stages) {}
inline void dispatchBarrier(MTL::ComputeCommandEncoder* encoder) {
    encoder->memoryBarrier(MTL::BarrierScopeTextures);
}
inline constexpr auto fragmentStage=MTL::RenderStageFragment;

class Bindings {
    std::array<MTL::Buffer*,6> buffers_{};
    std::array<NS::UInteger,6> offsets_{};
    std::array<MTL::Texture*,28> textures_{};
    MTL::RenderCommandEncoder* last_{};
    bool dirty_{true};
public:
    void setAddress(BufferSlice address,unsigned index) {
        buffers_[index]=address.buffer;
        offsets_[index]=address.offset;
    }
    void setTexture(MTL::Texture* texture,unsigned index) {
        textures_[index]=texture;
        dirty_=true;
    }
    void encode(MTL::ComputeCommandEncoder* encoder) {
        encoder->setBuffers(buffers_.data(),offsets_.data(),NS::Range::Make(0,buffers_.size()));
        encoder->setTextures(textures_.data(),NS::Range::Make(0,4));
    }
    void encode(MTL::RenderCommandEncoder* encoder) {
        encoder->setVertexBuffers(buffers_.data(),offsets_.data(),NS::Range::Make(0,4));
        encoder->setFragmentBuffers(buffers_.data()+1,offsets_.data()+1,NS::Range::Make(1,2));
        encoder->setFragmentBuffer(buffers_[4],offsets_[4],4);
        if(last_!=encoder || dirty_) {
            encoder->setFragmentTextures(textures_.data(),NS::Range::Make(0,textures_.size()));
            last_=encoder;
            dirty_=false;
        }
    }
};
inline void applyBindings(auto* enc,Bindings* table) {table->encode(enc);}
#else
namespace api=MTL4;
using Bindings=MTL4::ArgumentTable;
inline auto gpuSlice(MTL::Buffer* buffer,NS::UInteger offset=0) {return buffer->gpuAddress()+offset;}
inline auto gpuTexture(MTL::Texture* texture) {return texture->gpuResourceID();}
inline void applyBindings(MTL4::ComputeCommandEncoder* enc,Bindings* table) {
    enc->setArgumentTable(table);
}
inline void applyBindings(MTL4::RenderCommandEncoder* enc,Bindings* table) {
    enc->setArgumentTable(table,MTL::RenderStageVertex|MTL::RenderStageFragment);
}
inline void queueBarrier(MTL4::CommandEncoder* enc,MTL::Stages from,MTL::Stages to) {
    enc->barrierAfterQueueStages(from,to,MTL4::VisibilityOptionDevice);
}
inline void dispatchBarrier(MTL4::ComputeCommandEncoder* encoder) {
    encoder->barrierAfterEncoderStages(MTL::StageDispatch,MTL::StageDispatch,MTL4::VisibilityOptionDevice);
}
inline constexpr auto fragmentStage=MTL::StageFragment;
#endif
}
