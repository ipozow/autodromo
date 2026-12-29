#include "online/Duel.hpp"
#include "sim/TimeTrial.hpp"
#include "sim/RunInputs.hpp"
#include <cstring>
#include <stdexcept>

using namespace autodromo;
using namespace autodromo::online;
namespace {
Category category(int circuit,int car,int weather,int aids) {
    if(unsigned(circuit)>=circuits.size() || unsigned(car)>=cars.size() ||
       unsigned(weather)>unsigned(Weather::storm) || unsigned(aids)>1)
        throw std::invalid_argument("Invalid duel class");
    return {Circuit(circuit),Car(car),Weather(weather),bool(aids)};
}
struct Host {
    Track road;
    Duel race;
    Host(const char* base,Category key):road(key.circuit,base),race(road,key) {}
};
}
// Stable C ABI for the Python coordinator. No C++ object crosses the wire.
// Command buffers are borrowed. A generated recording is immutable until
// the caller releases the returned owner with ad_release().
extern "C" {
Host* ad_create(const char* base,int circuit,int car,int weather,int aids) noexcept {
    try {return base?new Host(base,category(circuit,car,weather,aids)):nullptr;}
    catch(...) {return nullptr;}
}
void ad_delete(Host* host) noexcept {delete host;}
int ad_step(Host* h,int ticks,const float* values,std::size_t count) noexcept {
    if(!h || !values || count!=20 || ticks<0 || ticks>Duel::hz*2) return 0;
    try {
        std::array<Command,2> commands{};
        for(auto& c:commands) {
            for(int i=0;i<10;++i) if(!std::isfinite(values[i])) return 0;
            c.controls={values[0],values[1],values[2],values[3]>.5f,values[4]>.5f};
            c.controls.rack=values[5]>.5f;
            c.keys={int(std::clamp(values[6],-1.f,1.f)),values[7]>.5f,values[8]>.5f};
            c.recover=values[9]>.5f;
            values+=10;
        }
        for(int i=0;i<ticks;++i) h->race.step(commands);
        return 1;
    } catch(...) {return 0;}
}
void ad_withdraw(Host* h,unsigned seat) noexcept {if(h) h->race.withdraw(seat);}
void ad_disconnect(Host* h,unsigned mask) noexcept {if(h) h->race.disconnect(mask);}
int ad_packet(Host* h,void* out,std::size_t capacity,int* summary,std::size_t fields) noexcept {
    if(!h || !out || !summary || capacity!=sizeof(Packet) || (fields!=5 && fields!=6)) return 0;
    try {
        auto& state=h->race.state();
        auto packet=encode(state);
        std::memcpy(out,packet.data(),sizeof(packet));
        summary[0]=int(state.tick);
        summary[1]=state.complete;
        summary[2]=state.winner;
        if(fields==6) summary[5]=h->race.eligible();
        for(int i=0;i<2;++i) summary[3+i]=state.drivers[i].conduct;
        return 1;
    } catch(...) {return 0;}
}
void* ad_replay(const char* base,int circuit,int car,int weather,int aids,
                const std::byte* inputs,std::size_t count,const std::byte** file,
                std::size_t* size,double* seconds) noexcept {
    if(!base || !inputs || !count || count>RunInputs::maxSize || !file || !size || !seconds) return nullptr;
    try {
        auto group=category(circuit,car,weather,aids);
        Track road(group.circuit,base);
        RecordKey key{0,group.car,group.circuit,group.weather,group.aids()};
        auto recording=TimeTrial::verify(road,key,{inputs,count});
        if(recording.empty()) return nullptr;
        double lap=TimeTrial::inspect(recording,road,key);
        if(!(lap>0)) return nullptr;
        auto* owner=new std::vector<std::byte>(std::move(recording));
        *seconds=lap;
        *file=owner->data();
        *size=owner->size();
        return owner;
    } catch(...) {return nullptr;}
}
void ad_release(void* owner) noexcept {delete static_cast<std::vector<std::byte>*>(owner);}
int ad_name(const char* utf8,std::size_t size) noexcept {
    try {return utf8 && RecordBook::validName({utf8,size});}
    catch(...) {return 0;}
}
}
