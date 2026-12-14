#pragma once
#include "Cars.hpp"
#include "Track.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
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
struct LapResult {
    LapTimes times;
    std::int64_t date{}; // Unix seconds, zero for a migrated time without a date
};
struct DriverProfile {
    DriverID id{};
    std::string name;
    Car car{Car::bruma};
    Circuit circuit{Circuit::panorama};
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
};
struct History {
    double best{};
    std::array<double,3> fastestSectors{};
    unsigned total{};
    std::vector<LapResult> laps;
};
// A tape is borrowed only during a database call, never by a later transaction.
struct TapeView {
    double seconds{};
    std::uint64_t geometry{},checksum{};
    std::span<const std::byte> keys;
};

// One connection per owner. UI reads happen at menu transitions and page
// changes. A background job opens a separate connection for a finish.
class RecordBook {
public:
    explicit RecordBook(const std::filesystem::path& folder);
    ~RecordBook();
    RecordBook(const RecordBook&)=delete;
    RecordBook& operator=(const RecordBook&)=delete;
    static constexpr unsigned nameLimit=16;
    static bool validName(std::string_view s);
    DriverProfile active() const;
    std::vector<DriverCard> drivers() const;
    DriverProfile create(std::string_view name);
    void rename(DriverID id,std::string_view name);
    void choose(RecordKey key);
    History history(RecordKey key,unsigned offset=0,unsigned limit=6) const;
    bool imported(Circuit circuit) const;
    void save(RecordKey key,std::span<const LapResult> finishes,TapeView fastest={},bool legacy=false);
    bool read(RecordKey key,const std::function<bool(const LapTimes&,TapeView)>& accept) const;
private:
    sqlite3* db_{};
};
}
