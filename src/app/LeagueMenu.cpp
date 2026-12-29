#include "Garage.hpp"

namespace autodromo {
void Garage::resetLeague() {
    auto& league=menu_.hub.league;
    auto origin=std::move(league.origin);
    league={};
    league.origin=std::move(origin);
    network_={};
    guest_.reset();
}
void Garage::leagueRequest(online::Action action,unsigned offset,bool selectLast) {
    auto& league=menu_.hub.league;
    if(league.busy) return;
    online::Account user{league.origin,folder_,assets_,menu_.key(),menu_.driver.name};
    online::Query q{.action=action,.weekly=league.weekly,.offset=offset};
    if(action==online::Action::invitation) q.invitation=league.access.invitation;
    if(menu_.hub.row==League::ladder) {
        q.leagueOffset=offset;
        q.offset=league.board.offset;
    }
    if(auto* selected=league.selected()) q.rival=*selected;
    network_=online::request(std::move(user),std::move(q));
    league.busy=true;
    league.source=menu_.hub.row;
    league.guest.clear();
    guest_.reset();
    lastPage_=selectLast;
}
void Garage::pollLeague() {
    auto& hub=menu_.hub;
    auto& l=hub.league;
    if(!l.busy || network_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
    l.busy=false;
    bool visible=menu_.page==GaragePage::hub && hub.tab==HubTab::online;
    try {
        auto result=network_.get();
        if(result.meeting) {
            l.meeting=result.meeting;
            if(visible) menu_.message="Sala disponible. Comprueba la categoría y confirma para entrar.";
        } else if(result.guest) {
            l.guest=result.guest->name;
            guest_=std::move(result.guest);
        } else {
            l.board=std::move(result.board);
            l.index=lastPage_ && l.source==League::ghost && !l.board.items.empty()?unsigned(l.board.items.size()-1):0;
            l.ranked=lastPage_ && l.source==League::ladder && !l.board.league.empty()?unsigned(l.board.league.size()-1):0;
            l.opening=0;
            l.loaded=true;
            if(visible) menu_.message=result.message;
        }
    } catch(const std::exception& e) {
        if(visible) menu_.message=e.what();
    }
}
void Garage::chooseStanding(unsigned index) {
    auto& hub=menu_.hub;
    auto& l=hub.league;
    if(menu_.page!=GaragePage::hub || hub.tab!=HubTab::online || l.busy || !l.loaded) return;
    if(hub.row==League::available && index<l.board.openings.size()) {
        l.opening=l.opening==index+1?0:index+1;
    } else if(hub.row==League::ladder && index<l.board.league.size()) {
        l.ranked=index;
    } else if(hub.row<League::duel && index<l.board.items.size()) {
        if(l.index!=index || l.source!=League::ghost) {
            guest_.reset();
            l.guest.clear();
        }
        hub.row=League::ghost;
        l.index=index;
    }
}
void Garage::selectStanding(int step) {
    auto& hub=menu_.hub;
    auto& l=hub.league;
    if(l.busy) return;
    if(hub.row==League::times) {
        bool weekly=!l.weekly;
        resetLeague();
        l.weekly=weekly;
        return;
    }
    if(hub.row==League::duel) {
        l.access.mode=online::Match((int(l.access.mode)+step+3)%3);
        l.access.invitation.clear();
        l.meeting.reset();
        return;
    }
    if(hub.row==League::available) {
        int n=int(l.board.openings.size()+1);
        l.opening=unsigned((int(l.opening)+n+step)%n);
        return;
    }
    bool ladder=hub.row==League::ladder;
    if(!ladder && hub.row!=League::ghost) return;
    auto& cursor=ladder?l.ranked:l.index;
    unsigned total=ladder?l.board.competitors:l.board.total;
    unsigned size=unsigned(ladder?l.board.league.size():l.board.items.size());
    unsigned start=ladder?l.board.leagueOffset:l.board.offset;
    if(!size || !total) return;
    if(!ladder) {
        l.guest.clear();
        guest_.reset();
    }
    int next=int(cursor)+step;
    if(next>=0 && next<int(size)) cursor=unsigned(next);
    else {
        unsigned offset=step<0?(start>=20?start-20:(total-1)/20*20):
                       (start+20<total?start+20:0);
        if(offset==start) cursor=step<0?size-1:0;
        else leagueRequest(online::Action::fetch,offset,step<0);
    }
}
Garage::Result Garage::leagueAction() {
    auto& m=menu_;
    auto& l=m.hub.league;
    if(l.busy) return Result::stay;
    unsigned row=m.hub.row;
    if(row==League::duel && l.access.mode==online::Match::visit && !l.meeting) {
        m.input=l.access.invitation;
        m.replaceName=!m.input.empty();
        m.letter=0;
        m.page=GaragePage::invitation;
        return Result::stay;
    }
    if(row==League::server) {
        m.input=l.origin;
        m.replaceName=true;
        m.letter=10;
        m.page=GaragePage::server;
        return Result::stay;
    }
    if(row==League::times || row==League::ladder || (row==League::available && !l.queue())) leagueRequest(online::Action::fetch);
    else if(row==League::publish) {
        if(m.history.online(l.weekly)<=0) throw std::invalid_argument(l.weekly?
            "Completa una vuelta de esta categoría durante la semana":"Registra una nueva vuelta en esta categoría");
        leagueRequest(online::Action::publish);
    } else if(row==League::duel || row==League::available || (guest_ && l.source==row)) {
        auto& s=m.session;
        if(row==League::available || (row==League::duel && l.meeting)) {
            // A queue matches a class, a private code matches a host.
            // Borrow the other category without writing to the player's
            // saved car, setup, assists or preferred circuit.
            auto target=row==League::available?l.queue()->category:*l.meeting;
            m.driver.car=target.car;
            m.driver.circuit=target.circuit;
            s.paint=m.hub.stable.car(target.car).paint;
            s.weather=target.weather;
            bool guide=s.aids.line;
            s.aids=target.aids();
            s.aids.line=guide;
        } else db_->choose(m.key());
        duel_=row==League::duel || row==League::available;
        s.event={};
        s.weekend={};
        s.mode=duel_?Discipline::practice:Discipline::timeTrial;
        s.setup=duel_?Setup{}:s.setup.stock();
        launchGuest_=!duel_;
        if(duel_) {
            bool guide=s.aids.line;
            s.aids=online::Category::from(m.key()).aids();
            s.aids.line=guide;
        }
        m.ghost=GhostMode::best;
        return Result::drive;
    } else if(row==League::ghost) {
        if(!l.selected()) throw std::invalid_argument("Consulta la tabla y elige un rival con las flechas");
        leagueRequest(online::Action::challenge);
    } else if(row==League::cached) leagueRequest(online::Action::cached);
    return Result::stay;
}
}
