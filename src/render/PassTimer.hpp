#pragma once
#include "Metrics.hpp"
#include "Pipelines.hpp"
#include <cstring>

namespace autodromo {
// Opt-in profiling. Timestamps between passes can reduce overlap, so keep
// these results separate from the default presentation benchmark.
class PassTimer {
    using Entry=MTL4::TimestampHeapEntry;
public:
    enum Mark : unsigned { start,visibility,reflection,shadow,wet,mirror,inset,world,bloom,composite,count };
    void begin(MTL::Device* gpu,MTL4::CommandBuffer* cmd,bool enabled) {
        active_=enabled;
        if(!active_) return;
        if(!heap_) {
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
        }
        heap_->invalidateCounterRange(NS::Range::Make(0,count));
        used_=0;
        mark(cmd,start);
    }
    void mark(MTL4::CommandBuffer* cmd,Mark stage) {
        if(!active_) return;
        used_|=1u<<stage;
        cmd->writeTimestampIntoHeap(heap_.get(),stage);
    }
    // Only after waiting on the MTLSharedEvent for this slot.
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
    Owned<MTL4::CounterHeap> heap_;
    std::uint64_t frequency_{};
    unsigned used_{};
    bool active_{};
};
}
