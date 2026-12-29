#include "Protocol.hpp"
#include <bit>
#include <cstring>

namespace autodromo::online {
static_assert(std::endian::native==std::endian::little && sizeof(float)==4);

namespace {
// One list of fields for both directions. Explicit little-endian floats
// avoid serializing padding, bools, enum layouts or SIMD alignment.
template<class Visitor>
void fields(Visitor& f,Competitor& driver) {
    auto& p=driver.pose;
    auto pair=[&](V2& vector,float lo,float hi) {
        float x=vector.x,y=vector.y;
        f(x,lo,hi);f(y,lo,hi);
        vector={x,y};
    };
    f(driver.metres,-15000,15000);f(driver.penalty,0,7200);f(driver.finish,0,9000);
    f(driver.conduct,-100,100);f(driver.retired);f(driver.forfeit);
    pair(p.position,-18000,18000);
    f(p.height,-1000,1000);f(p.heading,-100000,100000);f(p.roadRoll,-3,3);f(p.roadPitch,-3,3);
    f(p.speed,-130,130);f(p.lateral,-130,130);f(p.yawRate,-100,100);
    f(p.pitch,-4,4);f(p.roll,-4,4);f(p.heave,-50,100);f(p.steer,-2,2);
    f(p.throttle,0,1);f(p.brake,0,1);f(p.rpm,0,45000);f(p.gear,-1,6);
    f(p.longitudinalG,-1000,1000);f(p.lateralG,-1000,1000);
    f(p.impact,0,1);f(p.impactPan,-1,1);f(p.slip,0,1);
    f(p.torqueCut);f(p.tractionActive);f(p.absActive);f(p.stabilityActive);
    f(p.fuelL,0,55);f(p.battery,0,1);f(p.powerKW,-1500,1500);f(p.dirt,0,1);
    auto& damage=p.damage;
    f(damage.front,0,1);f(damage.rear,0,1);f(damage.left,0,1);f(damage.right,0,1);f(damage.drive,0,1);
    for(auto& tire:damage.tires) f(tire,0,1);
    auto& hit=p.strike;
    pair(hit.origin,-18000,18000);f(hit.height,-1000,1000);
    pair(hit.normal,-1.01f,1.01f);f(hit.age,0,2000);
    pair(hit.gradient,-4,4);pair(hit.carry,-150,150);
    f(hit.deltaV,0,240);f(hit.peakDeltaV,0,240);
    f(p.tumble.active);f(p.tumble.inverted);
    for(unsigned i=0;i<4;++i) {
        float v=p.tumble.orientation.vector[i];
        f(v,-1.001f,1.001f);
        p.tumble.orientation.vector[i]=v;
    }
    for(auto& w:p.wheels) {
        f(w.angle,-2000000,2000000);f(w.speed,-3000,3000);f(w.load,0,400000);f(w.slip,0,1);
        f(w.lift,-3,3);f(w.steer,-2,2);f(w.tireC,-20,330);f(w.brakeC,-20,1600);
        f(w.wear,0,1);f(w.kPa,0,600);f(w.deflation,0,1);f(w.pickup,0,1);
        f(w.sideForce,-400000,400000);f(w.longitudinalForce,-400000,400000);f(w.slipRatio,-1000,1000);
        int s=int(w.surface);
        f(s,0,4);
        w.surface=Surface(s);
    }
}
struct Writer {
    Packet data{};
    unsigned i{};
    template<class T> void operator()(T value,float=0,float=1) {data.at(i++)=float(value);}
};
struct Reader {
    Packet data{};
    unsigned i{};
    bool valid{true};
    template<class T> void operator()(T& value,float lo=0,float hi=1) {
        float x=data.at(i++);
        if(!(x>=lo && x<=hi) || (std::is_integral_v<T> && std::trunc(x)!=x)) {valid=false;return;}
        value=T(x);
    }
};
template<class Visitor> void visit(Visitor& f,Snapshot& snap) {
    unsigned protocol=packetVersion;
    f(protocol,packetVersion,packetVersion);
    f(snap.tick,0,2000000);f(snap.complete);f(snap.winner,-1,1);
    for(auto& driver:snap.drivers) {
        unsigned offset=f.i;
        fields(f,driver);
        f.i=offset+132;
    }
}
}
Packet encode(const Snapshot& state) {
    Writer writer;
    auto copy=state;
    visit(writer,copy);
    return writer.data;
}
bool decode(std::span<const std::byte> bytes,Snapshot& out) {
    if(bytes.size()!=sizeof(Packet)) return false;
    Reader reader{};
    std::memcpy(reader.data.data(),bytes.data(),bytes.size());
    Snapshot temp{};
    visit(reader,temp);
    if(!reader.valid) return false;
    for(auto& d:temp.drivers) {
        float magnitude=simd_length_squared(d.pose.tumble.orientation.vector);
        if(magnitude<.98f || magnitude>1.02f) return false;
    }
    out=temp;
    return true;
}
}
