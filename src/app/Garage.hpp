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
    void trainingError() {menu_.message="No se pudo guardar la medalla. Comprueba el perfil local.";}
    bool moving() const {
        return menu_.transition!=0 || menu_.hub.league.busy || (menu_.testing() && !menu_.measured()) ||
            (menu_.page==GaragePage::peripherals && menu_.rig && menu_.rig->enabled);
    }
    bool hover(GarageHit hit);
    void rotate(float fraction);
    void text(std::string_view input);
    Result choose(GarageHit hit);
    Result key(Key key,bool pad=false);
private:
    GarageView menu_;
    std::unique_ptr<RecordBook> db_;
    std::filesystem::path folder_;
    std::filesystem::path assets_;
    std::future<online::Response> network_;
    std::future<Hub::Trial> trial_;
    std::vector<Hub::Trial> cache_;
    void pollTest();
    std::shared_ptr<const SharedLap> guest_;
    bool duel_{},lastPage_{},launchGuest_{},serverExplicit_{};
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
    void selectCar(Car car);
    void adjust(int step);
    Result embark();
    void leagueRequest(online::Action action,unsigned offset=0,bool selectLast=false);
    void pollLeague();
    void resetLeague();
    void selectStanding(int step);
    void chooseStanding(unsigned index);
    Result leagueAction();
    void refresh(unsigned first=0);
    void select(DriverProfile selected);
    void edit(bool rename);
    void character(unsigned index);
    void moveCursor(int step);
    void error(const std::exception& e);
};
}
