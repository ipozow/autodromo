#pragma once
#include "sim/TimeTrial.hpp"
#include <array>
#include <cmath>

namespace autodromo {
// Sector lines and the finish share one displayed clock. Round crossing times,
// then subtract. Keep the interpolated physics times unchanged in the archive.
inline double shownGap(double value,double reference) {
    return (std::round(value*1000.)-std::round(reference*1000.))*.001;
}
struct TurnHighlights {
    struct Result { unsigned turn{}; double seconds{}; };
    Result gained{},lost{};

    explicit TurnHighlights(const TrialView& t) {
        const auto& reference=t.mode==GhostMode::best?t.bestCorners:t.lastCorners;
        for(unsigned i=0;i<t.corner && i<t.corners.size();++i) {
            if(t.corners[i]<=0 || reference[i]<=0) continue;
            auto delta=shownGap(t.corners[i],reference[i]);
            // Ignore ties on the clock and preserve the earliest matching
            // turn for equal improvements/losses.
            if(delta<gained.seconds) gained={i+1,delta};
            if(delta>lost.seconds) lost={i+1,delta};
        }
    }
};
class SectorClock {
    std::array<double,4> marks_{};
public:
    explicit SectorClock(const std::array<double,3>& durations) {
        for(unsigned i=0;i<3;++i) marks_[i+1]=marks_[i]+durations[i];
    }
    double operator[](unsigned i) const {return shownGap(marks_[i+1],marks_[i]);}
    double running(unsigned i,double elapsed) const {return shownGap(elapsed,marks_[i]);}
};
}
