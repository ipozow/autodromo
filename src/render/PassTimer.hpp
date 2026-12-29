#pragma once
#include "Metrics.hpp"
#include "Pipelines.hpp"
#include "Bindings.hpp"
#include <cstring>

namespace autodromo {
// Opt-in profiling. Timestamps between passes can reduce overlap, so keep
// these results separate from the default presentation benchmark.
class PassTimer {
#ifdef AUTODROMO_METAL3
    using Entry=MTL::CounterResultTimestamp;
    Owned<MTL::CounterSampleBuffer> heap_;
    Owned<MTL::Buffer> marker_;
    Owned<MTL::Event> barrier_;
    std::uint64_t fence_{};
#else
    using Entry=MTL4::TimestampHeapEntry;
    Owned<MTL4::CounterHeap> heap_;
#endif
public:
    enum Mark : unsigned { start,visibility,reflection,shadow,wet,mirror,inset,world,bloom,composite,count };
    void begin(MTL::Device* gpu,api::CommandBuffer* cmd,bool enabled) {
        active_=enabled;
        if(!active_) return;
        if(!heap_) {
#ifdef AUTODROMO_METAL3
            auto desc=NS::TransferPtr(MTL::CounterSampleBufferDescriptor::alloc()->init());
            auto sets=gpu->counterSets();
            for(NS::UInteger i=0;i<sets->count();++i) {
                auto set=sets->object<MTL::CounterSet>(i);
                if(set->name()->isEqualToString(MTL::CommonCounterSetTimestamp)) desc->setCounterSet(set);
            }
            if(!desc->counterSet() || !gpu->supportsCounterSampling(MTL::CounterSamplingPointAtStageBoundary))
                throw std::runtime_error("No hay marcas de tiempo de GPU entre pases");
            desc->setSampleCount(count);
            desc->setStorageMode(MTL::StorageModeShared);
            NS::Error* error=nullptr;
            auto* object=gpu->newCounterSampleBuffer(desc.get(),&error);
            heap_=adopt(object,"Metal counters",error);
            marker_=adopt(gpu->newBuffer(4,MTL::ResourceStorageModePrivate),"Timestamp marker");
            barrier_=adopt(gpu->newEvent(),"Timestamp boundary");
            frequency_=1000000000;
#else
            frequency_=gpu->queryTimestampFrequency();
            if(!frequency_ || gpu->sizeOfCounterHeapEntry(MTL4::CounterHeapTypeTimestamp)!=sizeof(Entry))
                throw std::runtime_error("El dispositivo no ofrece marcas temporales compatibles");
            auto desc=NS::TransferPtr(MTL4::CounterHeapDescriptor::alloc()->init());
            desc->setType(MTL4::CounterHeapTypeTimestamp);
            desc->setCount(count);
            NS::Error* error=nullptr;
            auto* object=gpu->newCounterHeap(desc.get(),&error);
            heap_=adopt(object,"GPU timestamps",error);
            heap_->setLabel(label("Pass completion"));
#endif
        }
#ifndef AUTODROMO_METAL3
        heap_->invalidateCounterRange(NS::Range::Make(0,count));
#endif
        used_=0;
        mark(cmd,start);
    }
    void mark(api::CommandBuffer* cmd,Mark stage) {
        if(!active_) return;
        used_|=1u<<stage;
#ifdef AUTODROMO_METAL3
        // Apple GPUs expose stage-boundary sampling. Only the opt-in
        // profiler inserts a tiny blit stage for each time marker.
        // The independent blit engine can otherwise run all markers
        // ahead of the rendering, reporting its own progress in isolation.
        // Only the explicit profiler fences the queue before each sample.
        cmd->encodeSignalEvent(barrier_.get(),++fence_);
        cmd->encodeWait(barrier_.get(),fence_);
        auto pass=NS::TransferPtr(MTL::BlitPassDescriptor::alloc()->init());
        auto* record=pass->sampleBufferAttachments()->object(0);
        record->setSampleBuffer(heap_.get());
        record->setStartOfEncoderSampleIndex(MTL::CounterDontSample);
        record->setEndOfEncoderSampleIndex(stage);
        auto* encoder=cmd->blitCommandEncoder(pass.get());
        encoder->fillBuffer(marker_.get(),NS::Range::Make(0,4),0);
        encoder->endEncoding();
        cmd->encodeSignalEvent(barrier_.get(),++fence_);
        cmd->encodeWait(barrier_.get(),fence_);
#else
        cmd->writeTimestampIntoHeap(heap_.get(),stage);
#endif
    }
    // Only after the command buffer for this slot has completed.
    void resolve(Sample& sample) {
        if(!active_) return;
        std::array<Entry,count> times;
        auto* bytes=heap_->resolveCounterRange(NS::Range::Make(0,count));
        if(!bytes || bytes->length()!=sizeof(times))
            throw std::runtime_error("No se pudieron resolver los tiempos de Metal");
        std::memcpy(times.data(),bytes->bytes(),sizeof(times));
        sample.frequency=frequency_;
        static_assert(std::tuple_size_v<decltype(sample.stages)> == count-1);
        std::uint64_t last=0;
        for(unsigned i=0;i<count;++i) {
            if(!(used_&(1u<<i))) continue;
            auto tick=times[i].timestamp;
            if(!tick || tick<last) throw std::runtime_error("Marca de Metal inválida o fuera de orden");
            if(i) sample.stages[i-1]=1000.*double(tick-last)/frequency_;
            last=tick;
        }
    }
private:
    std::uint64_t frequency_{};
    unsigned used_{};
    bool active_{};
};
}
