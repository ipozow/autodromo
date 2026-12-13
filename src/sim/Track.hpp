#pragma once
#include "core/Math.hpp"
#include <vector>
#include <span>
#include <array>
#include <memory>
#include <filesystem>

namespace autodromo {
enum class Circuit : unsigned { bahia, panorama };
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
    static constexpr float kerbWidth = 1.f;
    static constexpr float kerbPeak = halfWidth+.47f, kerbHeight=.045f;
    static constexpr float shoulder = 8.4f;
    static constexpr float wall = 11.8f;
    static constexpr float gravelEnd=12.34f, gravelFall=.022f;
    static float elevation(float offset, float width=halfWidth);
    explicit Track(Circuit id=Circuit::bahia, const std::filesystem::path& assets={});
    Circuit id() const { return id_; }
    bool mountain() const { return id_==Circuit::panorama; }
    const char* name() const { return mountain()?"MOUNT PANORAMA":"BAHÍA CLARA"; }
    std::span<const Turn> turns() const;
    std::array<float,3> sectors() const;
    float terrain(V2 point) const;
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
    void loadMount(const std::filesystem::path& assets);
    void bounds();
    Circuit id_;
    std::shared_ptr<const Landscape> landscape_;
    std::vector<Station> stations_;
    float length_{}, step_{};
    V2 mapCenter_{},mapSize_{};
};
}
