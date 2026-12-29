#import "Transport.hpp"
#include "DuelTimeline.hpp"
#include <atomic>
#include <mutex>
#include <thread>

namespace autodromo::online {
namespace {
using Timer=std::chrono::steady_clock;
using namespace std::chrono_literals;
double seconds(Timer::time_point t) {return std::chrono::duration<double>(t.time_since_epoch()).count();}
constexpr auto period=25ms;
float elapsed(Timer::time_point at) {return std::chrono::duration<float>(Timer::now()-at).count();}
NSData* encodeInput(const Command& c,unsigned sequence) {
    auto& i=c.controls;
    auto axis=[](float x,float lo=0){return std::isfinite(x)?std::clamp(x,lo,1.f):0.f;};
    NSArray* values=@[@(axis(i.throttle)),@(axis(i.brake)),@(axis(i.steer,-1)),@(int(i.reverse)),
        @(int(i.handbrake)),@(int(i.rack)),@(std::clamp(c.keys.direction,-1,1)),@(int(c.keys.throttle)),
        @(int(c.keys.brake)),@(int(c.recover))];
    return [NSJSONSerialization dataWithJSONObject:@{@"seq":@(sequence),@"input":values} options:0 error:nil];
}
Snapshot snapshot(NSDictionary* json) {
    NSString* data=json[@"packet"];
    if(![data isKindOfClass:NSString.class]) invalid();
    NSData* packet=[[NSData alloc] initWithBase64EncodedString:data options:0];
    Snapshot s;
    if(!decode({static_cast<const std::byte*>(packet.bytes),packet.length},s)) invalid();
    return s;
}
}
struct DuelClient::State {
    std::mutex mutex;
    std::atomic_bool stop{};
    Command input{};
    Live view;
    DuelTimeline playback;
    Timer::time_point sent{},received{};
    int sequence{-1};
    std::string room;
    Access access;
    explicit State(Access match):access(std::move(match)) {}
    void tick(Transport& link) {
        NSDictionary* result;
        auto start=Timer::now();
        if(room.empty()) {
            std::string path=access.friendly()?"meeting?":"join?";
            path+=link.category+"&name="+link.name;
            if(access.mode==Match::host) path+="&invite=new";
            if(access.mode==Match::visit) {
                if(!Access::valid(access.invitation)) invalid();
                path+="&invite="+access.invitation;
            }
            result=link.json(path,true,nil,3);
            auto code=stringValue(result[@"room"]);
            if(code.size()!=24 || code.find_first_not_of("0123456789abcdef")!=std::string::npos) invalid();
            room=std::move(code);
            id n=result[@"sequence"];
            if(![n isKindOfClass:NSNumber.class]) invalid();
            double seq=[n doubleValue];
            if(!(seq>=-1 && seq<2000000000 && std::floor(seq)==seq)) invalid();
            sequence=int(seq);
        } else {
            Command c{};
            {
                std::lock_guard lock(mutex);
                if(elapsed(sent)<.5f) c=input;
                else c.controls.brake=1;
                input.recover=false;
            }
            result=link.json("sync/"+room,true,encodeInput(c,++sequence),1.5);
        }
        if(access.friendly()) {
            auto code=stringValue(result[@"invite"]);
            if(!Access::valid(code) || (!access.invitation.empty() && access.invitation!=code)) invalid();
            access.invitation=std::move(code);
        } else if(result[@"invite"]) invalid();
        unsigned seat=number(result[@"seat"],1);
        auto opponent=stringValue(result[@"opponent"]);
        if(!opponent.empty() && !RecordBook::validName(opponent)) invalid();
        float countdown=float(bounded(result[@"countdown"],20));
        auto s=snapshot(result);
        auto level=number(result[@"opponent_skill"],4000);
        if((opponent.empty() && level) || (!opponent.empty() && level<100)) invalid();
        id value=result[@"change"];
        if(![value isKindOfClass:NSNumber.class]) invalid();
        double change=[value doubleValue];
        if(!(change>=-32 && change<=32 && std::floor(change)==change)) invalid();
        std::lock_guard lock(mutex);
        view.invitation=access.invitation;
        view.opponentSkill=level;
        view.change=int(change);
        view.eligible=result[@"eligible"]?number(result[@"eligible"],1):s.tick>=30*FixedClock::hz;
        if(result[@"skill"]) view.skill=number(result[@"skill"],4000);
        if(result[@"rating"]) view.rating=number(result[@"rating"],100);
        if(s.tick<view.race.tick) invalid();
        view.pingMs=elapsed(start)*1000;
        view.joined=true;
        view.seat=seat;
        view.opponent=std::move(opponent);
        view.countdown=countdown;
        view.retrying=false;
        view.race=s;
        received=Timer::now();
        playback.push(s,seconds(received));
    }
    void run(const Account& user) {
        try {
            Transport link(user);
            for(int failures=0;!stop;) {
                auto start=Timer::now();
                try {
                    @autoreleasepool {tick(link);}
                    if(view.race.complete) return;
                    failures=0;
                } catch(const Offline&) {
                    // A lost join reply can safely be retried. The host
                    // identifies a pending seat by pilot and category.
                    if(++failures>(room.empty()?1:4)) {
                        leave(link);
                        throw;
                    }
                    {
                        std::lock_guard lock(mutex);
                        view.retrying=true;
                    }
                    std::this_thread::sleep_for(150ms);
                } catch(const std::exception&) {
                    leave(link);
                    throw;
                }
                auto interval=view.opponent.empty()?200ms:period;
                std::this_thread::sleep_until(start+interval);
            }
            leave(link);
        } catch(const std::exception& e) {
            std::lock_guard lock(mutex);
            view.error=e.what();
        }
    }
    void leave(Transport& link) {
        if(room.empty()) return;
        try {link.json("leave/"+room,true,nil,2);}
        catch(...) {} // A transport loss is adjudicated by the host timeout.
    }
};
DuelClient::DuelClient(Account user,Access match):state_(std::make_shared<State>(std::move(match))) {
    std::thread([s=state_,user=std::move(user)](){
        @autoreleasepool {s->run(user);}
    }).detach();
}
DuelClient::~DuelClient() {state_->stop=true;}
void DuelClient::send(Command c) {
    std::lock_guard lock(state_->mutex);
    c.recover|=state_->input.recover; // A tap between network sends must survive.
    state_->input=c;
    state_->sent=Timer::now();
}
Live DuelClient::read() const {
    auto& data=*state_;
    std::lock_guard lock(data.mutex);
    auto current=data.view;
    if(!current.joined || current.race.complete) return current;
    current.age=elapsed(data.received);
    current.countdown=std::max(0.f,current.countdown-current.age);
    current.race=data.playback.read(seconds(Timer::now()));
    return current;
}
}
