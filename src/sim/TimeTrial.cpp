#include "TimeTrial.hpp"
#include "RunInputs.hpp"
#include "TrackLimits.hpp"
#include "Race.hpp"
#include "core/Jobs.hpp"
#include <bit>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <fstream>
#include <limits>
#include <type_traits>
#include <unistd.h>
#include <sys/stat.h>

namespace autodromo {
namespace {
constexpr unsigned maxKeys=TimeTrial::limitSeconds*TimeTrial::sampleRate+2;
constexpr unsigned maxCorners=CornerTimes{}.size();
constexpr double dt=FixedClock::period;
static_assert(FixedClock::hz%TimeTrial::sampleRate==0);
static_assert(std::endian::native==std::endian::little);

// Format 5 adds one little-endian word per wheel. The low 10 bits store
// tire temperature in thirds of a degree, the next 12 brake temperature
// in half degrees and the high 10 normalized tire deflation.
struct WheelSample {
    std::uint32_t bits{66u|(44u<<10)}; // legacy fallback, 22 °C and full radius
    static WheelSample pack(const Wheel& w) {
        if(!(w.tireC>=0 && w.tireC<=300 && w.brakeC>=0 && w.brakeC<=1500 &&
             w.deflation>=0 && w.deflation<=1)) return {UINT32_MAX};
        return {unsigned(w.tireC*3+.5f) | (unsigned(w.brakeC*2+.5f)<<10) |
                (unsigned(w.deflation*1023+.5f)<<22)};
    }
    bool valid() const {return (bits&1023u)<=900 && ((bits>>10)&4095u)<=3000;}
    void unpack(Wheel& wheel) const {
        wheel.tireC=(bits&1023u)/3.f;
        wheel.brakeC=((bits>>10)&4095u)*.5f;
        wheel.deflation=(bits>>22)/1023.f;
    }
};

struct Key {
    float seconds,distance,peak;
    float x,y,z,heading,roadPitch,roadRoll,speed,heave,pitch,roll,steer,brake;
    std::array<float,4> angle,lift,spin;
    std::array<float,2> frontSteer;
    float yawRate,lateral,throttle,rpm,gear;
    float slip,impact,pan,cut;
    // Each integer fits exactly in binary32. Bits 0–20 retain surface (3),
    // slip (8) and normal load (10, in 16 N units). Format 5 uses the top
    // three bits of the 24-bit integer for material held by the tread.
    static_assert(std::numeric_limits<float>::digits>=24);
    std::array<float,4> contact;
    // Format 4 keeps the entire format 3 prefix intact. A replay reads the
    // recorded damage, energy and interventions without re-running physics.
    float battery{1},powerKW{};
    std::array<float,4> panels{};
    float drive{};
    std::array<float,4> tires{};
    float assists{};
    std::array<WheelSample,4> thermal{};
    // Format 5 keeps the old flags in the low bits. Both exact integers
    // carry bit 23 only when all four calipers have been measured.
    static constexpr unsigned brakeTag=1u<<23;
    static_assert(BrakeContact::fullRelease==254 && BrakeContact::padStep==25.f);
    static constexpr unsigned padShift(unsigned i) {return i<2?1+5*i:11+6*(i-2);}
    static bool tagged(float v) {return v>=brakeTag && v<2*brakeTag && v==std::floor(v);}
    bool flagsValid(unsigned format) const {
        if((cut==0 || cut==1) && assists>=0 && assists<=7 && assists==std::floor(assists)) return true;
        if(format!=5 || !tagged(cut) || !tagged(assists)) return false;
        // The ABS flag and the presence of released calipers must agree.
        unsigned flags=unsigned(assists);
        return bool(flags&4)==bool(flags&(brakeTag-8));
    }
    void packBrakes(const std::array<BrakeContact,4>& brakes) {
        unsigned pads=brakeTag|unsigned(cut),valves=brakeTag|unsigned(assists);
        for(unsigned i=0;i<4;++i) {
            auto b=brakes[i];
            if(!b.measured()) return;
            // 100 Nm per step. The rear handbrake needs one extra bit.
            pads|=std::min(i<2?31u:63u,(b.pad+2u)/4)<<padShift(i);
            unsigned reduction=b.release?std::max(1u,(31u*b.release+127u)/254u):0u;
            valves|=reduction<<(3+5*i);
        }
        cut=float(pads);
        assists=float(valves);
    }
    Pose unpack() const {
        Pose p{};
        p.position={x,z};
        p.height=y;
        p.heading=heading;
        p.roadPitch=roadPitch; p.roadRoll=roadRoll;
        p.speed=speed;
        p.heave=heave; p.pitch=pitch; p.roll=roll;
        p.steer=steer; p.brake=brake;
        p.yawRate=yawRate; p.lateral=lateral; p.throttle=throttle;
        p.rpm=rpm; p.gear=int(gear);
        p.slip=slip; p.impact=impact; p.impactPan=pan; p.torqueCut=unsigned(cut)&1;
        p.battery=battery; p.powerKW=powerKW;
        p.damage={panels[0],panels[1],panels[2],panels[3],drive,tires};
        p.tractionActive=unsigned(assists)&1;
        p.stabilityActive=unsigned(assists)&2;
        p.absActive=unsigned(assists)&4;
        for(unsigned i=0;i<4;++i) {
            auto packed=unsigned(contact[i]);
            p.wheels[i].surface=Surface(packed&7);
            p.wheels[i].slip=((packed>>3)&255)/255.f;
            p.wheels[i].load=((packed>>11)&1023)*16.f;
            p.wheels[i].pickup=((packed>>21)&7)/7.f;
            p.wheels[i].angle=angle[i];
            p.wheels[i].lift=lift[i];
            p.wheels[i].speed=spin[i];
            thermal[i].unpack(p.wheels[i]);
            if(assists>=brakeTag) {
                unsigned reduction=(unsigned(assists)>>(3+5*i))&31;
                unsigned effort=(unsigned(cut)>>padShift(i))&(i<2?31:63);
                p.brakes[i].release=std::uint8_t((254*reduction+15)/31);
                p.brakes[i].pad=std::uint8_t(4*effort);
            }
            if(i<2) p.wheels[i].steer=frontSteer[i];
        }
        return p;
    }
};
constexpr std::size_t keySize(unsigned format) {
    switch(format) {
        case 3:return offsetof(Key,battery);
        case 4:return offsetof(Key,thermal);
        case 5:return sizeof(Key);
        default:return 0;
    }
}
static_assert(keySize(3)==168 && keySize(4)==216 && keySize(5)==232);
static_assert(TapeView::currentFormat==5 && std::is_trivially_copyable_v<Key>);
static_assert(sizeof(Key)*maxKeys+1024<32*1024*1024); // SQLite row limit

// The raw payload occupies the front of this allocation. Expand backwards so
// a long, older recording never needs a second full-sized buffer.
void expandLegacy(std::vector<Key>& keys,std::size_t stride) {
    if(stride==sizeof(Key)) return;
    auto bytes=std::as_bytes(std::span(keys));
    for(auto i=keys.size();i-- > 0;) {
        Key full{};
        std::memcpy(&full,bytes.data()+i*stride,stride);
        keys[i]=full;
    }
}

using Times=LapTimes;
// Live wheel loads are staggered by the suspension solve. Once sampled
// by a tape, they are ordinary keys at 120 Hz. Blend them with hub lift
// for the contact patch, including the live inset and slow motion.
Pose betweenKeys(const Pose& left,const Pose& right,float f) {
    auto p=interpolate(left,right,f);
    for(int i=0;i<4;++i)
        p.wheels[i].load=std::lerp(left.wheels[i].load,right.wheels[i].load,f);
    return p;
}
struct Recording {
    Times times{};
    std::vector<Key> keys;
    bool hadTrail{};
    // Snapshot the full integrator on approach, including hysteresis,
    // suspension velocities and the shift timer. These checkpoints never
    // enter a ghost file, a leaderboard submission or the profile database.
    static constexpr std::array lead{253.f,177.f,116.f,79.f};
    std::array<std::array<std::shared_ptr<const Vehicle>,lead.size()>,maxCorners> checkpoints{};
    std::array<unsigned,lead.size()> next{};
    void clear() {
        times={}; keys.clear(); hadTrail=false;
        checkpoints={};
        next={};
    }
    void checkpoint(const Track& track,const Vehicle& car) {
        auto turns=track.turns();
        float d=car.contact().road.distance;
        std::shared_ptr<const Vehicle> copy;
        for(unsigned window=0;window<lead.size();++window) {
            auto& i=next[window];
            while(i<turns.size() && d>=turns[i].apex-lead[window]) {
                if(!copy) copy=std::make_shared<const Vehicle>(car);
                checkpoints[i++][window]=copy;
            }
        }
    }
    void append(double t,float s,const Pose& p) {
        float peak=keys.empty()?s:std::max(keys.back().peak,s);
        Key k{float(t),s,peak,p.position.x,p.height,p.position.y,p.heading,p.roadPitch,p.roadRoll,
              p.speed,p.heave,p.pitch,p.roll,p.steer,p.brake,{},{},{},{},
              p.yawRate,p.lateral,p.throttle,p.rpm,float(p.gear),
              p.slip,p.impact,p.impactPan,float(p.torqueCut),{},
              p.battery,p.powerKW,{p.damage.front,p.damage.rear,p.damage.left,p.damage.right},
              p.damage.drive,p.damage.tires,
              float(unsigned(p.tractionActive)|(unsigned(p.stabilityActive)<<1)|(unsigned(p.absActive)<<2))};
        k.packBrakes(p.brakes);
        for(unsigned i=0;i<4;++i) {
            auto& w=p.wheels[i];
            unsigned load=unsigned(std::clamp(w.load/16+.5f,0.f,1023.f));
            unsigned slip=unsigned(saturate(w.slip)*255+.5f);
            // An out-of-range code fails validation before publication.
            unsigned pickup=w.pickup>=0 && w.pickup<=1?unsigned(w.pickup*7+.5f):8;
            k.contact[i]=float((pickup<<21)|(load<<11)|(slip<<3)|unsigned(w.surface));
            k.thermal[i]=WheelSample::pack(w);
            hadTrail|=std::abs(TireTrail::signal(p,w))>.015f;
            k.angle[i]=p.wheels[i].angle;
            k.lift[i]=p.wheels[i].lift;
            k.spin[i]=p.wheels[i].speed;
            if(i<2) k.frontSteer[i]=p.wheels[i].steer;
        }
        // At the finish line a fraction of a tick may round to the previous key.
        if(!keys.empty() && k.seconds<=keys.back().seconds) keys.back()=k;
        else keys.push_back(k);
    }
    Pose poseAt(double time,float& station) const {
        auto end=std::lower_bound(keys.begin()+1,keys.end(),float(time),
            [](const Key& k,float t){return k.seconds<t;});
        if(end==keys.end()) --end;
        const Key& b=*end;
        const Key& a=*(end-1);
        float f=saturate((float(time)-a.seconds)/(b.seconds-a.seconds));
        auto p=betweenKeys(a.unpack(),b.unpack(),f);
        p.brake=std::lerp(a.brake,b.brake,f);
        p.throttle=std::lerp(a.throttle,b.throttle,f);
        p.rpm=std::lerp(a.rpm,b.rpm,f);
        p.yawRate=std::lerp(a.yawRate,b.yawRate,f);
        p.lateral=std::lerp(a.lateral,b.lateral,f);
        p.gear=int(f<.5f?a.gear:b.gear);
        station=std::lerp(a.distance,b.distance,f);
        return p;
    }
    TrailSnapshot trailAt(double time,const Track& track,Weather weather) const {
        if(!hadTrail && weather==Weather::dry) return {};
        TireTrail trail;
        double frame=time*TireTrail::hz;
        for(int i=std::max(0,int(frame)-TireTrail::frames+1);i<=int(frame);++i) {
            float d{};
            auto p=poseAt(double(i)/TireTrail::hz,d);
            trail.push(p,track,int(wrapped(d,track.length())/track.spacing()),weather);
        }
        return trail.snapshot(float(frame-std::floor(frame)));
    }
    void replay(TrialView& out,double time) const {
        if(time<0 || time>times.lap || out.mode==GhostMode::hidden) return;
        out.ghost=poseAt(time,out.ghostDistance);
        out.hasGhost=true;
    }
    float brakingPoint(float from,float apex) const {
        if(keys.size()<2) return -1;
        // Use the most recent sustained application. Ignore the release
        // of a previous brake zone and do not call a one-key tap a mark.
        auto it=std::lower_bound(keys.begin()+1,keys.end(),from,
            [](const Key& k,float d){return k.peak<d;});
        float result=-1;
        for(;it!=keys.end() && it->peak<=apex;++it) {
            if(it->brake<.15f || (it-1)->brake>=.15f || it->distance<it->peak-.15f) continue;
            if(keys.end()-it>5 && (it+5)->brake>=.14f) result=it->distance;
        }
        return result;
    }
    TurnSample cornerSample(const Track& track,unsigned i,float start,float end) const {
        auto turns=track.turns();
        auto apex=turns[i].apex;
        auto prior=i?turns[i-1].apex:0.f;
        float brake=brakingPoint(std::max(prior,apex-250),apex);
        float d{};
        double t=timeAt(apex);
        Pose middle=poseAt(t,d);
        auto road=track.at(apex);
        float lateral=simd_dot(middle.position-road.point,rightOf(road.forward));
        float resume=-1;
        auto it=std::lower_bound(keys.begin(),keys.end(),apex,
            [](const Key& k,float station){return k.peak<station;});
        for(;it!=keys.end() && it->peak<=end;++it) {
            if(it->throttle>.52f && it->brake<.05f) {resume=it->peak-apex;break;}
        }
        return {brake<0?-1.f:apex-brake,middle.kmh(),poseAt(timeAt(end),d).kmh(),
                lateral,resume,t-timeAt(start),times.corners[i]};
    }
    double timeAt(float s) const {
        // "peak" is monotonic even after a spin. Compare the first passage at
        // the same station. Replay, by contrast, preserves every reversal.
        auto it=std::lower_bound(keys.begin()+1,keys.end(),s,
            [](const Key& k,float metres){return k.peak<metres;});
        if(it==keys.end()) return times.lap?times.lap:keys.back().seconds;
        const auto& a=*(it-1);
        float span=it->distance-a.distance;
        if(span<=0) return a.seconds;
        return std::lerp(a.seconds,it->seconds,saturate((s-a.distance)/span));
    }
};

std::uint64_t hashBytes(const void* ptr,std::size_t bytes,std::uint64_t h=14695981039346656037ull) {
    auto p=static_cast<const unsigned char*>(ptr);
    while(bytes--) h=(h ^ *p++)*1099511628211ull;
    return h;
}
std::uint64_t geometry(const Track& track) {
    auto h=std::uint64_t(track.id());
    for(const auto& st:track.stations()) {
        const float v[]={st.point.x,st.point.y,st.height,st.width,st.bank};
        h=hashBytes(v,sizeof(v),h);
    }
    auto splits=track.sectors();
    h=hashBytes(splits.data(),sizeof(splits),h);
    for(auto t:track.turns()) h=hashBytes(&t.apex,sizeof(t.apex),h);
    return h;
}

// Fixed little-endian format, scoped to the track geometry and dynamics revision.
// No addresses, native simd padding, arbitrary object graphs or unbounded lengths.
struct Header {
    std::array<char,8> magic{'A','D','G','H','0','0','0','5'};
    std::uint64_t geometry{};
    std::uint32_t circuit{},count{};
    Times times{};
};
static_assert(sizeof(Header)==24+36*8);

bool valid(const Recording& r,const Track& track,Car model,unsigned format=TapeView::currentFormat) {
    if(r.keys.size()<2 || r.keys.size()>maxKeys) return false;
    double t=r.times.lap,total=0;
    if(!(t>track.length()/120. && t<=TimeTrial::limitSeconds)) return false;
    for(double seconds:r.times.sectors) {
        if(!(seconds>0 && seconds<t)) return false;
        total+=seconds;
    }
    if(std::abs(total-t)>1.e-6) return false;
    for(unsigned i=0;i<track.turns().size();++i)
        if(!(r.times.corners[i]>0 && r.times.corners[i]<t)) return false;
    if(r.keys.front().seconds!=0 || r.keys.front().distance!=0 ||
        r.keys.back().seconds!=float(t) || r.keys.back().distance!=track.length()) return false;
    float peak=0,seconds=-1;
    const float contactLimit=format<5?float(1u<<21):float(1u<<24);
    for(const auto& k:r.keys) {
        for(auto bits:k.contact)
            if(!(bits>=0 && bits<contactLimit && std::floor(bits)==bits && (unsigned(bits)&7)<=4)) return false;
        if(!(k.slip>=0 && k.slip<=1 && k.impact>=0 && k.impact<=1 &&
              std::abs(k.pan)<=1 && k.flagsValid(format))) return false;
        std::array<float,offsetof(Key,cut)/sizeof(float)> values;
        std::memcpy(values.data(),&k,sizeof(values));
        for(auto value:values) if(!(std::abs(value)<50000.f)) return false;
        if(!(k.battery>=0 && k.battery<=1 && std::abs(k.powerKW)<=1000 && k.drive>=0 && k.drive<=1)) return false;
        for(auto v:k.panels) if(!(v>=0 && v<=1)) return false;
        for(auto v:k.tires) if(!(v>=0 && v<=1)) return false;
        for(auto v:k.thermal) if(!v.valid()) return false;
        if(k.seconds<=seconds || (seconds>=0 && k.seconds-seconds>.0086f)) return false;
        if(std::abs(k.y)>300 || std::abs(k.speed)>150 || std::abs(k.heave)>1) return false;
        bool electric=model==Car::arco;
        if(k.gear!=std::floor(k.gear) || k.gear< -1 || k.gear>(electric?1:6) || (electric && k.gear==0) ||
           k.rpm<0 || k.rpm>(electric?20000:9000) ||
           k.throttle<0 || k.throttle>1 || k.brake<0 || k.brake>1) return false;
        auto st=track.at(k.distance);
        if(simd_distance(st.point,V2{k.x,k.z})>st.boundary(1)+st.boundary(-1) ||
            std::abs(st.height-k.y)>2) return false;
        peak=std::max(peak,k.distance);
        if(k.peak!=peak || peak>track.length()) return false;
        seconds=k.seconds;
    }
    return true;
}

bool load(Recording& r,const Track& track,const std::filesystem::path& path,Car model=Car::bruma) {
    std::ifstream in(path,std::ios::binary);
    Header h{};
    if(!in.read(reinterpret_cast<char*>(&h),sizeof(h))) return false;
    auto expected=Header{}.magic;
    expected.back()=h.magic.back();
    auto format=unsigned(h.magic.back()-'0');
    auto stride=keySize(format);
    if(!stride || h.magic!=expected ||
        h.geometry!=geometry(track) || h.circuit!=unsigned(track.id()) ||
        h.count<2 || h.count>maxKeys) return false;
    r.times=h.times;
    r.keys.resize(h.count);
    auto bytes=h.count*stride;
    std::uint64_t checksum{};
    if(!in.read(reinterpret_cast<char*>(r.keys.data()),bytes) ||
        !in.read(reinterpret_cast<char*>(&checksum),sizeof(checksum)) ||
        in.peek()!=std::char_traits<char>::eof()) return false;
    if(checksum!=hashBytes(r.keys.data(),bytes,hashBytes(&h,sizeof(h)))) return false;
    expandLegacy(r.keys,stride);
    return valid(r,track,model,format);
}
void save(const Recording& r,const Track& track,const std::filesystem::path& path,Car model) {
    if(!valid(r,track,model)) throw std::runtime_error("Vuelta no recuperable");
    auto temp=path;
    temp+="."+std::to_string(getpid())+".tmp";
    std::filesystem::create_directories(path.parent_path());
    struct Partial {
        std::filesystem::path path;
        ~Partial() {
            std::error_code ignored;
            if(!path.empty()) std::filesystem::remove(path,ignored);
        }
    } cleanup{temp};
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(temp,std::ios::binary | std::ios::trunc);
    Header h{};
    h.geometry=geometry(track);
    h.circuit=unsigned(track.id());
    h.times=r.times;
    h.count=std::uint32_t(r.keys.size());
    auto bytes=h.count*sizeof(Key);
    auto checksum=hashBytes(r.keys.data(),bytes,hashBytes(&h,sizeof(h)));
    out.write(reinterpret_cast<const char*>(&h),sizeof(h));
    out.write(reinterpret_cast<const char*>(r.keys.data()),bytes);
    out.write(reinterpret_cast<const char*>(&checksum),sizeof(checksum));
    out.close();
    std::filesystem::rename(temp,path);
    cleanup.path.clear();
}

std::filesystem::path oldFile(const Track& track,const std::filesystem::path& folder) {
    if(track.spa()) return folder/"spa-francorchamps.ghost";
    return folder/(track.mountain()?"mount-panorama.ghost":"bahia-clara.ghost");
}
// Bind a replay to its owner and car in addition to the road and exact splits.
std::uint64_t tapeHash(RecordKey owner,const LapTimes& times,std::span<const std::byte> keys,std::uint64_t road) {
    auto h=hashBytes(&owner.driver,sizeof(owner.driver),road);
    h=hashBytes(&owner.car,sizeof(owner.car),h);
    // Keep the legacy checksum for dry, unassisted laps, including the
    // optional display-only guide. Other classes have their own checksum.
    unsigned category=unsigned(owner.weather)*2+unsigned(owner.aids.active());
    if(category) h=hashBytes(&category,sizeof(category),h);
    h=hashBytes(&times,sizeof(times),h);
    return hashBytes(keys.data(),keys.size(),h);
}
TapeView encode(const Recording& r,const Track& track,RecordKey owner) {
    if(!valid(r,track,owner.car)) throw std::runtime_error("Fantasma no recuperable");
    auto keys=std::as_bytes(std::span(r.keys));
    auto road=geometry(track);
    return {r.times.lap,road,tapeHash(owner,r.times,keys,road),keys};
}
bool restore(Recording& r,const Track& track,RecordKey owner,RecordBook& db) {
    return db.read(owner,[&](const LapTimes& times,TapeView view) {
        auto stride=keySize(view.format);
        if(!stride || view.geometry!=geometry(track) || view.keys.size()%stride) return false;
        auto count=view.keys.size()/stride;
        if(count<2 || count>maxKeys || tapeHash(owner,times,view.keys,view.geometry)!=view.checksum) return false;
        r.times=times;
        r.keys.resize(count);
        std::memcpy(r.keys.data(),view.keys.data(),view.keys.size());
        expandLegacy(r.keys,stride);
        return valid(r,track,owner.car,view.format);
    });
}
// Exchange only telemetry and the sporting category. Local identifiers,
// wallet information and directory names never leave the profile.
struct PublicHeader {
    std::array<char,8> magic{'A','D','R','I','V','A','L','1'};
    std::uint32_t circuit{},car{},weather{},assisted{},count{},format{TapeView::currentFormat};
    std::uint64_t road{};
    LapTimes times{};
};
static_assert(sizeof(PublicHeader)==40+36*8 && std::is_trivially_copyable_v<Key>);

bool decodeRival(Recording& r,std::span<const std::byte> file,const Track& t,const RecordKey& key) {
    PublicHeader h{};
    if(file.size()<sizeof(h)+8 || file.size()>SharedLap::limit) return false;
    std::memcpy(&h,file.data(),sizeof(h));
    if(h.magic!=PublicHeader{}.magic || h.format!=TapeView::currentFormat ||
       h.circuit!=unsigned(t.id()) || h.circuit!=unsigned(key.circuit) || h.car!=unsigned(key.car) ||
       h.weather!=unsigned(key.weather) || h.assisted!=unsigned(key.aids.active()) ||
       h.count<2 || h.count>maxKeys || h.road!=geometry(t) ||
       file.size()!=sizeof(h)+sizeof(Key)*h.count+8) return false;
    std::uint64_t sum;
    std::memcpy(&sum,file.data()+file.size()-8,8);
    if(sum!=hashBytes(file.data(),file.size()-8)) return false;
    r.times=h.times;
    r.keys.resize(h.count);
    std::memcpy(r.keys.data(),file.data()+sizeof(h),h.count*sizeof(Key));
    if(!valid(r,t,key.car)) return false;
    for(auto n:h.times.corners) if(!(n>=0 && n<h.times.lap)) return false;
    // Reject teleports, a rescaled clock, impossible wheel positions,
    // an unrelated centreline, and sustained cuts. Never use client splits
    // to rank a lap independently of its actual trajectory.
    int outside=0;
    for(unsigned i=0;i<h.count;++i) {
        auto& k=r.keys[i];
        if(i+1<h.count && std::abs(k.seconds-float(i)/TimeTrial::sampleRate)>.00015f) return false;
        if(k.distance< -t.length() || k.distance>t.length() || std::abs(k.speed)>111 ||
           std::abs(k.lateral)>111 || std::abs(k.pitch)>2 || std::abs(k.roll)>2 || std::abs(k.steer)>1.2f)
            return false;
        if(i) {
            auto& a=r.keys[i-1];
            float d=simd_distance(V2{a.x,a.z},V2{k.x,k.z});
            float dtKey=k.seconds-a.seconds;
            if(d>111.f*dtKey+.05f || std::abs(k.distance-a.distance)>1.42f) return false;
            if(std::abs(d-std::hypot(k.speed,k.lateral)*dtKey)>.12f) return false;
        }
        auto patch=t.project({k.x,k.z},int(std::max(0.f,k.distance)/t.spacing()));
        if(std::abs(std::remainder(k.distance-patch.road.distance,t.length()))>.56f) return false;
        if(std::abs(patch.offset)>patch.road.width+Track::kerbWidth+tireOverlap+Vehicle::halfAxle) {
            auto pose=k.unpack();
            for(auto& wheel:pose.wheels) wheel.surface=Surface::grass;
            if(beyondTrackLimits(t,patch.road.distance,pose)) {
                if(++outside>int(TimeTrial::sampleRate)/4) return false;
            } else outside=0;
        } else outside=0;
    }
    auto gates=t.sectors();
    double first=r.timeAt(gates[0]),second=r.timeAt(gates[1]);
    if(std::abs(first-h.times.sectors[0])>.025 || std::abs(second-first-h.times.sectors[1])>.025) return false;
    auto turns=t.turns();
    for(unsigned i=0;i<turns.size();++i) {
        float apex=turns[i].apex;
        float a=std::max(apex-65.f,.5f*(apex+(i?turns[i-1].apex:0.f)));
        float b=std::min(apex+55.f,.5f*(apex+(i+1<turns.size()?turns[i+1].apex:t.length())));
        if(std::abs(r.timeAt(b)-r.timeAt(a)-h.times.corners[i])>.05) return false;
    }
    return true;
}

std::vector<std::byte> publicRecording(const Track& t,RecordKey owner,const Recording& r) {
    PublicHeader h;
    h.circuit=unsigned(t.id());
    h.car=unsigned(owner.car);
    h.weather=unsigned(owner.weather);
    h.assisted=owner.aids.active();
    h.count=unsigned(r.keys.size());
    h.road=geometry(t);
    h.times=r.times;
    auto bytes=r.keys.size()*sizeof(Key);
    if(sizeof(h)+bytes+8>SharedLap::limit) throw std::invalid_argument("Vuelta demasiado larga");
    std::vector<std::byte> out(sizeof(h)+bytes+8);
    std::memcpy(out.data(),&h,sizeof(h));
    std::memcpy(out.data()+sizeof(h),r.keys.data(),bytes);
    auto sum=hashBytes(out.data(),out.size()-8);
    std::memcpy(out.data()+out.size()-8,&sum,8);
    return out;
}
}
std::vector<std::byte> TimeTrial::share(const Track& t,RecordBook& db,RecordKey owner) {
    Recording r;
    if(t.id()!=owner.circuit || !restore(r,t,owner,db))
        throw std::invalid_argument("Completa una vuelta válida en esta categoría");
    return publicRecording(t,owner,r);
}
double TimeTrial::inspect(std::span<const std::byte> file,const Track& t,RecordKey key) {
    Recording r;
    return decodeRival(r,file,t,key)?r.times.lap:0.;
}

void TimeTrial::importLegacy(const Track& track,const std::filesystem::path& folder,RecordBook& db) {
    auto path=oldFile(track,folder);
    if(folder.empty() || !std::filesystem::is_regular_file(path) || db.imported(track.id())) return;
    Recording old;
    if(!load(old,track,path)) return;
    RecordKey owner{1,Car::bruma,track.id()};
    LapResult lap{old.times,0};
    struct stat info{};
    if(stat(path.c_str(),&info)==0) lap.date=info.st_mtime;
    db.save(owner,std::span(&lap,1),encode(old,track,owner),true);
}

struct TimeTrial::State {
    const Track& track;
    std::filesystem::path file;
    RecordKey owner;
    std::vector<LapResult> batch,pending;
    std::optional<RunInputs> inputs;
    std::array<Recording,6> tapes;
    static constexpr int visitor=5; // never eligible for local saves or rewards
    std::array<char,2*RecordBook::nameLimit+1> opponent{};
    bool instructor{};
    Recording incoming; // allocated by the writer only after a competing record
    std::future<LapReceipt> writer;
    AwardReceipt receipt;
    unsigned writingLap{},rewardLap{};
    int writing{-1};
    RecordStatus storage{RecordStatus::memory};
    int current{},best{-1},last{-1},prior{-1},priorBest{-1},winding{};
    std::array<float,maxCorners> entry{},exit{};
    std::array<float,3> splits;
    TrialPhase phase{TrialPhase::approach};
    TrialInvalid invalid{};
    Event event{};
    unsigned outsideTicks{};
    unsigned lap{},sector{},corner{},sample{},lastNumber{};
    float previous{},furthest{};
    double elapsed{},turnStart{},turnEnd{},lastSplit{};
    bool improved{},dirty{};

