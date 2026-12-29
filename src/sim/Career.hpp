#pragma once
#include "Campaign.hpp"
#include <array>
#include <cmath>
#include <cstdint>

namespace autodromo {
struct Reward {
    unsigned credits{},reputation{};
    bool operator==(const Reward&) const = default;
};

// The receipt is a snapshot made inside the award transaction. Another
// session can advance the same championship while results are on screen.
struct SportingReceipt {
    unsigned team{},remaining{},sponsorBonus{};
    unsigned season{},points{},total{},rank{},seriesBonus{};
    unsigned bonus() const {return sponsorBonus+seriesBonus;}
    bool active() const {return team || season;}
};

struct Career {
    std::int64_t credits{},reputation{};
    unsigned wins{},podiums{},races{},laps{}; // podiums include wins, laps count awarded time trials

    constexpr const char* rank() const {return ranks[tier()].name;}
    constexpr unsigned rankNumber() const {return tier()+1;}
    constexpr const char* nextRankName() const {return nextRank()?ranks[rankNumber()].name:nullptr;}
    constexpr unsigned rankFloor() const {return ranks[tier()].threshold;}
    // Absolute target for the next promotion. Zero at the highest rank.
    constexpr unsigned nextRank() const {
        auto next=tier()+1;
        return next<ranks.size()?ranks[next].threshold:0;
    }
    bool operator==(const Career&) const = default;
private:
    struct Rank {unsigned threshold; const char* name;};
    static constexpr std::array ranks{
        Rank{0,"Debutante"},Rank{50,"Club"},Rank{150,"Regional"},Rank{350,"Nacional"},
        Rank{750,"Internacional"},Rank{1500,"Élite"},Rank{3000,"Leyenda"}
    };
    constexpr unsigned tier() const {
        unsigned index=0;
        while(index+1<ranks.size() && reputation>=ranks[index+1].threshold) ++index;
        return index;
    }
};

// Allocate once at the start of a live race or on a valid lap crossing.
// Preserve the same nonzero ID across write retries.
std::uint64_t newFinishId();
struct RaceFinish {
    std::uint64_t id{};
    unsigned position{},laps{},level{};
    double seconds{}; // zero for a retirement
    bool clean{};
    Event campaign{};
    std::array<unsigned,6> order{};
    bool sporting{};
};
constexpr Reward lapReward() {return {40,2};}
inline Reward raceReward(const RaceFinish& finish) {
    constexpr std::array<Reward,6> base{{
        {600,30},{420,21},{300,15},{180,9},{135,6},{100,4}
    }};
    if(!finish.id || !finish.position || finish.position>base.size() ||
       (finish.laps!=1 && finish.laps!=3 && finish.laps!=5) || finish.level>2 ||
       !(finish.seconds>0) || !std::isfinite(finish.seconds)) return {};
    auto value=base[finish.position-1];
    unsigned scale=finish.laps*(100+20*finish.level);
    return {value.credits*scale/100,value.reputation*scale/100+(finish.clean?3*finish.laps:0)};
}
}
