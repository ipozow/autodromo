#pragma once
#include "sim/SteeringInput.hpp"
#include "sim/Records.hpp"
#include <array>
#include <span>

namespace autodromo::online {
// The server accepts pedals, steering and switches. Positions, lap
// clocks, collisions and sporting decisions only travel downstream.
struct Command {
    Controls controls{};
    DrivingKeys keys{};
    bool recover{};
};
struct Competitor {
    Pose pose;
    float metres{-18.f},penalty{},finish{};
    int conduct{};
    bool retired{},forfeit{};
    bool complete() const {return retired || finish>0;}
};
struct Snapshot {
    unsigned tick{};
    bool complete{};
    int winner{-1};
    std::array<Competitor,2> drivers{};
};
constexpr unsigned packetVersion=1;
using Packet=std::array<float,4+2*132>;
Packet encode(const Snapshot&);
bool decode(std::span<const std::byte>,Snapshot&);
struct Category {
    Circuit circuit{};
    Car car{};
    Weather weather{};
    bool assisted{};
    static Category from(RecordKey key) {return {key.circuit,key.car,key.weather,key.aids.active()};}
    DrivingAids aids() const {return {false,assisted,assisted,assisted};}
    bool operator==(const Category&) const = default;
};
}