    State(const Track& t,std::filesystem::path folder,DriverID driver,Car model,Weather weather,DrivingAids aids)
        :track(t),owner{driver,model,t.id(),weather,aids},splits(t.sectors()) {
        auto turns=t.turns();
        if(turns.size()>maxCorners) throw std::runtime_error("Demasiadas curvas");
        for(unsigned i=0;i<turns.size();++i) {
            float s=turns[i].apex;
            float left=i?turns[i-1].apex:0;
            float right=i+1<turns.size()?turns[i+1].apex:t.length();
            entry[i]=std::max(s-65.f,(left+s)*.5f);
            exit[i]=std::min(s+55.f,(s+right)*.5f);
        }
        for(unsigned i=0;i<(folder.empty()?4u:5u);++i) tapes[i].keys.reserve(maxKeys);
        if(!folder.empty()) {
            file=driver?folder:oldFile(t,folder);
            bool found=false;
            if(driver) {
                batch.reserve(2);
                pending.reserve(2);
                try {
                    RecordBook db(folder);
                    found=restore(tapes[2],track,owner,db);
                    if(!found && db.history(owner,0,0).total) storage=RecordStatus::failed;
                } catch(const std::exception& ex) {onError(ex);}
            } else {
                // Keep the original name reserved for the first dry Bruma.
                if(model!=Car::bruma || weather!=Weather::dry || aids.active())
                    file.replace_extension(std::to_string(unsigned(model))+"."+std::to_string(unsigned(weather))+
                                           (aids.active()?".assisted.ghost":".ghost"));
                found=load(tapes[2],t,file,model);
            }
            if(found) {
                best=2;
                storage=RecordStatus::saved;
            } else tapes[2].clear();
        }
    }
    void teach() {
        // A real, isolated drive on the same course and water film.
        // Its tape has no profile, database, finish ID or award and is
        // used only until the player sets a faster personal reference.
        const auto goal=objective(event);
        if(owner.car!=goal.car || owner.circuit!=goal.circuit || owner.weather!=goal.weather) return;
        State lesson(track,{},0,owner.car,owner.weather,owner.aids);
        bool first=true;
        auto observe=[&](const Vehicle& car) {
            auto d=car.contact().road.distance;
            if(first) {
                lesson.reset(d,TrialPhase::approach);
                first=false;
            } else {
                if(car.state().impact>.1f || beyondTrackLimits(track,d,car.state())) return false;
                lesson.advance(d,car.previous(),car.state());
                if(event.kind==EventKind::exercise && lesson.phase==TrialPhase::timed && !lesson.winding)
                    lesson.tapes[lesson.current].checkpoint(track,car);
            }
            return lesson.phase!=TrialPhase::invalid && lesson.last<0;
        };
        auto ticks=unsigned(FixedClock::hz*(goal.target+15));
        if(event.kind==EventKind::exercise || (event.kind==EventKind::school &&
           (best<0 || goal.grade(tapes[best].times.lap)==Medal::none))) {
            // The first lesson is paced for someone learning the course.
            Vehicle car(track,owner.car);
            car.setWeather(owner.weather);
            car.setAids(owner.aids);
            car.reset(-43.f);
            RacingLine path(track);
            for(unsigned i=0;observe(car) && i<ticks;++i) {
                float lead=7.f+.63f*car.state().speed;
                float offset=.82f*path.at(car.contact().road.distance+lead).offset;
                car.step(car.benchmarkInput(1.f,offset));
            }
        } else {
            // Once licensed, offer the quicker instructor. Personal bests
            // still replace a slower guide, and previous/hidden always win.
            unsigned level=event.kind==EventKind::challenge?2:1;
            Race::demonstrate(track,owner.car,owner.weather,owner.aids,level,-43.f,ticks,observe);
        }
        if(lesson.last>=0 && goal.grade(lesson.tapes[lesson.last].times.lap)!=Medal::none) {
            tapes[visitor]=std::move(lesson.tapes[lesson.last]);
            instructor=true;
        }
    }
    void onError(const std::exception& ex) {
        storage=RecordStatus::failed;
        std::fprintf(stderr,"No se pudo acceder a los tiempos (%s)\n",ex.what());
    }
    void committed(LapReceipt total,unsigned number) {
        // A delayed batch may contain older laps. Only the latest crossing
        // gets a HUD receipt. The career already includes the full batch.
        if(total.reward.credits) {
            rewardLap=number;
            receipt={total.latest,total.reputationAfter};
        }
        // A new lap can finish while the writer reads a competing ghost.
        // Keep any faster local recording queued for its own transaction.
        if(!total.installed && total.best && best>=0 && total.best<=tapes[best].times.lap)
            improved=false;
        if(!incoming.keys.empty() && (best<0 || incoming.times.lap<=tapes[best].times.lap)) {
            // The writer has returned. Its old slot is free unless still
            // needed for a completed-lap review. Swap, never copy, the keys.
            int slot=0;
            while(slot==current || slot==last || slot==prior || slot==priorBest) ++slot;
            std::swap(tapes[slot],incoming);
            best=slot;
            dirty=improved=false;
        }
        batch.clear();
        storage=RecordStatus::saved;
    }
    // Only immutable tapes and the active batch are borrowed by the job.
    // A delayed write may coalesce several personal bests, never lap times.
    void serviceWriter(bool closing=false) {
        if(writer.valid()) {
            if(!closing && writer.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
            try {
                committed(writer.get(),writingLap);
            } catch(const std::exception& ex) {
                dirty|=writing>=0;
                onError(ex);
            }
            writing=-1;
        }
        if(!dirty && pending.empty() && (!closing || batch.empty())) return;
        if(!closing && storage==RecordStatus::failed && pending.empty()) return;
        if(batch.empty()) batch.swap(pending);
        else if(!pending.empty()) {
            batch.insert(batch.end(),pending.begin(),pending.end());
            pending.clear();
        }
        const int slot=dirty?best:-1;
        dirty=false;
        const double expected=best>=0?tapes[best].times.lap:0.;
        auto commit=[this,slot,expected]{
            if(owner.driver) {
                auto tape=slot>=0?encode(tapes[slot],track,owner):TapeView{};
                RecordBook db(file);
                auto result=db.saveWithReceipt(owner,batch,tape);
                incoming.clear();
                if(!result.installed && result.best && (slot>=0 || result.best<expected)) {
                    // Read outside the write transaction, including on a
                    // tie. A failed refresh cannot undo or retry the award.
                    try {
                        incoming.keys.reserve(maxKeys);
                        if(!restore(incoming,track,owner,db) || incoming.times.lap>result.best)
                            incoming.clear();
                    } catch(const std::exception& ex) {
                        incoming.clear();
                        std::fprintf(stderr,"Fantasma actualizado no disponible (%s)\n",ex.what());
                    }
                }
                return result;
            }
            if(slot>=0) save(tapes[slot],track,file,owner.car);
            return LapReceipt{};
        };
        try {
            if(closing) {
                committed(commit(),lastNumber);
            } else {
                writer=assetJob(commit,QOS_CLASS_UTILITY);
                writing=slot;
                writingLap=lastNumber;
                storage=RecordStatus::saving;
            }
        } catch(const std::exception& ex) {
            dirty=slot>=0;
            onError(ex);
        }
    }
    ~State() { serviceWriter(true); }
    void reset(float d,TrialPhase p,TrialInvalid reason=TrialInvalid::none) {
        phase=p;
        invalid=reason;
        outsideTicks=0;
        previous=d;
        sector=corner=sample=0;
        winding=0;
        elapsed=turnStart=turnEnd=lastSplit=0;
        furthest=0;
        improved=false;
        tapes[current].clear();
    }
    void recover(float d) {
        if(phase==TrialPhase::approach) reset(d,TrialPhase::approach);
        else reset(d,TrialPhase::invalid,TrialInvalid::recovery);
    }
    void begin(const Pose& pose) {
        reset(0,TrialPhase::timed);
        ++lap;
        sample=1;
        tapes[current].append(0,0,pose);
    }
    void finish(double t,const Pose& pose) {
        auto& r=tapes[current];
        r.times.lap=t;
        r.times.sectors[2]=t-lastSplit;
        r.append(t,track.length(),pose);
        prior=last;
        priorBest=best;
        last=current;
        lastNumber=lap;
        bool record=best<0 || t<tapes[best].times.lap;
        if(record) best=last;
        if(!file.empty() && (record || owner.driver)) {
            if(owner.driver) {
                auto now=std::chrono::system_clock::now().time_since_epoch();
                pending.push_back({r.times,std::chrono::duration_cast<std::chrono::seconds>(now).count(),newFinishId(),event,
                                   inputs?inputs->snapshot():nullptr});
            }
            dirty|=record;
            serviceWriter();
        }
        // Keep the comparison pair, prior best and any independent disk
        // reader alive without copying the recording at the finish line.
        current=0;
        while(current==last || current==prior || current==priorBest || current==writing || current==best) ++current;
        begin(pose);
        improved=best==last;
    }

    void advance(float d,const Pose& a,const Pose& b) {
        if(writer.valid()) serviceWriter();
        const float length=track.length();
        if(!(d>=0 && d<=length) || b.damage.wrecked()) {
            reset(0,TrialPhase::invalid,TrialInvalid::discontinuity);
            return;
        }
        if(d==length) d=0;
        double delta=double(d)-previous;
        int cross=delta < -.5*length ? 1 : delta > .5*length ? -1 : 0;
        delta+=cross*double(length);
        float old=previous;
        previous=d;
        // Reject discontinuities, e.g. a teleport that bypassed recover().
        if(std::abs(delta)>2.) {
            reset(d,TrialPhase::invalid,TrialInvalid::discontinuity);
            return;
        }
        if(phase==TrialPhase::timed) {
            if(!beyondTrackLimits(track,d,b)) outsideTicks=0;
            else if(++outsideTicks>=FixedClock::hz/4)
                reset(d,TrialPhase::invalid,TrialInvalid::limits);
        }
        // If the grace period ends on the finish tick, discard this lap
        // and still let the same crossing start the next one.
        if(phase!=TrialPhase::timed) {
            if(cross==1) {
                double fraction=std::clamp(1.-d/delta,0.,1.);
                begin(interpolate(a,b,float(fraction)));
                elapsed=(1.-fraction)*dt;
                previous=d;
                furthest=d;
            }
            return;
        }

        double from=winding*double(length)+old;
        winding+=cross;
        double to=winding*double(length)+d;
        double next=elapsed+dt;
        auto at=[&](float marker){return elapsed+dt*std::clamp((marker-from)/delta,0.,1.);};
        bool finishing=cross>0 && winding==1;
        double end=finishing?at(length):next;
        if(end>TimeTrial::limitSeconds) {
            reset(d,TrialPhase::invalid,TrialInvalid::timeout);
            return;
        }
        furthest=std::max(furthest,float(to));
        auto& r=tapes[current];
        if(delta>0) {
            if(sector<2 && from<splits[sector] && to>=splits[sector]) {
                double t=at(splits[sector]);
                r.times.sectors[sector++]=t-lastSplit;
                lastSplit=t;
            }
            // An exit and the next entry may share a station in the Esses.
            while(corner<track.turns().size()) {
                if(turnStart==0 && from<entry[corner] && to>=entry[corner]) turnStart=at(entry[corner]);
                if(to<exit[corner]) break;
                turnEnd=at(exit[corner]);
                r.times.corners[corner++]=turnEnd-turnStart;
                turnStart=0;
            }
        }
        if(double(sample)/sampleRate<end || (!finishing && double(sample)/sampleRate<=end)) {
            double t=double(sample++)/sampleRate;
            double fraction=std::clamp((t-elapsed)/dt,0.,1.);
            r.append(t,float(from+delta*fraction),interpolate(a,b,float(fraction)));
        }
        if(finishing) {
            if(sector!=2 || corner!=track.turns().size() || end<=length/120.) {
                reset(d,TrialPhase::invalid,TrialInvalid::incomplete);
                return;
            }
            finish(end,interpolate(a,b,float((end-elapsed)/dt)));
            elapsed=next-end;
            previous=d;
            furthest=d;
        } else elapsed=next;
    }

    TrialView view(GhostMode mode,bool completed=false) const {
        completed=completed && last>=0;
        int active=completed?last:current;
        int previousLap=completed?prior:last;
        int record=completed?priorBest:best;
        TrialView out{};
        out.mode=mode;
        out.storage=storage;
        out.completed=completed;
        // A cancelled lap keeps the last valid replay. Crossing after the
        // cancellation must not announce the older lap as newly saved.
        out.justFinished=!completed && phase==TrialPhase::timed && last>=0 && lap==lastNumber+1;
        if(out.justFinished && rewardLap==lastNumber) {
            out.reward=receipt.reward;
            out.reputationAfter=receipt.reputationAfter;
            out.rewardLap=rewardLap;
        }
        out.phase=completed?TrialPhase::timed:phase;
        if(!completed) out.invalid=invalid;
        out.distance=completed?track.length():previous;
        out.toLine=track.length()-out.distance;
        out.lap=completed?lastNumber:lap;
        out.sector=completed?2:sector;
        out.elapsed=completed?tapes[last].times.lap:elapsed;
        out.sectorTimes=tapes[active].times.sectors;
        out.corners=tapes[active].times.corners;
        out.improved=completed?(best==last):improved;
        out.corner=completed?unsigned(track.turns().size()):corner;
        out.cornerAge=completed?0:elapsed-turnEnd;
        out.splitAge=completed?0:elapsed-lastSplit;
        if(out.corner>0) out.cornerTime=out.corners[out.corner-1];
        if(record>=0) {
            out.best=tapes[record].times.lap;
            out.bestTimes=tapes[record].times.sectors;
            out.bestCorners=tapes[record].times.corners;
        }
        if(previousLap>=0) {
            out.last=tapes[previousLap].times.lap;
            out.lastTimes=tapes[previousLap].times.sectors;
            out.lastCorners=tapes[previousLap].times.corners;
        }
        int reference=mode==GhostMode::best?record:previousLap;
        bool guide=instructor && (record<0 || tapes[visitor].times.lap<tapes[record].times.lap);
        if(mode==GhostMode::best && (opponent[0] || guide)) {
            reference=visitor;
            out.instructor=guide;
            out.rival=opponent;
            out.bestTimes=tapes[visitor].times.sectors;
            out.bestCorners=tapes[visitor].times.corners;
        }
        double progress=winding*double(track.length())+previous;
        out.wrongWay=!completed && phase==TrialPhase::timed && furthest-progress>13;
        if(reference>=0) {
            auto& r=tapes[reference];
            out.reference=r.times.lap;
            out.referenceTimes=r.times.sectors;
            if(out.phase==TrialPhase::timed) {
                out.delta=completed?out.elapsed-out.reference:elapsed-r.timeAt(float(std::max(0.,progress)));
                if(out.corner>0) out.cornerDelta=out.cornerTime-r.times.corners[out.corner-1];
                if(!completed) r.replay(out,elapsed);
                if(!completed && !out.wrongWay && mode!=GhostMode::hidden &&
                   (owner.aids.line || event.kind==EventKind::school)) {
                    if(corner && out.cornerAge>.03 && out.cornerAge<4.25) {
                        unsigned i=corner-1;
                        auto turn=[&](const Recording& lapData) {
                            return lapData.cornerSample(track,i,entry[i],exit[i]);
                        };
                        out.debrief=Advice::compare(turn(tapes[active]),turn(r));
                    }
                    auto turns=track.turns();
                    for(unsigned i=corner;i<turns.size() && turns[i].apex-previous<370.f;++i) {
                        float apex=turns[i].apex;
                        if(apex<=previous) continue;
                        float from=std::max(i?turns[i-1].apex:0.f,apex-250.f);
                        float brake=r.brakingPoint(from,apex);
                        if(brake>=0 && brake-previous>=-6 && brake-previous<=145.f) {
                            out.brakeTurn=i+1;
                            out.brakeIn=std::max(0.f,brake-previous);
                            break;
                        }
                    }
                }
                // Play the part around the apex once, at original speed. Stay
                // inside both recordings, even with very different lap times.
                if(!completed && !out.wrongWay && mode!=GhostMode::hidden &&
                   out.corner>0 && out.cornerAge>=0 && out.cornerAge<3.25) {
                    unsigned i=out.corner-1;
                    double common=std::min(out.cornerTime,r.times.corners[i]);
                    if(out.cornerAge<common) {
                        auto& inset=out.inset.emplace();
                        const auto& tape=tapes[active];
                        double start=tape.timeAt(entry[i]);
                        double apex=tape.timeAt(track.turns()[i].apex)-start;
                        inset.duration=std::min(3.25,common);
                        inset.offset=std::clamp(apex-.465*inset.duration,0.,common-inset.duration)+out.cornerAge;
                        float station{};
                        inset.car=tape.poseAt(start+inset.offset,station);
                        inset.ghost=r.poseAt(r.timeAt(entry[i])+inset.offset,station);
                    }
                }
            }
        }
        return out;
    }
};

TimeTrial::TimeTrial(const Track& t,bool enabled,std::filesystem::path folder,DriverID driver,Car model,
                     Weather weather,DrivingAids aids,Event event) {
    if(enabled) {
        state_=std::make_unique<State>(t,std::move(folder),driver,model,weather,aids);
        state_->event=event;
        if((event.kind==EventKind::school && event.round<lessons.size()) ||
           (event.kind==EventKind::exercise && event.round<exercises.size()) ||
           (event.kind==EventKind::challenge && event.round<challenges.size()) ||
           event.kind==EventKind::weekly) state_->teach();
    }
}
TimeTrial::~TimeTrial()=default;
bool TimeTrial::challenge(const SharedLap& rival) {
    if(!state_ || !RecordBook::validName(rival.name)) return false;
    Recording guest;
    if(!decodeRival(guest,rival.file,state_->track,state_->owner)) return false;
    state_->instructor=false;
    state_->tapes[State::visitor]=std::move(guest);
    std::snprintf(state_->opponent.data(),state_->opponent.size(),"%s",rival.name.c_str());
    return true;
}
void TimeTrial::flush(){ if(state_) state_->serviceWriter(true); }
std::vector<std::byte> TimeTrial::verify(const Track& road,RecordKey key,std::span<const std::byte> inputs) {
    if(key.circuit!=road.id() || unsigned(key.car)>=cars.size() || unsigned(key.weather)>unsigned(Weather::storm))
        return {};
    // Use exactly the live clocks, cuts, damage and drivetrain. No disk,
    // profile, guide or career is involved in a server replay.
    std::optional<Vehicle> car;
    std::optional<State> run;
    auto begin=[&](DrivingAids aids,Transmission box) {
        car.emplace(road,key.car);
        car->setSetup({.transmission=box});
        car->setWeather(key.weather);
        car->setAids(aids);
        car->reset(RunInputs::start);
        run.emplace(road,std::filesystem::path{},0,key.car,key.weather,aids);
        run->reset(car->contact().road.distance,TrialPhase::approach);
    };
    auto step=[&](Controls c,bool recover,bool last) {
        if(recover) {
            car->recover(car->contact().road.distance);
            run->recover(car->contact().road.distance);
        }
        int finished=run->last;
        car->step(c);
        if(car->state().damage.wrecked() || car->state().stranded(key.car)) return false;
        run->advance(car->contact().road.distance,car->previous(),car->state());
        // Extra input after a valid lap, a cut, a short lap or a run that
        // ends on the opening line cannot submit a previous lap as this one.
        return !last || (run->last>=0 && run->last!=finished);
    };
    if(!RunInputs::replay(inputs,key,begin,step)) return {};
    return publicRecording(road,key,run->tapes[run->last]);
}
void TimeTrial::start(float d) {
    if(!state_) return;
    state_->inputs.reset();
    state_->reset(d,TrialPhase::approach);
}
void TimeTrial::start(const Vehicle& car,float grid) {
    start(car.contact().road.distance);
    if(state_ && state_->owner.driver && !state_->file.empty() && grid==RunInputs::start &&
       car.setup()==car.setup().stock())
        state_->inputs.emplace(state_->owner,car.setup().transmission);
}
void TimeTrial::recover(float d) {
    if(!state_) return;
    if(state_->inputs) state_->inputs->recover();
    state_->recover(d);
}
void TimeTrial::advance(float d,const Pose& a,const Pose& b) {
    if(state_) state_->advance(d,a,b);
}
void TimeTrial::advance(const Vehicle& car,Controls input) {
    if(!state_) return;
    auto& s=*state_;
    if(s.inputs) s.inputs->append(input);
    s.advance(car.contact().road.distance,car.previous(),car.state());
    if(s.phase==TrialPhase::timed && !s.winding) s.tapes[s.current].checkpoint(s.track,car);
}
unsigned TimeTrial::lap() const { return state_?state_->lap:0; }
TrialView TimeTrial::read(GhostMode mode,bool completed) const {
    return state_?state_->view(mode,completed):TrialView{};
}
std::optional<DrillPlan> TimeTrial::rehearse(GhostMode mode,bool completed,unsigned turn) const {
    if(!state_ || !turn) return {};
    const auto& s=*state_;
    bool exercise=s.event.kind==EventKind::exercise;
    auto view=s.view(mode,completed);
    if(exercise) {
        if(completed || !s.instructor || s.event.round>=exercises.size() ||
           turn!=exercises[s.event.round].turn || turn>s.track.turns().size()) return {};
    } else if(view.completed!=completed || turn>view.corner || view.phase!=TrialPhase::timed) return {};
    const auto& run=s.tapes[exercise?State::visitor:completed?s.last:s.current];
    const bool best=mode==GhostMode::best;
    int other=best?(completed?s.priorBest:s.best):(completed?s.prior:s.last);
    if(view.external()) other=State::visitor;
    if(mode==GhostMode::hidden) other=-1;
    if(exercise) other=State::visitor;
    const auto& ref=other>=0?s.tapes[other]:run;
    unsigned i=turn-1;
    DrillPlan plan;
    plan.source=other<0?Tutor::local:view.instructor?Tutor::instructor:
                view.rival[0]?Tutor::rival:best?Tutor::record:Tutor::previous;
    if(exercise) {
        plan.source=Tutor::instructor;
        plan.exercise=s.event;
    }
    plan.turn=turn;
    plan.entry=s.entry[i];
    plan.apex=s.track.turns()[i].apex;
    plan.exit=s.exit[i];
    plan.target=ref.cornerSample(s.track,i,plan.entry,plan.exit);
    if(!(plan.target.duration>0)) return {};
    // Aim for two seconds of driving before the earlier braking mark.
    auto own=run.cornerSample(s.track,i,plan.entry,plan.exit);
    float first=std::min(plan.entry,plan.apex-std::max(own.brakeBefore,plan.target.brakeBefore));
    double lead=run.timeAt(first)-2.05;
    double nearest=std::numeric_limits<double>::max();
    for(auto& saved:run.checkpoints[i]) {
        if(!saved || saved->contact().road.distance>=plan.entry) continue;
        double start=run.timeAt(saved->contact().road.distance);
        double cost=std::abs(start-lead)+(start>lead+1.05?2.:0.);
        if(cost<nearest) {plan.start=saved;nearest=cost;}
    }
    if(!plan.start) return {};
    if(exercise) {
        auto path=std::make_shared<ExercisePath>();
        path->first=plan.start->contact().road.distance;
        path->brake=plan.target.brakeBefore>=0?plan.apex-plan.target.brakeBefore:-1000.f;
        path->apex=plan.apex;
        path->exit=plan.exit;
        for(unsigned n=0;n<path->samples.size();++n) {
            float at=std::lerp(path->first,path->exit,float(n)/(path->samples.size()-1));
            auto road=s.track.at(at);
            float station{};
            auto p=ref.poseAt(ref.timeAt(at),station);
            path->samples[n]={simd_dot(p.position-road.point,rightOf(road.forward)),p.kmh()};
        }
        plan.path=std::move(path);
    }
    double zero=ref.timeAt(plan.entry);
    for(unsigned n=0;n<plan.trace.size();++n) {
        float at=std::lerp(plan.entry,plan.exit,float(n)/(plan.trace.size()-1));
        double t=ref.timeAt(at);
        float d{};
        auto p=ref.poseAt(t,d);
        auto road=s.track.at(at);
        plan.trace[n]={float(t-zero),p.kmh(),simd_dot(p.position-road.point,rightOf(road.forward)),p.throttle,p.brake};
    }
    // Limit the resampled visual ghost even on a lap with a lengthy stop.
    unsigned count=1+unsigned(std::ceil(std::min(plan.target.duration,45.)*DrillPlan::hz));
    plan.ghost.resize(count);
    for(unsigned n=0;n<count;++n) {
        auto& k=plan.ghost[n];
        k.pose=ref.poseAt(zero+std::min(plan.target.duration,double(n)/DrillPlan::hz),k.station);
    }
    return plan;
}
std::optional<TurnReplay> TimeTrial::review(GhostMode mode,bool completed,unsigned turn,double position,bool telemetry) const {
    if(!state_ || !turn || !(position>=0 && std::isfinite(position))) return {};
    const auto& s=*state_;
    TurnReplay result{};
    auto& timing=result.timing;
    timing=s.view(mode,completed);
    timing.justFinished=false;
    timing.reward={};
    timing.rewardLap=0;
    timing.reputationAfter.reset();
    if(timing.completed!=completed || turn>timing.corner || timing.phase!=TrialPhase::timed) return {};
    const auto& run=s.tapes[completed?s.last:s.current];
    int other=mode==GhostMode::best?(completed?s.priorBest:s.best):(completed?s.prior:s.last);
    if(timing.external()) other=State::visitor;
    const auto index=turn-1;
    auto& clip=result.clip;
    clip.turn=turn;
    auto sampleTurn=[&](const Recording& lap) {
        return lap.cornerSample(s.track,index,s.entry[index],s.exit[index]);
    };
    clip.advice=Advice::compare(sampleTurn(run),other>=0?sampleTurn(s.tapes[other]):TurnSample{});
    double entry=run.timeAt(s.entry[index]);
    clip.turnTime=run.times.corners[index];
    clip.leadIn=std::min(1.6,entry);
    double start=entry-clip.leadIn;
    clip.duration=std::min(double(run.keys.back().seconds),entry+clip.turnTime+1.2)-start;
    if(!(clip.duration>0)) return {};
    clip.position=std::fmod(position,clip.duration);
    timing.elapsed=start+clip.position;
    timing.hasGhost=false;
    timing.inset.reset();
    timing.wrongWay=false;
    result.car=run.poseAt(timing.elapsed,timing.distance);
    result.trail=run.trailAt(timing.elapsed,s.track,s.owner.weather);
    const auto microphone=Trackside::at(s.track.at(s.track.turns()[index].apex));
    clip.sound=microphone.listen(timing.elapsed,1./sampleRate,[&](double t) {
        float station{};
        return run.poseAt(t,station);
    });
    timing.toLine=s.track.length()-timing.distance;
    timing.sector=timing.distance<s.splits[0]?0:timing.distance<s.splits[1]?1:2;
    timing.corner=turn;
    timing.cornerTime=clip.turnTime;
    timing.delta=0;
    timing.cornerDelta=0;
    if(other>=0) {
        const auto& comparison=s.tapes[other];
        double refEntry=comparison.timeAt(s.entry[index]);
        clip.comparison=comparison.times.corners[index];
        double offset=clip.position-clip.leadIn;
        comparison.replay(timing,refEntry+offset);
        // Compare the same track position, relative to the local entry.
        double atStation=comparison.timeAt(timing.distance);
        float station{};
        clip.referenceKmh=comparison.poseAt(atStation,station).kmh();
        timing.delta=timing.elapsed-atStation;
        timing.cornerDelta=clip.turnTime-clip.comparison;
        clip.delta=offset-(atStation-refEntry);
        if(offset>=clip.turnTime) clip.delta=clip.turnTime-clip.comparison;
    }
    if(telemetry) {
        auto& trace=clip.trace.emplace();
        trace.start=s.entry[index];
        trace.length=s.exit[index]-trace.start;
        trace.apex=s.track.turns()[index].apex;
        const Recording* ref=other>=0?&s.tapes[other]:nullptr;
        const double zero=ref?ref->timeAt(trace.start):0.;
        const double atApex=run.timeAt(trace.apex);
        float stationAtApex{};
        trace.apexKmh=run.poseAt(atApex,stationAtApex).kmh();
        if(ref) {
            double previousApex=ref->timeAt(trace.apex);
            trace.referenceApexKmh=ref->poseAt(previousApex,stationAtApex).kmh();
            trace.apexGap=(atApex-entry)-(previousApex-zero);
        }
        for(unsigned k=0;k<TurnTrace::count;++k) {
            float d=std::lerp(trace.start,s.exit[index],float(k)/(TurnTrace::count-1));
            auto road=s.track.at(d);
            auto sample=[&](const Recording& tape,double time) {
                float station{};
                auto p=tape.poseAt(time,station);
                return TurnTrace::Point{p.kmh(),p.throttle,p.brake,
                    simd_dot(p.position-road.point,rightOf(road.forward))};
            };
            double ownTime=run.timeAt(d);
            trace.lap[k]=sample(run,ownTime);
            if(ref) {
                double refTime=ref->timeAt(d);
                trace.reference[k]=sample(*ref,refTime);
                trace.gap[k]=float((ownTime-entry)-(refTime-zero));
            }
        }
        if(ref) trace.gap.back()=float(timing.cornerDelta);
    }
    return result;
}
TrialView blendTrial(const TrialView& a,const TrialView& b,float fraction) {
    if(a.lap!=b.lap || a.phase!=b.phase || a.mode!=b.mode || a.reference!=b.reference ||
       a.improved!=b.improved) return b;
    auto result=b;
    if(a.corner==b.corner && a.inset && b.inset) {
        result.inset->car=betweenKeys(a.inset->car,b.inset->car,fraction);
        result.inset->ghost=betweenKeys(a.inset->ghost,b.inset->ghost,fraction);
        result.inset->offset=std::lerp(a.inset->offset,b.inset->offset,double(fraction));
        result.cornerAge=std::lerp(a.cornerAge,b.cornerAge,double(fraction));
    }
    result.elapsed=std::lerp(a.elapsed,b.elapsed,double(fraction));
    result.delta=std::lerp(a.delta,b.delta,double(fraction));
    if(a.hasGhost && b.hasGhost) {
        result.ghost=betweenKeys(a.ghost,b.ghost,fraction);
        result.ghostDistance=std::lerp(a.ghostDistance,b.ghostDistance,fraction);
    }
    return result;
}
}
