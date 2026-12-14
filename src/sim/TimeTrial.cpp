#include "TimeTrial.hpp"
#include "core/Jobs.hpp"
#include <bit>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <fstream>
#include <limits>
#include <unistd.h>
#include <sys/stat.h>

namespace autodromo {
namespace {
constexpr unsigned maxKeys=TimeTrial::limitSeconds*TimeTrial::sampleRate+2;
constexpr unsigned maxCorners=CornerTimes{}.size();
constexpr double dt=FixedClock::period;
static_assert(FixedClock::hz%TimeTrial::sampleRate==0);
static_assert(std::endian::native==std::endian::little);

struct Key {
    float seconds,distance,peak;
    float x,y,z,heading,roadPitch,roadRoll,speed,heave,pitch,roll,steer,brake;
    std::array<float,4> angle,lift,spin;
    std::array<float,2> frontSteer;
    float yawRate,lateral,throttle,rpm,gear;
    float slip,impact,pan,cut;
    // Integers up to 21 bits are exactly representable in a binary32 key.
    // Per wheel: 3 bits of surface, 8 of slip, 10 of normal load (16 N).
    std::array<float,4> contact;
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
        p.slip=slip; p.impact=impact; p.impactPan=pan; p.torqueCut=cut>0;
        for(unsigned i=0;i<4;++i) {
            auto packed=unsigned(contact[i]);
            p.wheels[i].surface=Surface(packed&7);
            p.wheels[i].slip=((packed>>3)&255)/255.f;
            p.wheels[i].load=(packed>>11)*16.f;
            p.wheels[i].angle=angle[i];
            p.wheels[i].lift=lift[i];
            p.wheels[i].speed=spin[i];
            if(i<2) p.wheels[i].steer=frontSteer[i];
        }
        return p;
    }
};
static_assert(sizeof(Key)==42*sizeof(float));

using Times=LapTimes;
struct Recording {
    Times times{};
    std::vector<Key> keys;
    bool hadTrail{};
    void clear() { times={}; keys.clear(); hadTrail=false; }
    void append(double t,float s,const Pose& p) {
        float peak=keys.empty()?s:std::max(keys.back().peak,s);
        Key k{float(t),s,peak,p.position.x,p.height,p.position.y,p.heading,p.roadPitch,p.roadRoll,
              p.speed,p.heave,p.pitch,p.roll,p.steer,p.brake,{},{},{},{},
              p.yawRate,p.lateral,p.throttle,p.rpm,float(p.gear),
              p.slip,p.impact,p.impactPan,float(p.torqueCut),{}};
        for(unsigned i=0;i<4;++i) {
            auto& w=p.wheels[i];
            unsigned load=unsigned(std::clamp(w.load/16+.5f,0.f,1023.f));
            unsigned slip=unsigned(saturate(w.slip)*255+.5f);
            k.contact[i]=float((load<<11)|(slip<<3)|unsigned(w.surface));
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
        auto p=interpolate(a.unpack(),b.unpack(),f);
        p.brake=std::lerp(a.brake,b.brake,f);
        p.throttle=std::lerp(a.throttle,b.throttle,f);
        p.rpm=std::lerp(a.rpm,b.rpm,f);
        p.yawRate=std::lerp(a.yawRate,b.yawRate,f);
        p.lateral=std::lerp(a.lateral,b.lateral,f);
        p.gear=int(f<.5f?a.gear:b.gear);
        station=std::lerp(a.distance,b.distance,f);
        return p;
    }
    TrailSnapshot trailAt(double time,const Track& track) const {
        if(!hadTrail) return {};
        TireTrail trail;
        double frame=time*TireTrail::hz;
        for(int i=std::max(0,int(frame)-TireTrail::frames+1);i<=int(frame);++i) {
            float d{};
            auto p=poseAt(double(i)/TireTrail::hz,d);
            trail.push(p,track,int(wrapped(d,track.length())/track.spacing()));
        }
        return trail.snapshot(float(frame-std::floor(frame)));
    }
    void replay(TrialView& out,double time) const {
        if(time<0 || time>times.lap || out.mode==GhostMode::hidden) return;
        out.ghost=poseAt(time,out.ghostDistance);
        out.hasGhost=true;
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
    std::array<char,8> magic{'A','D','G','H','0','0','0','3'};
    std::uint64_t geometry{};
    std::uint32_t circuit{},count{};
    Times times{};
};
static_assert(sizeof(Header)==24+36*8);

bool valid(const Recording& r,const Track& track) {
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
    for(const auto& k:r.keys) {
        for(auto bits:k.contact)
            if(!(bits>=0 && bits<=2097151 && std::floor(bits)==bits && (unsigned(bits)&7)<=4)) return false;
        if(!(k.slip>=0 && k.slip<=1 && k.impact>=0 && k.impact<=1 &&
              std::abs(k.pan)<=1 && (k.cut==0 || k.cut==1))) return false;
        auto values=std::bit_cast<std::array<float,42>>(k);
        for(std::size_t i=0;i<values.size()-k.contact.size();++i)
            if(!(std::abs(values[i])<50000.f)) return false;
        if(k.seconds<=seconds || (seconds>=0 && k.seconds-seconds>.0086f)) return false;
        if(std::abs(k.y)>300 || std::abs(k.speed)>150 || std::abs(k.heave)>1) return false;
        if(k.gear!=std::floor(k.gear) || k.gear< -1 || k.gear>6 || k.gear==0 ||
           k.rpm<0 || k.rpm>9000 || k.throttle<0 || k.throttle>1 || k.brake<0 || k.brake>1) return false;
        auto st=track.at(k.distance);
        if(simd_distance(st.point,V2{k.x,k.z})>st.boundary(1)+st.boundary(-1) ||
            std::abs(st.height-k.y)>2) return false;
        peak=std::max(peak,k.distance);
        if(k.peak!=peak || peak>track.length()) return false;
        seconds=k.seconds;
    }
    return true;
}

bool load(Recording& r,const Track& track,const std::filesystem::path& path) {
    std::ifstream in(path,std::ios::binary);
    Header h{};
    if(!in.read(reinterpret_cast<char*>(&h),sizeof(h)) || h.magic!=Header{}.magic ||
        h.geometry!=geometry(track) || h.circuit!=unsigned(track.id()) ||
        h.count<2 || h.count>maxKeys) return false;
    r.times=h.times;
    r.keys.resize(h.count);
    auto bytes=h.count*sizeof(Key);
    std::uint64_t checksum{};
    if(!in.read(reinterpret_cast<char*>(r.keys.data()),bytes) ||
        !in.read(reinterpret_cast<char*>(&checksum),sizeof(checksum)) ||
        in.peek()!=std::char_traits<char>::eof()) return false;
    return checksum==hashBytes(r.keys.data(),bytes,hashBytes(&h,sizeof(h))) && valid(r,track);
}
void save(const Recording& r,const Track& track,const std::filesystem::path& path) {
    if(!valid(r,track)) throw std::runtime_error("Vuelta no recuperable");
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
    h=hashBytes(&times,sizeof(times),h);
    return hashBytes(keys.data(),keys.size(),h);
}
TapeView encode(const Recording& r,const Track& track,RecordKey owner) {
    if(!valid(r,track)) throw std::runtime_error("Fantasma no recuperable");
    auto keys=std::as_bytes(std::span(r.keys));
    auto road=geometry(track);
    return {r.times.lap,road,tapeHash(owner,r.times,keys,road),keys};
}
bool restore(Recording& r,const Track& track,RecordKey owner,RecordBook& db) {
    return db.read(owner,[&](const LapTimes& times,TapeView view) {
        if(view.geometry!=geometry(track) || view.keys.size()%sizeof(Key)) return false;
        auto count=view.keys.size()/sizeof(Key);
        if(count<2 || count>maxKeys || tapeHash(owner,times,view.keys,view.geometry)!=view.checksum) return false;
        r.times=times;
        r.keys.resize(count);
        std::memcpy(r.keys.data(),view.keys.data(),view.keys.size());
        return valid(r,track);
    });
}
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
    std::array<Recording,5> tapes;
    std::future<void> writer;
    int writing{-1};
    RecordStatus storage{RecordStatus::memory};
    int current{},best{-1},last{-1},prior{-1},priorBest{-1},winding{};
    std::array<float,maxCorners> entry{},exit{};
    std::array<float,3> splits;
    TrialPhase phase{TrialPhase::approach};
    unsigned lap{},sector{},corner{},sample{},lastNumber{};
    float previous{},furthest{};
    double elapsed{},turnStart{},turnEnd{},lastSplit{};
    bool improved{},dirty{};

    State(const Track& t,std::filesystem::path folder,DriverID driver,Car model)
        :track(t),owner{driver,model,t.id()},splits(t.sectors()) {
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
            } else found=load(tapes[2],t,file);
            if(found) {
                best=2;
                storage=RecordStatus::saved;
            } else tapes[2].clear();
        }
    }
    void onError(const std::exception& ex) {
        storage=RecordStatus::failed;
        std::fprintf(stderr,"No se pudo acceder a los tiempos (%s)\n",ex.what());
    }
    // Only immutable tapes and the active batch are borrowed by the job.
    // A delayed write may coalesce several personal bests, never lap times.
    void serviceWriter(bool closing=false) {
        if(writer.valid()) {
            if(!closing && writer.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
            try {
                writer.get();
                batch.clear();
                storage=RecordStatus::saved;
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
        auto commit=[this,slot]{
            if(owner.driver) {
                auto tape=slot>=0?encode(tapes[slot],track,owner):TapeView{};
                RecordBook db(file);
                db.save(owner,batch,tape);
            } else if(slot>=0) save(tapes[slot],track,file);
        };
        try {
            if(closing) {
                commit();
                batch.clear();
                storage=RecordStatus::saved;
            } else {
                writer=assetJob(commit,QOS_CLASS_UTILITY);
                writing=slot;
                storage=RecordStatus::saving;
            }
        } catch(const std::exception& ex) {
            dirty=slot>=0;
            onError(ex);
        }
    }
    ~State() { serviceWriter(true); }
    void reset(float d,TrialPhase p) {
        phase=p;
        previous=d;
        sector=corner=sample=0;
        winding=0;
        elapsed=turnStart=turnEnd=lastSplit=0;
        furthest=0;
        improved=false;
        tapes[current].clear();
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
                pending.push_back({r.times,std::chrono::duration_cast<std::chrono::seconds>(now).count()});
            }
            dirty|=record;
            serviceWriter();
        }
        // Keep the comparison pair, prior best and any independent disk
        // reader alive without copying the recording at the finish line.
        current=0;
        while(current==last || current==prior || current==priorBest || current==writing) ++current;
        begin(pose);
        improved=record;
    }

    void advance(float d,const Pose& a,const Pose& b) {
        if(writer.valid()) serviceWriter();
        const float length=track.length();
        if(!(d>=0 && d<=length)) {
            reset(0,TrialPhase::invalid);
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
            reset(d,TrialPhase::invalid);
            return;
        }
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
            reset(d,TrialPhase::invalid);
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
            if(sector!=2 || corner!=track.turns().size()) {
                reset(d,TrialPhase::invalid);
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
        out.phase=completed?TrialPhase::timed:phase;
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

TimeTrial::TimeTrial(const Track& t,bool enabled,std::filesystem::path folder,DriverID driver,Car model) {
    if(enabled) state_=std::make_unique<State>(t,std::move(folder),driver,model);
}
TimeTrial::~TimeTrial()=default;
void TimeTrial::flush(){ if(state_) state_->serviceWriter(true); }
void TimeTrial::start(float d) {
    if(state_) state_->reset(d,TrialPhase::approach);
}
void TimeTrial::recover(float d) {
    if(state_) state_->reset(d,state_->phase==TrialPhase::approach?TrialPhase::approach:TrialPhase::invalid);
}
void TimeTrial::advance(float d,const Pose& a,const Pose& b) {
    if(state_) state_->advance(d,a,b);
}
unsigned TimeTrial::lap() const { return state_?state_->lap:0; }
TrialView TimeTrial::read(GhostMode mode,bool completed) const {
    return state_?state_->view(mode,completed):TrialView{};
}
std::optional<TurnReplay> TimeTrial::review(GhostMode mode,bool completed,unsigned turn,double position,bool telemetry) const {
    if(!state_ || !turn || !(position>=0 && std::isfinite(position))) return {};
    const auto& s=*state_;
    TurnReplay result{};
    auto& timing=result.timing;
    timing=s.view(mode,completed);
    if(timing.completed!=completed || turn>timing.corner || timing.phase!=TrialPhase::timed) return {};
    const auto& run=s.tapes[completed?s.last:s.current];
    int other=mode==GhostMode::best?(completed?s.priorBest:s.best):(completed?s.prior:s.last);
    const auto index=turn-1;
    auto& clip=result.clip;
    clip.turn=turn;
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
    result.trail=run.trailAt(timing.elapsed,s.track);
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
    if(a.lap!=b.lap || a.phase!=b.phase || a.mode!=b.mode) return b;
    auto result=b;
    if(a.corner==b.corner && a.inset && b.inset) {
        result.inset->car=interpolate(a.inset->car,b.inset->car,fraction);
        result.inset->ghost=interpolate(a.inset->ghost,b.inset->ghost,fraction);
        result.inset->offset=std::lerp(a.inset->offset,b.inset->offset,double(fraction));
        result.cornerAge=std::lerp(a.cornerAge,b.cornerAge,double(fraction));
    }
    result.elapsed=std::lerp(a.elapsed,b.elapsed,double(fraction));
    result.delta=std::lerp(a.delta,b.delta,double(fraction));
    if(a.hasGhost && b.hasGhost) {
        result.ghost=interpolate(a.ghost,b.ghost,fraction);
        result.ghostDistance=std::lerp(a.ghostDistance,b.ghostDistance,fraction);
    }
    return result;
}
}
