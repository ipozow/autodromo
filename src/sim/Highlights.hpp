#pragma once
#include "Race.hpp"
#include <deque>

namespace autodromo {
enum class Moment : unsigned char { none,grid,start,pass,lap,service,release,impact,flag,roll,finish };

struct Highlight {
    unsigned tick{},subject{},other{fieldSize};
    Moment type{};
    double time(unsigned start) const {return double(tick-start)/FixedClock::hz;}
    double lead() const {return type==Moment::start?2.7:type==Moment::pass || type==Moment::finish?3.3:1.9;}
};

// Keep a compact index, independent of temporal decimation. An event can be
// confirmed a little after it happens (a pass), so entries are time-sorted.
class Highlights {
    struct Contest {
        unsigned leader{fieldSize},since{},crossed{};
    };
    std::array<std::array<Contest,fieldSize>,fieldSize> pairs_{};
    std::deque<Highlight> log_;
    void add(Highlight item);
public:
    static constexpr unsigned limit=72;
    void sample(unsigned tick,const RaceView& prev,const RaceView& next,const Pose& oldCar,const Pose& car);
    void trim(unsigned first) {while(!log_.empty() && log_.front().tick<first) log_.pop_front();}
    const auto& events() const {return log_;}
    struct Cue {double start; unsigned id;};
    std::optional<Cue> jump(unsigned first,double cursor,bool next) const;
    const Highlight* focus(unsigned first,double cursor,unsigned id) const;
};
}
