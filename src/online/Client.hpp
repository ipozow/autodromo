#pragma once
#include "Protocol.hpp"
#include "sim/TimeTrial.hpp"
#include <future>
#include <optional>

namespace autodromo::online {
inline constexpr const char* localHost="http://127.0.0.1:8765";
struct Account {
    std::string server;
    std::filesystem::path records,assets;
    RecordKey key{};
    std::string name;
};
inline constexpr size_t maxOrigin=238;
bool validOrigin(const std::string&);
std::string parseOrigin(std::string input);
std::string preferredServer(const std::filesystem::path&,DriverID);
void selectServer(const std::filesystem::path&,DriverID,const std::string&);
enum class Match { ranked, host, visit };
struct Access {
    Match mode{Match::ranked};
    std::string invitation;
    bool friendly() const {return mode!=Match::ranked;}
    static bool valid(std::string_view code) {
        return code.size()==8 && code.find_first_not_of("0123456789")==code.npos;
    }
};
struct Standing {
    std::int64_t id{};
    std::string name;
    double seconds{};
    unsigned place{},rating{};
};
struct Opening {
    Category category{};
    unsigned waiting{},compatible{};
};
struct Ranked {
    unsigned place{};
    std::string name;
    unsigned skill{},rating{},wins{},starts{},rated{};
    bool mine{};
};
struct Board {
    unsigned rating{75},starts{},wins{},total{},rank{},offset{};
    unsigned skill{1200},rated{},skillRank{},competitors{};
    std::vector<Standing> items;
    std::vector<Opening> openings;
    std::vector<Ranked> league;
    unsigned leagueOffset{};
};
enum class Action { fetch, publish, challenge, cached, invitation };
struct Query {
    Action action{};
    bool weekly{};
    unsigned offset{},leagueOffset{};
    Standing rival;
    std::string invitation;
};
struct Response {
    Board board;
    std::shared_ptr<const SharedLap> guest;
    std::string message;
    std::optional<Category> meeting;
};
// Each menu request owns its data and connection. Destroying an abandoned
// future never blocks the event loop waiting for the network.
std::future<Response> request(Account,Query);

struct Live {
    Snapshot race;
    unsigned seat{},rating{75},skill{1200},opponentSkill{};
    int change{};
    float countdown{},age{},pingMs{};
    bool joined{},retrying{},eligible{};
    std::string opponent,error,invitation;
};
class DuelClient {
    struct State;
    std::shared_ptr<State> state_;
public:
    explicit DuelClient(Account,Access={});
    ~DuelClient();
    DuelClient(const DuelClient&)=delete;
    void send(Command);
    Live read() const;
};
}
