#include "render/Device.hpp"
#include <cstdio>
#include <exception>

int main() {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    try {
        auto gpu = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        auto features = autodromo::queryDevice(gpu.get());
        features.print();
        if (!features.ready()) return 2;
#ifdef AUTODROMO_METAL3
        auto queue = NS::TransferPtr(gpu->newCommandQueue());
        auto done = NS::TransferPtr(gpu->newSharedEvent());
        if (!queue || !done) return 3;
        auto* command=queue->commandBuffer();
        command->encodeSignalEvent(done.get(),1);
        command->commit();
        if (!done->waitUntilSignaledValue(1, 5000)) return 4;
        std::puts("Metal 3 queue and shared event OK");
#else
        auto queue = NS::TransferPtr(gpu->newMTL4CommandQueue());
        auto allocator = NS::TransferPtr(gpu->newCommandAllocator());
        auto command = NS::TransferPtr(gpu->newCommandBuffer());
        auto done = NS::TransferPtr(gpu->newSharedEvent());
        if (!queue || !allocator || !command || !done) return 3;
        command->beginCommandBuffer(allocator.get());
        command->endCommandBuffer();
        auto* buffer = command.get();
        queue->commit(&buffer, 1);
        queue->signalEvent(done.get(), 1);
        if (!done->waitUntilSignaledValue(1, 5000)) return 4;
        std::puts("Metal 4 queue and shared event OK");
#endif
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
