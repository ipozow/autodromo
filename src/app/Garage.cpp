#include "Garage.hpp"
#include <chrono>
#include <cstdio>

namespace autodromo {
namespace {
constexpr auto storageError="No se pudo acceder a los tiempos";
constexpr auto receiptError="Premio guardado. Saldo no disponible";
CircuitOutline outline(const Track& track) {
    CircuitOutline out;
    float span=std::max(track.mapSize().x,track.mapSize().y);
    out.length=track.length();
    auto timing=track.sectors();
    out.splits={timing[0]/out.length,timing[1]/out.length};
    float low=1.e6f,high=-1.e6f;
    for(unsigned i=0;i<out.points.size();++i) {
        auto road=track.at(i*track.length()/out.points.size());
        out.points[i]=(road.point-track.mapCenter())/span;
        out.elevation[i]=road.height;
        low=std::min(low,road.height);high=std::max(high,road.height);
    }
    out.relief=high-low;
    for(auto& h:out.elevation) h=(h-low)/std::max(1.f,out.relief);
    for(auto turn:track.turns()) out.names.at(out.turns++)=turn.name;
    return out;
}
void eraseLast(std::string& text) {
    if(text.empty()) return;
    auto last=text.size()-1;
    while(last && (static_cast<unsigned char>(text[last])&0xc0)==0x80) --last;
    text.resize(last);
}
}
void Garage::prepare(Options& options) {
    if(options.offscreen || options.frames || options.scripted || options.sessionSmoke) return;
    options.profiles=options.startInGarage=true;
    try {
        RecordBook db(options.records);
        const auto active=db.active();
        for(auto circuit:{Circuit::panorama,Circuit::bahia}) {
            auto file=circuit==Circuit::panorama?"mount-panorama.ghost":"bahia-clara.ghost";
            if(!db.imported(circuit) && std::filesystem::is_regular_file(options.records/file))
                TimeTrial::importLegacy(Track(circuit,options.resources),options.records,db);
        }
        if(!options.carExplicit) options.view.car=active.car;
        if(!options.circuitExplicit) options.circuit=active.circuit;
        if(!options.weatherExplicit) options.session.weather=active.weather;
        if(!options.aidsExplicit) options.session.aids=active.aids;
        options.driver=active.id;
        options.driverName=active.name;
    } catch(const std::exception& e) {
        // A missing or incompatible store must never fall back to writing
        // the unscoped pre-profile .ghost files.
        std::fprintf(stderr,"Sin almacenamiento local: %s\n",e.what());
        options.records.clear();
        options.driver=0;
        options.driverName="Invitado";
    }
}
Garage::Garage(const Options& settings,const Track& track,bool resume)
  :folder_(settings.records),driving_(settings.driver),resume_(resume) {
    auto& m=menu_;
    m.canResume=resume;
    m.session=settings.session;
    m.light=settings.light;
    m.liveCar=settings.view.car;
    m.ghost=settings.ghost;
    m.maps[unsigned(track.id())]=outline(track);
    for(auto id:circuits)
        if(id!=track.id()) m.maps[unsigned(id)]=outline(Track(id,settings.resources));
    m.driver={settings.driver,settings.driverName,settings.view.car,settings.circuit};
    try {
        auto& race=settings.view.race;
        auto wait=race.saving || race.saveFailed || race.reward.credits?
                  RecordBook::LockWait::none:RecordBook::LockWait::normal;
        if(driving_) db_=std::make_unique<RecordBook>(folder_,wait);
        m.storage=bool(db_);
        refresh();
        credited_=m.storage && race.reward.credits;
    } catch(const std::exception& e) {
        error(e);
        m.storage=false;
    }
}
void Garage::receipt(const RaceView& result) {
    auto& m=menu_;
    const bool owner=driving_ && driving_==m.driver.id;
    m.saving=owner && !credited_ && (result.saving || receiptPending());
    m.saveFailed=owner && !credited_ && result.saveFailed;
    if(!driving_ || credited_ || !result.reward.credits || Clock::now()<nextReceipt_) return;
    try {
        // The payment is durable. Only retry the read, without waiting
        // behind a second writer or mutating a partially refreshed menu.
        auto reader=std::make_unique<RecordBook>(folder_,RecordBook::LockWait::none);
        auto total=reader->career(driving_);
        bool restore=!db_ || !m.storage;
        bool prizes=owner && m.page==GaragePage::awards;
        AwardPage awards;
        History history;
        if(prizes) awards=reader->awardPage(driving_,m.firstAward,m.awardRows);
        if(restore) history=reader->history(m.key(),m.firstLap,m.lapRows);

        for(auto& card:m.profiles)
            if(card.driver.id==driving_) card.driver.career=total;
        if(owner) m.driver.career=total;
        if(prizes) m.awards=std::move(awards);
        if(restore) {
            db_=std::move(reader);
            m.storage=true;
            m.history=std::move(history);
        }
        if(m.message==receiptError || (restore && m.message==storageError)) m.message.clear();
        m.saving=m.saveFailed=false;
        credited_=true;
        receiptFailures_=0;
    } catch(const std::exception& e) {
        nextReceipt_=Clock::now()+std::chrono::milliseconds(150);
        // Stop waking an idle display after repeated failures. A later
        // menu interaction can still retry without reissuing the award.
        if(receiptFailures_<receiptLimit && ++receiptFailures_==receiptLimit) {
            std::fprintf(stderr,"Premio guardado: %s\n",e.what());
            if(owner && (m.message.empty() || m.message==storageError)) m.message=receiptError;
        }
        m.saving=owner && receiptPending();
    }
}
void Garage::apply(Options& settings) const {
    settings.view.car=menu_.driver.car;
    settings.circuit=menu_.driver.circuit;
    settings.driver=menu_.driver.id;
    settings.driverName=menu_.driver.name;
    settings.light=menu_.light;
    settings.session=menu_.session;
    settings.ghost=menu_.ghost;
    settings.startInGarage=false;
}
void Garage::error(const std::exception& e) {
    std::fprintf(stderr,"Pilotos: %s\n",e.what());
    menu_.message=storageError;
}
bool Garage::hover(GarageHit hit) {
    if(hit==menu_.hover) return false;
    menu_.hover=hit;
    return true;
}
void Garage::rotate(float fraction) {
    if(menu_.page!=GaragePage::cars || !std::isfinite(fraction)) return;
    menu_.orbit=std::remainder(menu_.orbit+fraction*2*pi,2*pi);
    menu_.transition=0;
}
void Garage::animate() {
    if(!moving()) return;
    float t=std::max(0.f,1.f-float(milliseconds(began_))*.0032f);
    menu_.transition=direction_*t*t*t;
}
void Garage::refresh(unsigned first) {
    auto& m=menu_;
    m.firstLap=m.page==GaragePage::awards?0:first;
    m.firstAward=m.page==GaragePage::awards?first:0;
    m.lapCursor=0;
    m.history={};
    m.awards={};
    if(db_) {
        m.driver.career=db_->career(m.driver.id);
        if(m.page==GaragePage::awards) m.awards=db_->awardPage(m.driver.id,m.firstAward,m.awardRows);
        m.history=db_->history(m.key(),m.firstLap,m.lapRows);
    }
}
void Garage::drivers() {
    auto& m=menu_;
    if(!db_) return;
    auto list=db_->drivers();
    auto here=std::find_if(list.begin(),list.end(),[&](const auto& profile){return profile.driver.id==m.driver.id;});
    if(here==list.end()) throw std::runtime_error("Perfil no disponible");
    m.driverCursor=unsigned(here-list.begin());
    m.firstDriver=m.driverCursor/m.driverRows*m.driverRows;
    m.profiles=std::move(list);
    m.page=GaragePage::drivers;
}
void Garage::select(DriverProfile selected) {
    auto& m=menu_;
    if(selected.id==m.driver.id) {
        // Keep any uncommitted car/track choice when renaming or going back.
        m.driver.name=selected.name;
    } else {
        m.session.weather=selected.weather;
        m.session.aids=selected.aids;
        m.driver=std::move(selected);
        m.orbit=0;
    }
    m.canResume=resume_ && driving_==m.driver.id;
    m.page=returnPage_;
    refresh();
}
void Garage::edit(bool rename) {
    auto& m=menu_;
    if(!db_) return;
    m.page=rename?GaragePage::rename:GaragePage::create;
    m.input=rename?m.driver.name:"";
    m.replaceName=rename;
    m.letter=10;
    m.lower=false;
}
void Garage::text(std::string_view value) {
    auto& m=menu_;
    if(!m.editing() || value.empty()) return;
    auto candidate=m.replaceName?std::string{}:m.input;
    if(value.size()>2*RecordBook::nameLimit) {
        m.message="Máximo 16 caracteres";
        return;
    }
    candidate+=value;
    // A partial name may end with a space. Reject unsupported UTF-8 before
    // the glyph atlas sees it. Final validation is also enforced by SQLite's caller.
    std::string_view test=candidate;
    if(test.ends_with(' ')) test.remove_suffix(1);
    if(!RecordBook::validName(test) || (test.size()!=candidate.size() &&
        std::count_if(test.begin(),test.end(),[](unsigned char c){return (c&0xc0)!=0x80;})>=RecordBook::nameLimit)) {
        m.message="Usa de 1 a 16 letras o números";
        return;
    }
    m.replaceName=false;
    m.message.clear();
    m.input=std::move(candidate);
}
void Garage::character(unsigned index) {
    if(index<keyCaps.size()) text((menu_.lower?lowerCaps:keyCaps)[index]);
}
void Garage::moveCursor(int step) {
    auto& m=menu_;
    if(m.page==GaragePage::drivers && !m.profiles.empty()) {
        int size=int(m.profiles.size());
        m.driverCursor=unsigned((int(m.driverCursor)+size+step)%size);
        m.firstDriver=m.driverCursor/m.driverRows*m.driverRows;
    } else if(m.page==GaragePage::history && !m.history.laps.empty()) {
        int size=int(m.history.laps.size());
        m.lapCursor=unsigned((int(m.lapCursor)+size+step)%size);
    }
}
Garage::Result Garage::choose(GarageHit hit) {
    using enum GarageAction;
    auto& m=menu_;
    m.message.clear();
    m.hover={};
    try {
        switch(hit.action) {
        case home: m.page=GaragePage::cars;break;
        case drivers:
            if(!db_) break;
            if(m.page!=GaragePage::drivers)
                returnPage_=m.page==GaragePage::history || m.page==GaragePage::lap?GaragePage::history:
                            m.page==GaragePage::awards?GaragePage::awards:GaragePage::cars;
            this->drivers();
            break;
        case history: m.page=GaragePage::history;refresh();break;
        case awards: m.page=GaragePage::awards;refresh();break;
        case settings: m.choice=unsigned(m.session.weather);m.page=GaragePage::settings;break;
        case weather:
            if(hit.index<3) {
                m.session.weather=Weather(m.choice=hit.index);
                refresh();
            }
            break;
        case aid: {
            auto& aids=m.session.aids;
            std::array toggles{&aids.line,&aids.traction,&aids.stability,&aids.abs};
            if(hit.index<toggles.size()) {
                m.choice=hit.index+3;
                auto& flag=*toggles[hit.index];
                flag=!flag;
                refresh();
            }
            break;
        }
        case previousCar: case nextCar:
            direction_=hit.action==nextCar?1:-1;
            m.driver.car=cycleCar(m.driver.car,direction_);
            m.transition=float(direction_);
            began_=Clock::now();
            refresh();
            break;
        case track:
            if(m.page==GaragePage::cars) {
                m.choice=unsigned(std::find(circuits.begin(),circuits.end(),m.driver.circuit)-circuits.begin());
                m.page=GaragePage::routes;
                break;
            }
            [[fallthrough]];
        case cycleTrack: m.driver.circuit=cycleCircuit(m.driver.circuit);refresh();break;
        case route:
            if(hit.index<circuits.size()) {
                m.driver.circuit=circuits[hit.index];
                refresh();
                m.page=GaragePage::cars;
            }
            break;
        case mode: m.choice=unsigned(m.session.mode);m.page=GaragePage::format;break;
        case rule:
            if(hit.index<3) m.session.mode=Discipline(m.choice=hit.index);
            break;
        case lapCount: m.session.length(hit.index? -1:1);break;
        case difficulty: m.session.pace(hit.index? -1:1);break;
        case lineup: if(m.session.racing()) m.session.mixed=!m.session.mixed;break;
        case done: m.page=GaragePage::cars;break;
        case ghost: if(m.session.timed()) m.ghost=nextGhost(m.ghost);break;
        case light: m.light=Light((unsigned(m.light)+1)%3);break;
        case driver:
            if(db_ && m.firstDriver+hit.index<m.profiles.size())
                select(db_->selectDriver(m.profiles[m.firstDriver+hit.index].driver.id));
            break;
        case add: edit(false);break;
        case rename: edit(true);break;
        case previous: case next: {
            bool pilots=m.page==GaragePage::drivers;
            bool prizes=m.page==GaragePage::awards;
            unsigned page=pilots?m.driverRows:prizes?m.awardRows:m.lapRows;
            unsigned first=pilots?m.firstDriver:prizes?m.firstAward:m.firstLap;
            if(hit.action==previous && first==0) break;
            first=hit.action==previous?first-page:first+page;
            if(first>=(pilots?m.profiles.size():prizes?m.awards.total:m.history.total)) break;
            if(pilots) m.firstDriver=m.driverCursor=first;
            else refresh(first);
            break;
        }
        case character: this->character(hit.index);break;
        case erase:
            if(m.replaceName) m.input.clear();
            else eraseLast(m.input);
            m.replaceName=false;
            break;
        case space: text(" ");break;
        case shift: m.lower=!m.lower;break;
        case accept:
            if(!db_ || !m.editing()) break;
            if(m.page==GaragePage::create) {
                auto created=db_->create(m.input);
                m.input.clear();
                select(std::move(created));
            } else {
                db_->rename(m.driver.id,m.input);
                m.driver.name=std::move(m.input);
                this->drivers();
            }
            break;
        case lap:
            if(hit.index<m.history.laps.size()) {m.lapCursor=hit.index;m.page=GaragePage::lap;}
            break;
        case back:
            if(m.editing()) {m.input.clear();this->drivers();}
            else if(m.page==GaragePage::lap) m.page=GaragePage::history;
            else if(m.page==GaragePage::drivers) m.page=returnPage_;
            else if(m.page!=GaragePage::cars) m.page=GaragePage::cars;
            else if(m.canResume) return Result::resume;
            break;
        case resume: if(m.canResume) return Result::resume;break;
        case start:
            if(db_) db_->choose(m.key());
            return Result::drive;
        default:break;
        }
    } catch(const std::invalid_argument& ex) {m.message=ex.what();}
      catch(const std::exception& ex) {error(ex);}
    return Result::stay;
}
Garage::Result Garage::key(Key key,bool pad) {
    using enum GarageAction;
    auto& m=menu_;
    auto fire=[&](GarageAction action,unsigned i=0){return choose({action,i});};
    if(key==Key::pause) return fire(back);
    if(m.editing()) {
        int col=m.letter<40?int(m.letter%10):int(m.letter-40)*3;
        int row=m.letter<40?int(m.letter/10):4;
        switch(key) {
        case Key::left: case Key::right: {
            int n=row==4?4:10;
            m.letter=row*10+(int(m.letter)%n+n+(key==Key::left?-1:1))%n;
            break;
        }
        case Key::up: case Key::down:
            row=(row+5+(key==Key::up?-1:1))%5;
            m.letter=unsigned(row*10+(row==4?col/3:col));
            break;
        case Key::erase:case Key::times:return fire(erase);
        case Key::mode:return fire(space);
        case Key::track:return fire(shift);
        case Key::garage:return fire(accept);
        case Key::confirm:
            if(!pad) return fire(accept);
            return m.letter<40?fire(character,m.letter):fire(lastRow[m.letter-40]);
        default:break;
        }
        return Result::stay;
    }
    if(key==Key::settings || (pad && key==Key::garage && m.page==GaragePage::cars))
        return fire(m.page==GaragePage::settings?done:settings);
    if(key==Key::garage) return fire(home);
    if(key==Key::drivers) return fire(drivers);
    if(key==Key::inspect || (pad && key==Key::track && m.page==GaragePage::drivers))
        return fire(m.page==GaragePage::awards?home:awards);
    if(m.page==GaragePage::awards) {
        if(key==Key::up || (pad && key==Key::track)) return fire(drivers);
        if(key==Key::left) return fire(previous);
        if(key==Key::right) return fire(next);
        if(key==Key::confirm) return fire(done);
        return Result::stay;
    }
    if(m.page==GaragePage::settings) {
        if(key==Key::up || key==Key::down) {
            m.choice=(m.choice+(key==Key::up?7u:1u))%8;
        } else if(key==Key::right && m.choice<3) m.choice+=3;
        else if(key==Key::left && m.choice>=3) m.choice=unsigned(m.session.weather);
        else if(key==Key::confirm) {
            if(m.choice<3) return fire(weather,m.choice);
            if(m.choice<7) return fire(aid,m.choice-3);
            return fire(done);
        }
        return Result::stay;
    }
    if(m.page==GaragePage::routes || m.page==GaragePage::format) {
        bool routes=m.page==GaragePage::routes;
        if(key==Key::left || key==Key::right || (routes && key==Key::track) || (!routes && key==Key::mode)) {
            m.choice=(m.choice+(key==Key::left?2u:1u))%3;
            if(!routes) return fire(rule,m.choice);
        }
        if(!routes && m.session.racing()) {
            if(key==Key::up || key==Key::track) return fire(lapCount);
            if(key==Key::down || key==Key::light) return fire(difficulty);
            if(key==Key::ghost || (pad && key==Key::times)) return fire(lineup);
        }
        if(key==Key::confirm) return routes?fire(route,m.choice):fire(done);
        return Result::stay;
    }
    if(m.page==GaragePage::lap) {
        if(key==Key::confirm || key==Key::times) return fire(back);
        if(key==Key::left || key==Key::right) {
            int size=int(m.history.laps.size());
            if(size) return fire(lap,(int(m.lapCursor)+size+(key==Key::left?-1:1))%size);
        }
        return Result::stay;
    }
    if(m.page==GaragePage::drivers) {
        if(key==Key::add || key==Key::mode) return fire(add);
        if(key==Key::reset || key==Key::times) return fire(rename);
        if(key==Key::up || key==Key::down) moveCursor(key==Key::up?-1:1);
        if(key==Key::left || key==Key::right) return fire(key==Key::left?previous:next);
        if(key==Key::confirm) return fire(driver,m.driverCursor-m.firstDriver);
        return Result::stay;
    }
    if(key==Key::track) return fire(cycleTrack);
    if(key==Key::left || key==Key::right) return fire(key==Key::left?previousCar:nextCar);
    if(m.page==GaragePage::history) {
        if(key==Key::up || key==Key::down) moveCursor(key==Key::up?-1:1);
        if(key==Key::low || key==Key::light) return fire(previous);
        if(key==Key::medium || key==Key::mode) return fire(next);
        if(key==Key::confirm) return fire(lap,m.lapCursor);
        if(key==Key::times) return fire(home);
    } else {
        if(key==Key::up) return fire(drivers);
        if(key==Key::ghost || (pad && key==Key::times)) return fire(m.session.racing()?mode:ghost);
        if(key==Key::down || key==Key::times) return fire(history);
        if(key==Key::mode) return fire(mode);
        if(key==Key::light) return fire(light);
        if(key==Key::confirm) return fire(start);
        if(key==Key::camera) rotate(-.125f);
    }
    return Result::stay;
}
}
