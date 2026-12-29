#pragma once
#include "Career.hpp"
#include "Cars.hpp"
#include "Conditions.hpp"
#include "Track.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct sqlite3;
namespace autodromo {
using DriverID=std::int64_t;
using CornerTimes=std::array<double,32>;
struct LapTimes {
    double lap{};
    std::array<double,3> sectors{};
    CornerTimes corners{};
};
class RunInputs;
struct LapResult {
    LapTimes times;
    std::int64_t date{}; // Unix seconds, zero for a migrated time without a date
    std::uint64_t event{}; // zero for imported or unscored laps
    Event campaign{};
    std::shared_ptr<const RunInputs> inputs{};
};
struct DriverProfile {
    DriverID id{};
    std::string name;
    Car car{Car::bruma};
    Circuit circuit{Circuit::panorama};
    Weather weather{Weather::dry};
    DrivingAids aids{};
    Career career{};
};
struct DriverCard {
    DriverProfile driver;
    double best{};
    unsigned laps{};
};
struct RecordKey {
    DriverID driver{};
    Car car{Car::bruma};
    Circuit circuit{Circuit::panorama};
    Weather weather{Weather::dry};
    DrivingAids aids{};
};
struct History {
    double best{};
    std::array<double,3> fastestSectors{};
    unsigned total{};
    std::vector<LapResult> laps;
    double publishable{},thisWeek{};
    double online(bool weekly) const {return weekly?thisWeek:publishable;}
};
enum class AwardKind {timeTrial,race};
struct AwardEntry {
    AwardKind kind{};
    Reward reward{};
    unsigned position{}; // zero for a time trial
    std::int64_t date{}; // Unix seconds at the lap crossing or race payout
    double seconds{}; // lap or race time, zero if missing
    std::int64_t reputationAfter{};
    const char* promotion{}; // static rank name, null when the rank did not change
    bool details{},clean{}; // clean and level only apply to a known race
    Car car{};
    Circuit circuit{};
    Weather weather{};
    unsigned laps{},level{};
    bool assisted{},personalBest{}; // time trials only, best at the time of the page read
};
struct AwardPage {
    std::vector<AwardEntry> entries;
    unsigned total{};
};
// The transaction returns a balance only if it published a new award.
// A time-trial batch reports its combined payout and final balance.
struct AwardReceipt {
    Reward reward{};
    std::optional<std::int64_t> reputationAfter;
    SportingReceipt sport{};
};
struct LapReceipt : AwardReceipt {
    Reward latest{}; // most recent crossing, including first-clear bonus
    double best{}; // winning time in this transaction's category
    bool installed{}; // this batch supplied the winning recording
};
// A tape is borrowed only during a database call, never by a later transaction.
struct TapeView {
    static constexpr unsigned currentFormat=5;
    double seconds{};
    std::uint64_t geometry{},checksum{};
    std::span<const std::byte> keys;
    unsigned format{currentFormat};
};

// One connection per owner. UI reads happen at menu transitions and page
// changes. A background job opens a separate connection for a finish.
class RecordBook {
public:
    enum class LockWait { normal, none, shutdown };
    explicit RecordBook(const std::filesystem::path& folder,LockWait wait=LockWait::normal);
    ~RecordBook();
    RecordBook(const RecordBook&)=delete;
    RecordBook& operator=(const RecordBook&)=delete;
    static constexpr unsigned nameLimit=16;
    static bool validName(std::string_view s);
    DriverProfile active() const;
    Career career(DriverID id) const;
    Medal trainingResult(DriverID id,unsigned exercise,Medal value);
    Stable stable(DriverID id,unsigned week=competitionWeek()) const;
    void buy(DriverID id,Car car,Item item);
    void sign(DriverID id,unsigned team);
    void equip(DriverID id,Car car,Setup setup,Livery paint);
    void newSeason(DriverID id,EventKind series);
    // Newest payment first. Old balances without a known payment order
    // contribute to reputationAfter but cannot be shown as recent awards.
    AwardPage awardPage(DriverID driver,unsigned offset,unsigned limit) const;
    std::vector<AwardEntry> recentAwards(DriverID driver,unsigned limit=5) const {
        return awardPage(driver,0,limit).entries;
    }
    std::vector<DriverCard> drivers() const;
    DriverProfile create(std::string_view name);
    // Activate by ID without writing back a potentially stale garage card.
    DriverProfile selectDriver(DriverID id);
    void rename(DriverID id,std::string_view name);
    void choose(RecordKey key);
    History history(RecordKey key,unsigned offset=0,unsigned limit=6) const;
    std::vector<std::byte> submission(RecordKey key,bool weekly) const;
    bool imported(Circuit circuit) const;
    // Live results require a nonzero event and a positive date. Unscored
    // history rows are ignored outside the explicit one-time legacy import.
    LapReceipt saveWithReceipt(RecordKey key,std::span<const LapResult> finishes,TapeView fastest={},bool legacy=false);
    AwardReceipt awardRaceWithReceipt(RecordKey key,const RaceFinish&);
    Reward save(RecordKey key,std::span<const LapResult> finishes,TapeView fastest={},bool legacy=false) {
        return saveWithReceipt(key,finishes,fastest,legacy).reward;
    }
    Reward awardRace(RecordKey key,const RaceFinish& finish) {
        return awardRaceWithReceipt(key,finish).reward;
    }
    bool read(RecordKey key,const std::function<bool(const LapTimes&,TapeView)>& accept) const;
private:
    sqlite3* db_{};
    void migrateWorkshop();
    unsigned clockBonus(RecordKey,const LapResult&);
    SportingReceipt raceBonus(RecordKey,const RaceFinish&);
};
}
