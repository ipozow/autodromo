#pragma once
#include "core/Math.hpp"
#include <vector>
#include <span>
#include <array>
#include <memory>
#include <filesystem>

namespace autodromo {
// Persisted identifiers. The display order is independent of the database.
enum class Circuit : unsigned { bahia=0, panorama=1, spa=2 };
inline constexpr std::array circuits{Circuit::panorama,Circuit::bahia,Circuit::spa};
struct CircuitInfo {
    const char* title;
    const char* heading;
    const char* lengthLabel;
    const char* country;
    unsigned turns;
};
constexpr CircuitInfo circuitInfo(Circuit id) {
    switch(id) {
    case Circuit::panorama: return {"Mount Panorama","MOUNT PANORAMA","6,213 KM","Australia",23};
    case Circuit::bahia: return {"Bahía Clara","BAHÍA CLARA","1,802 KM","Costa del Pacífico",8};
    case Circuit::spa: return {"Spa-Francorchamps","SPA-FRANCORCHAMPS","7,004 KM","Bélgica",19};
    }
    return {};
}
constexpr Circuit cycleCircuit(Circuit id,int delta=1) {
    auto index=std::find(circuits.begin(),circuits.end(),id)-circuits.begin();
    return circuits[(int(index)+int(circuits.size())+delta)%int(circuits.size())];
}
// The painted bar is just in front of the nose. Derive both the
// scenery and all six physics starts from the same surveyed track frame.
struct StartingGrid {
    float first,spacing,poleOffset;
    constexpr float bar(unsigned slot) const {return -first-spacing*slot;}
    constexpr float station(unsigned slot) const {return bar(slot)-1.94f;}
    constexpr float offset(unsigned slot) const {return slot%2?-poleOffset:poleOffset;}
};
constexpr StartingGrid startingGrid(Circuit circuit) {
    switch(circuit) {
        case Circuit::panorama: return {8.30f,5.61f,-3.40f};
        case Circuit::bahia: return {6.f,5.50f,3.38f};
        case Circuit::spa: return {6.36f,7.25f,-2.65f};
    }
    return {};
}
struct Turn {
    float apex;
    const char* name;
};
struct Station {
    V2 point{};
    V2 forward{};
    float distance{};
    float curvature{};
    float height{}, grade{}, bank{}, verticalCurve{};
    float width{6.2f}, leftWall{11.8f}, rightWall{11.8f};
    V2 at(float offset) const { return point + rightOf(forward) * offset; }
    V2 gradient() const { return forward*grade + rightOf(forward)*bank; }
    V3 normal() const { return unit(xz(-gradient(),1)); }
    V3 world(float offset=0, float lift=0) const { return xz(at(offset),height+bank*offset+lift); }
    float boundary(float side) const { return side<0?leftWall:rightWall; }
};
enum class Surface { asphalt, kerb, runoff, gravel, grass };
struct Contact {
    Station road;
    float offset{};
    int segment{};
    Surface surface{};
    float height() const { return road.height+road.bank*offset; }
};
class Landscape;
class Track {
public:
    static constexpr float halfWidth = 6.2f;
    static constexpr float asphaltSplit=.81f; // fraction across each half of the paved mesh
    static constexpr float kerbWidth = 1.f;
    static constexpr float kerbPeak = halfWidth+.47f, kerbHeight=.045f;
    static constexpr float shoulder = 8.4f;
    static constexpr float wall = 11.8f;
    static constexpr float gravelEnd=12.34f, gravelFall=.022f;
    static float elevation(float offset, float width=halfWidth);
    explicit Track(Circuit id=Circuit::bahia, const std::filesystem::path& assets={});
    // Instrumented handling trials use these flat test courses. They
    // have no race identity, timing gates, lap records or scenery.
    enum class TestCourse { dragStrip, clockwise, counterClockwise, handlingPad };
    static constexpr float skidRadius=45.72f,stripLength=6200.f;
    explicit Track(TestCourse course);
    Circuit id() const { return id_; }
    bool mountain() const { return id_==Circuit::panorama; }
    bool spa() const { return id_==Circuit::spa; }
    bool elevated() const { return id_!=Circuit::bahia; }
    const char* name() const { return circuitInfo(id_).heading; }
    std::span<const Turn> turns() const;
    std::array<float,3> sectors() const;
    float terrain(V2 point) const;
    float canopy(V2 point) const;
    V2 mapCenter() const { return mapCenter_; }
    V2 mapSize() const { return mapSize_; }
    float length() const { return length_; }
    float spacing() const { return step_; }
    std::span<const Station> stations() const { return stations_; }
    Station at(float distance) const;
    Contact project(V2 p, int hint = -1) const;
    Surface outerSurface(float station) const;
    static Surface surfaceAt(float offset, float width=halfWidth);
    static float grip(Surface surface);
private:
    void loadSurvey(const std::filesystem::path& assets);
    void bounds();
    Circuit id_;
    bool handlingPad_{};
    std::shared_ptr<const Landscape> landscape_;
    std::vector<Station> stations_;
    float length_{}, step_{};
    V2 mapCenter_{},mapSize_{};
};
}
