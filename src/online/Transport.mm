#import "Transport.hpp"
#include "sim/Storage.hpp"
#include <fcntl.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <unistd.h>

@interface ADResponse : NSObject<NSURLSessionDataDelegate>
@property(strong) NSMutableData* data;
@property(strong) dispatch_semaphore_t ready;
@property NSUInteger limit;
@property NSInteger status;
@end
@implementation ADResponse
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)response
    newRequest:(NSURLRequest*)request completionHandler:(void (^)(NSURLRequest*))completion {
    completion(nil);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task
    didReceiveResponse:(NSURLResponse*)response
    completionHandler:(void (^)(NSURLSessionResponseDisposition))completion {
    self.status=[response isKindOfClass:NSHTTPURLResponse.class]?((NSHTTPURLResponse*)response).statusCode:0;
    if(response.expectedContentLength>(long long)self.limit) {
        self.status=413;
        completion(NSURLSessionResponseCancel);
    } else completion(NSURLSessionResponseAllow);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)chunk {
    if(chunk.length>self.limit-self.data.length) {
        self.status=413;
        [task cancel];
    } else [self.data appendData:chunk];
}
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
    if(error && self.status!=413) self.status=0;
    dispatch_semaphore_signal(self.ready);
}
@end

namespace autodromo::online {
[[noreturn]] void invalid() {throw std::runtime_error("Respuesta de liga incompatible");}
std::string stringValue(id value) {
    if(![value isKindOfClass:NSString.class]) invalid();
    const char* bytes=[value UTF8String];
    if(!bytes || std::strlen(bytes)!=[value lengthOfBytesUsingEncoding:NSUTF8StringEncoding]) invalid();
    return bytes;
}
double bounded(id value,double maximum) {
    if(![value isKindOfClass:NSNumber.class]) invalid();
    double n=[value doubleValue];
    if(!(n>=0 && n<=maximum)) invalid();
    return n;
}
unsigned number(id value,unsigned max) {
    auto x=bounded(value,max);
    if(std::floor(x)!=x) invalid();
    return unsigned(x);
}
bool validOrigin(const std::string& server) {
    @autoreleasepool {
        if(server.size()>maxOrigin || server.find_first_of("?#@\\%")!=std::string::npos ||
           !std::all_of(server.begin(),server.end(),[](unsigned char c){return c>32 && c<127;})) return false;
        auto* url=[NSURLComponents componentsWithString:@(server.c_str())];
        if(!url.host.length || url.user || url.password || url.path.length ||
           (url.port && (url.port.integerValue<1 || url.port.integerValue>65535))) return false;
        if(!server.starts_with("https://") && !server.starts_with("http://127.0.0.1")) return false;
        if(server.ends_with(':')) return false;
        std::string_view authority(server);
        authority.remove_prefix(authority.find("//")+2);
        if(url.port) authority=authority.substr(0,authority.rfind(':'));
        if(server.starts_with("http://")) return authority=="127.0.0.1";
        if(authority.starts_with('[') && authority.ends_with(']')) {
            in6_addr result{};
            auto address=std::string(authority.substr(1,authority.size()-2));
            return inet_pton(AF_INET6,address.c_str(),&result)==1;
        }
        if(authority.empty() || authority.ends_with('.')) return false;
        for(;;) {
            auto dot=authority.find('.');
            auto label=authority.substr(0,dot);
            if(label.empty() || label.size()>63 || label.front()=='-' || label.back()=='-' ||
               label.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-")
                    !=std::string_view::npos) return false;
            if(dot==std::string_view::npos) return true;
            authority.remove_prefix(dot+1);
        }
    }
}
std::string parseOrigin(std::string value) {
    if(value.ends_with('/')) value.pop_back();
    for(char& c:value) if(c>='A' && c<='Z') c=char(c-'A'+'a');
    if(!value.empty() && value.find("://")==std::string::npos)
        value.insert(0,value=="127.0.0.1" || value.starts_with("127.0.0.1:")?"http://":"https://");
    if(!validOrigin(value)) throw std::invalid_argument("Usa un dominio HTTPS sin ruta o 127.0.0.1 y su puerto");
    return value;
}
namespace {
using Database=std::unique_ptr<sqlite3,decltype(&sqlite3_close)>;
Database openLeague(const std::filesystem::path& records) {
    auto path=std::filesystem::canonical(records)/"league.sqlite3";
    int fd=open(path.c_str(),O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0) throw std::runtime_error("No se pudo abrir la cuenta local");
    int result=fchmod(fd,0600);
    close(fd);
    if(result) throw std::runtime_error("No se pudo proteger la cuenta local");
    sqlite3* db{};
    int rc=sqlite3_open_v2(path.c_str(),&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_NOFOLLOW,nullptr);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close)> owner(db,sqlite3_close);
    if(rc!=SQLITE_OK) throw std::runtime_error("Cuenta de liga no disponible");
    sqlite3_busy_timeout(db,1200);
    return owner;
}
}
std::string preferredServer(const std::filesystem::path& records,DriverID driver) {
    if(records.empty() || driver<=0) return localHost;
    sqlite3* db{};
    std::error_code error;
    auto path=std::filesystem::canonical(records,error)/"league.sqlite3";
    if(error) return localHost;
    int rc=sqlite3_open_v2(path.c_str(),&db,SQLITE_OPEN_READONLY|SQLITE_OPEN_NOFOLLOW,nullptr);
    Database owner(db,sqlite3_close);
    if(rc!=SQLITE_OK) return localHost;
    try {
        storage::Query query(db,"SELECT host FROM preferences WHERE driver=? AND length(host) BETWEEN 1 AND ?");
        query.integer(1,driver);
        query.integer(2,maxOrigin);
        if(query.next()) {
            auto host=query.string(0);
            if(validOrigin(host)) return host;
        }
    } catch(const std::exception&) {
        // Original account stores have no host preferences. Do not
        // upgrade or lock them on the garage's frame thread.
    }
    return localHost;
}
void selectServer(const std::filesystem::path& records,DriverID driver,const std::string& host) {
    if(!validOrigin(host) || records.empty() || driver<=0) throw std::invalid_argument("Revisa el servidor y el perfil");
    auto db=openLeague(records);
    sqlite3_busy_timeout(db.get(),0);
    storage::run(db.get(),"CREATE TABLE IF NOT EXISTS preferences(driver INTEGER PRIMARY KEY,host TEXT NOT NULL)");
    storage::Query save(db.get(),"INSERT OR REPLACE INTO preferences(driver,host) VALUES(?,?)");
    save.integer(1,driver);
    save.text(2,host);
    save.next();
}
namespace {
std::string identity(const Account& a) {
    if(a.records.empty() || a.key.driver<=0 || !RecordBook::validName(a.name))
        throw std::runtime_error("Selecciona un perfil local");
    auto owner=openLeague(a.records);
    auto* db=owner.get();
    storage::run(db,"CREATE TABLE IF NOT EXISTS accounts(server TEXT, driver INTEGER, token TEXT,"
                    "PRIMARY KEY(server,driver))");
    std::array<unsigned char,32> bytes{};
    arc4random_buf(bytes.data(),bytes.size());
    std::string key;
    constexpr auto hex="0123456789abcdef";
    for(auto b:bytes) {key+=hex[b>>4];key+=hex[b&15];}
    storage::Query create(db,"INSERT OR IGNORE INTO accounts VALUES(?,?,?)");
    create.text(1,a.server);create.integer(2,a.key.driver);create.text(3,key);create.next();
    storage::Query select(db,"SELECT token FROM accounts WHERE server=? AND driver=?");
    select.text(1,a.server);select.integer(2,a.key.driver);
    if(!select.next()) invalid();
    auto stored=select.string(0);
    if(stored.size()!=64 || stored.find_first_not_of(hex)!=std::string::npos) invalid();
    return stored;
}
}
struct Transport::Impl {
    NSURLSession* session;
    ADResponse* reply;
    NSString* bearer;
    std::string server;
};
Transport::Transport(const Account& user):impl_(std::make_unique<Impl>()) {
    if(!validOrigin(user.server)) throw std::runtime_error("Usa HTTPS o 127.0.0.1 para tu liga");
    auto& w=*impl_;
    w.server=user.server;
    auto key=identity(user);
    auto card=Category::from(user.key);
    category="c="+std::to_string(unsigned(card.circuit))+"&m="+std::to_string(unsigned(card.car))+
             "&w="+std::to_string(unsigned(card.weather))+"&a="+std::to_string(card.assisted);
    name=stringValue([@(user.name.c_str()) stringByAddingPercentEncodingWithAllowedCharacters:
                     NSCharacterSet.alphanumericCharacterSet]);
    w.bearer=[@"Bearer " stringByAppendingString:@(key.c_str())];
    auto* config=NSURLSessionConfiguration.ephemeralSessionConfiguration;
    config.URLCredentialStorage=nil;
    config.URLCache=nil;
    config.HTTPCookieStorage=nil;
    config.HTTPShouldSetCookies=NO;
    config.waitsForConnectivity=NO;
    config.timeoutIntervalForResource=25;
    w.reply=[ADResponse new];
    w.session=[NSURLSession sessionWithConfiguration:config delegate:w.reply delegateQueue:nil];
}
Transport::~Transport() {[impl_->session invalidateAndCancel];}
NSData* Transport::fetch(std::string path,bool post,NSData* body,std::size_t limit,double timeout) {
    auto& w=*impl_;
    auto* reply=w.reply;
    auto url=w.server+"/v1/"+path;
    auto* request=[NSMutableURLRequest requestWithURL:[NSURL URLWithString:@(url.c_str())]];
    [request setValue:w.bearer forHTTPHeaderField:@"Authorization"];
    request.timeoutInterval=timeout;
    if(post) {
        request.HTTPMethod=@"POST";
        request.HTTPBody=body?body:[NSData data];
        [request setValue:[NSString stringWithFormat:@"%lu",(unsigned long)body.length]
            forHTTPHeaderField:@"Content-Length"];
        [request setValue:path.starts_with("lap?")?@"application/octet-stream":@"application/json"
            forHTTPHeaderField:@"Content-Type"];
    }
    reply.ready=dispatch_semaphore_create(0);
    reply.status=0;
    reply.data=[NSMutableData data];
    reply.limit=limit;
    auto* task=[w.session dataTaskWithRequest:request];
    [task resume];
    dispatch_semaphore_wait(reply.ready,DISPATCH_TIME_FOREVER);
    switch(reply.status) {
        case 200:return reply.data;
        case 0:throw Offline("Liga sin conexión. Comprueba el servidor.");
        case 404:throw std::runtime_error("La vuelta o el duelo ya no están disponibles");
        case 409:throw std::runtime_error("Ya tienes otro duelo en curso");
        case 410:throw std::runtime_error("La sala no existe, está llena o ya cerró");
        case 422:throw std::runtime_error("La liga rechazó la grabación");
        case 503:throw std::runtime_error("Liga ocupada. Vuelve a intentarlo.");
        default:invalid();
    }
}
NSDictionary* Transport::json(std::string path,bool post,NSData* body,double timeout) {
    NSData* payload=fetch(std::move(path),post,body,65536,timeout);
    id result=[NSJSONSerialization JSONObjectWithData:payload options:0 error:nil];
    if(![result isKindOfClass:NSDictionary.class]) invalid();
    return result;
}
}
