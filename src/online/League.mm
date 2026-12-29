#import "Transport.hpp"
#include <cstdio>
#include <fstream>
#include <thread>

namespace autodromo::online {
namespace {
using Name=std::array<char,RecordBook::nameLimit*2+1>;
auto filename(const Account& a) {
    auto k=Category::from(a.key);
    return a.records/("rival-"+std::to_string(a.key.driver)+"-"+std::to_string(unsigned(k.circuit))+"-"+
           std::to_string(unsigned(k.car))+"-"+std::to_string(unsigned(k.weather))+"-"+
           std::to_string(k.assisted)+".ghost");
}
std::shared_ptr<SharedLap> cached(const Account& a) {
    auto guest=std::make_shared<SharedLap>();
    std::ifstream in(filename(a),std::ios::binary|std::ios::ate);
    auto length=std::streamoff(in.tellg());
    if(!in || length<=long(sizeof(Name)) || length>long(SharedLap::limit+sizeof(Name)))
        throw std::runtime_error("Descarga primero una vuelta en esta categoría");
    in.seekg(0);
    Name name{};
    guest->file.resize(length-sizeof(name));
    if(!in.read(name.data(),sizeof(name)) || name.back() ||
       !in.read(reinterpret_cast<char*>(guest->file.data()),guest->file.size()) ||
       !RecordBook::validName(name.data())) invalid();
    guest->name=name.data();
    return guest;
}
void save(const Account& a,const SharedLap& guest) {
    Name name{};
    std::copy(guest.name.begin(),guest.name.end(),name.begin());
    auto* data=[NSMutableData dataWithBytes:name.data() length:name.size()];
    [data appendBytes:guest.file.data() length:guest.file.size()];
    auto file=filename(a);
    if(![data writeToFile:@(file.c_str()) options:NSDataWritingAtomic error:nil])
        throw std::runtime_error("No se pudo guardar el fantasma");
}
Category categoryFrom(NSArray* key) {
    if(![key isKindOfClass:NSArray.class] || key.count!=4) invalid();
    return {Circuit(number(key[0],2)),Car(number(key[1],3)),Weather(number(key[2],2)),bool(number(key[3],1))};
}
Board standings(NSDictionary* json) {
    Board b;
    b.rating=number(json[@"rating"],100);
    b.wins=number(json[@"wins"]);
    b.starts=number(json[@"starts"]);
    b.skill=number(json[@"skill"],4000);
    b.rated=number(json[@"rated"],b.starts);
    b.competitors=number(json[@"competitors"]);
    b.skillRank=number(json[@"skill_rank"],b.competitors);
    if(b.skill<100 || b.wins>b.starts || bool(b.rated)!=bool(b.skillRank)) invalid();
    b.total=number(json[@"total"],10000000);
    b.rank=number(json[@"rank"],b.total);
    b.offset=number(json[@"offset"],b.total);
    NSArray* rows=json[@"items"];
    if(![rows isKindOfClass:NSArray.class] || rows.count>20 || rows.count+b.offset>b.total) invalid();
    for(NSDictionary* row in rows) {
        if(![row isKindOfClass:NSDictionary.class]) invalid();
        Standing item;
        item.id=number(row[@"id"]);
        item.name=stringValue(row[@"name"]);
        item.seconds=bounded(row[@"seconds"],TimeTrial::limitSeconds);
        item.place=number(row[@"place"],b.total);
        item.rating=number(row[@"rating"],100);
        if(!RecordBook::validName(item.name) || !item.id || !item.seconds ||
           item.place!=b.offset+b.items.size()+1) invalid();
        b.items.push_back(std::move(item));
    }
    NSArray* openings=json[@"openings"];
    if(openings && (![openings isKindOfClass:NSArray.class] || openings.count>72)) invalid();
    for(NSDictionary* row in openings) {
        if(![row isKindOfClass:NSDictionary.class]) invalid();
        auto category=categoryFrom(row[@"category"]);
        unsigned waiting=number(row[@"waiting"],48);
        if(!waiting || std::ranges::any_of(b.openings,[&](auto& o){return o.category==category;})) invalid();
        b.openings.push_back({category,waiting,number(row[@"compatible"],waiting)});
    }
    NSArray* league=json[@"league"];
    if(league) {
        b.leagueOffset=number(json[@"league_offset"],b.competitors);
        if(![league isKindOfClass:NSArray.class] || league.count>20 ||
           league.count!=std::min(20u,b.competitors-b.leagueOffset)) invalid();
    }
    for(NSDictionary* row in league) {
        if(![row isKindOfClass:NSDictionary.class]) invalid();
        Ranked entry;
        entry.place=number(row[@"place"],b.competitors);
        entry.name=stringValue(row[@"name"]);
        entry.skill=number(row[@"skill"],4000);
        entry.rating=number(row[@"rating"],100);
        entry.starts=number(row[@"starts"]);
        entry.wins=number(row[@"wins"],entry.starts);
        entry.rated=number(row[@"rated"],entry.starts);
        entry.mine=number(row[@"mine"],1);
        if(!entry.place || entry.place>b.leagueOffset+b.league.size()+1 || entry.skill<100 ||
           !entry.rated || !RecordBook::validName(entry.name)) invalid();
        if(entry.mine && (entry.skill!=b.skill || entry.place!=b.skillRank)) invalid();
        b.league.push_back(std::move(entry));
    }
    return b;
}
Response perform(const Account& a,const Query& query) {
    Response result;
    if(query.action==Action::cached) {
        auto guest=cached(a);
        if(!TimeTrial::inspect(guest->file,Track(a.key.circuit,a.assets),a.key))
            throw std::runtime_error("El fantasma guardado es incompatible");
        result.guest=std::move(guest);
        return result;
    }
    Transport connection(a);
    if(query.action==Action::invitation) {
        if(!Access::valid(query.invitation)) throw std::invalid_argument("Código de sala incompleto");
        auto* card=connection.json("invitation/"+query.invitation);
        result.meeting=categoryFrom(card[@"category"]);
        return result;
    }
    if(query.action==Action::challenge) {
        if(query.rival.id<1 || !RecordBook::validName(query.rival.name)) invalid();
        auto* data=connection.fetch("ghost/"+std::to_string(query.rival.id),false,nil,SharedLap::limit,16);
        auto* bytes=static_cast<const std::byte*>(data.bytes);
        auto lap=TimeTrial::inspect({bytes,data.length},Track(a.key.circuit,a.assets),a.key);
        if(!lap || std::abs(lap-query.rival.seconds)>.0001) invalid();
        auto guest=std::make_shared<SharedLap>();
        guest->name=query.rival.name;
        guest->file.assign(bytes,bytes+data.length);
        save(a,*guest);
        result.guest=std::move(guest);
        return result;
    }
    if(query.action==Action::publish) {
        auto lap=RecordBook(a.records).submission(a.key,query.weekly);
        if(lap.empty()) throw std::invalid_argument("Registra una nueva vuelta en esta categoría");
        auto* data=[NSData dataWithBytesNoCopy:lap.data() length:lap.size() freeWhenDone:NO];
        auto* answer=connection.json("lap?"+connection.category+"&name="+connection.name,true,data,16);
        double elapsed=bounded(answer[@"seconds"],TimeTrial::limitSeconds);
        if(!elapsed) invalid();
        auto ms=unsigned(std::lround(elapsed*1000));
        char stamp[48];
        std::snprintf(stamp,sizeof(stamp),"Tiempo verificado   %u:%02u.%03u",ms/60000,(ms/1000)%60,ms%1000);
        result.message=number(answer[@"stored"],1)?stamp:"Ya tienes una marca igual o mejor";
    }
    auto* list=connection.json("board?"+connection.category+"&week="+std::to_string(query.weekly)+
                               "&offset="+std::to_string(query.offset)+"&ladder="+std::to_string(query.leagueOffset));
    result.board=standings(list);
    return result;
}
}
std::future<Response> request(Account user,Query query) {
    std::packaged_task<Response()> task([a=std::move(user),q=std::move(query)](){
        @autoreleasepool {return perform(a,q);}
    });
    auto result=task.get_future();
    std::thread(std::move(task)).detach();
    return result;
}
}
