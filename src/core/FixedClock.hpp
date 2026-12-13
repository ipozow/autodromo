#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace autodromo {
class FixedClock {
public:
    static constexpr int hz = 240;
    static constexpr double period = 1.0 / hz;
    template<class Step>
    int advance(double elapsed, Step&& step) {
        if (!std::isfinite(elapsed) || elapsed < 0) return 0;
        // Limit recovery after suspension, never enlarge the integration step.
        constexpr double maxGap = .125;
        discarded_ += std::max(0., elapsed-maxGap);
        pending_ += std::min(elapsed,maxGap) * hz;
        int count = int(std::floor(pending_ + 1e-9));
        pending_ = std::max(0., pending_ - count);
        for (int i=0; i<count; ++i) {
            step();
            ++ticks_;
        }
        return count;
    }
    float blend() const { return float(pending_); }
    std::uint64_t ticks() const { return ticks_; }
    double discarded() const { return discarded_; }
private:
    double pending_{}, discarded_{};
    std::uint64_t ticks_{};
};
}
