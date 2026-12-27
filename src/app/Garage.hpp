#pragma once
#include "Input.hpp"
#include "Options.hpp"
#include "render/GarageLayout.hpp"

namespace autodromo {
// Only the application thread touches this object. Read storage on menu
// transitions and when a late race payment becomes visible.
class Garage {
public:
    enum class Result { stay,drive,resume };
    static void prepare(Options& options);
    Garage(const Options& settings,const Track& current,bool resume);
    const GarageView& view() const {return menu_;}
    void apply(Options& settings) const;
    void receipt(const RaceView& result);
    bool receiptPending() const noexcept {return receiptFailures_ && receiptFailures_<receiptLimit;}
    void animate();
    bool moving() const {return menu_.transition!=0;}
    bool hover(GarageHit hit);
    void rotate(float fraction);
    void text(std::string_view input);
    Result choose(GarageHit hit);
    Result key(Key key,bool pad=false);
private:
    GarageView menu_;
    std::unique_ptr<RecordBook> db_;
    std::filesystem::path folder_;
    DriverID driving_{};
    bool credited_{};
    static constexpr unsigned receiptLimit=20;
    unsigned receiptFailures_{};
    Clock::time_point nextReceipt_{};
    bool resume_{};
    GaragePage returnPage_{GaragePage::cars};
    Clock::time_point began_{};
    int direction_{};
    void drivers();
    void refresh(unsigned first=0);
    void select(DriverProfile selected);
    void edit(bool rename);
    void character(unsigned index);
    void moveCursor(int step);
    void error(const std::exception& e);
};
}
