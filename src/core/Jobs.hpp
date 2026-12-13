#pragma once
#include <dispatch/dispatch.h>
#include <future>
#include <utility>

namespace autodromo {
// One-shot asset work uses Grand Central Dispatch's shared worker pool.
// Loading and resizes are user-initiated. Record writes can run at utility QoS.
template<class F>
auto assetJob(F&& work,qos_class_t priority=QOS_CLASS_USER_INITIATED) {
    using Result=std::invoke_result_t<F>;
    using Task=std::packaged_task<Result()>;
    auto task=std::make_unique<Task>(std::forward<F>(work));
    auto result=task->get_future();
    dispatch_async_f(dispatch_get_global_queue(priority,0),task.release(),
                     [](void* context) {
        auto owner=std::unique_ptr<Task>(static_cast<Task*>(context));
        (*owner)();
    });
    return result;
}
}
