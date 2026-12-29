#include "Garage.hpp"
#include <stdexcept>

namespace autodromo {
void Garage::pollTest() {
    if(!menu_.testing() || menu_.measured()) return;
    // One worker owns a copy of the test inputs. Never capture the menu
    // or the player's live Vehicle, even if a race launches mid-trial.
    if(trial_.valid()) {
        if(trial_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
        if(cache_.size()>=24) cache_.erase(cache_.begin());
        cache_.push_back(trial_.get());
    }
    for(unsigned i=0;i<2;++i) {
        auto rig=menu_.rigFor(i);
        auto match=std::ranges::find(cache_,rig,&Hub::Trial::rig);
        if(match!=cache_.end()) {
            menu_.hub.trials[i]=*match;
            continue;
        }
        try {
            trial_=std::async(std::launch::async,[rig] {
                try {return Hub::Trial{rig,rig.measure()};}
                catch(const std::exception&) {return Hub::Trial{rig};}
            });
        } catch(const std::system_error&) {
            menu_.hub.trials[i]=Hub::Trial{rig};
            continue;
        }
        return;
    }
}

void Garage::selectCar(Car selected) {
    auto& m=menu_;
    if(m.driver.car!=selected) {
        m.driver.car=selected;
        m.transition=float(direction_?direction_:1);
        began_=Clock::now();
        refresh();
        auto& owned=m.hub.stable.car(selected);
        m.session.setup=owned.setup;
        m.session.paint=owned.paint;
    }
}

void Garage::adjust(int step) {
    auto& m=menu_;
    auto& hub=m.hub;
    auto& setup=m.session.setup;
    auto& livery=m.session.paint;
    auto& rules=m.session.weekend;
    auto cycle=[&](unsigned value,unsigned count){return (value+count+step)%count;};
    auto bounded=[&](int value,int lo,int hi,int amount=1){return std::clamp(value+step*amount,lo,hi);};
    switch(hub.tab) {
        case HubTab::online:selectStanding(step);return;
        case HubTab::cups:
            if(hub.records()) {
                unsigned count=unsigned(hub.stable.archive.at(hub.row).size())+1;
                hub.seasonsBack=(hub.seasonsBack+count-step)%count;
            }
            return;
        case HubTab::school:
            if(hub.advanced) hub.tier=cycle(hub.tier,3);
            return;
        case HubTab::workshop:
            if(hub.advanced) {
                auto& t=setup.tune;
                auto& value=t.*ChassisSettings::controls().at(hub.row);
                if(hub.row==1 && (setup.cold(2)+5*step<165 || setup.cold(2)+5*step>245)) break;
                value=bounded(value,-4,4);
                break;
            }
            switch(hub.row) {
                case 0:
                    if(spec(m.driver.car).electric()) throw std::invalid_argument("El Arco E usa una relación fija");
                    setup.transmission=Transmission(cycle(unsigned(setup.transmission),3));
                    break;
                case 1:setup.springs=bounded(setup.springs,-2,2);break;
                case 2:setup.differential=bounded(setup.differential,-2,2);break;
                case 3:setup.wing=bounded(setup.wing,-2,2);break;
                case 4: {
                    int offset=5*setup.tune.rearPressure;
                    setup.pressure=unsigned(bounded(int(setup.pressure),165-std::min(0,offset),245-std::max(0,offset),5));
                    break;
                }
                case 5:
                    if(spec(m.driver.car).electric()) throw std::invalid_argument("El Arco E sale con carga completa");
                    setup.fuel=unsigned(bounded(int(setup.fuel),1,48,4));
                    break;
                case 6:setup.compound=nextCompound(setup.compound,false,step);break;
                case 7:setup={};break;
            }
            break;
        case HubTab::design:
            switch(hub.row) {
                case 0:livery.color=cycle(livery.color,paints.size());break;
                case 1:livery.design=cycle(livery.design,decals.size());break;
                case 2:livery.number=1+cycle(livery.number-1,99);break;
                case 3:
                    if(m.session.sponsor) throw std::invalid_argument("El equipo exige un dorsal visible");
                    livery.badge=cycle(livery.badge,badges.size());
                    break;
                case 4:livery.finish=cycle(livery.finish,paintFinishes.size());break;
                case 5:livery.accent=cycle(livery.accent,paints.size());break;
                case 6:livery.rims=cycle(livery.rims,paints.size());break;
                case 7:livery.calipers=cycle(livery.calipers,paints.size());break;
            }
            break;
        case HubTab::rules:
            switch(hub.row) {
                case 0:rules.qualifying=!rules.qualifying;break;
                case 1:{
                    int next=cycle(rules.byClass?2:m.session.mixed?1:0,3);
                    m.session.mixed=next==1;
                    rules.byClass=next==2;
                    break;
                }
                case 2:rules.stewards=!rules.stewards;break;
                case 3:{
                    unsigned next=cycle(rules.strategy?1+unsigned(rules.pit):0,5);
                    rules.strategy=next>0;
                    rules.pit=next?PitPlan(next-1):PitPlan::balanced;
                    break;
                }
                case 4:rules.changing=!rules.changing;break;
                case 5:m.session.length(step);break;
                case 6:m.session.pace(step);break;
                case 7:rules.tires=nextCompound(rules.tires,true,step);break;
            }
            return;
        default:return;
    }
    if(db_) {
        db_->equip(m.driver.id,m.driver.car,setup,livery);
        hub.stable=db_->stable(m.driver.id);
    }
}

Garage::Result Garage::embark() {
    auto& m=menu_;
    auto& hub=m.hub;
    auto pilot=m.driver.id;
    auto model=m.driver.car;
    auto event=hub.event();
    auto& account=hub.stable;
    if(hub.records()) {
        hub.advanced=false;
        hub.seasonsBack=0;
        return Result::stay;
    }
    if(hub.tab==HubTab::design || hub.tab==HubTab::workshop) {
        if(db_) db_->equip(pilot,model,m.session.setup,m.session.paint);
        m.page=GaragePage::cars;
        return Result::stay;
    }
    if(hub.tab==HubTab::rules) {
        m.session.mode=Discipline::race;
        m.session.event={};
        if(db_) db_->choose(m.key());
        return Result::drive;
    }
    if(!db_) throw std::invalid_argument("Selecciona un piloto con almacenamiento local");
    if(hub.tab==HubTab::dealer) {
        const auto& owned=account.car(model);
        if(hub.row<cars.size()) {
            if(owned.owned) {
                m.page=GaragePage::cars;
                return Result::stay;
            }
            db_->buy(pilot,model,Item::car);
            m.message="Compra completada. Ya puedes competir con este auto.";
        } else {
            unsigned bit=1u<<(hub.row-cars.size());
            if(owned.upgrades&bit) {
                auto setup=m.session.setup;
                setup.upgrades^=bit;
                db_->equip(pilot,model,setup,m.session.paint);
                m.message=setup.upgrades&bit?"Mejora instalada":"Mejora guardada en el taller";
            } else {
                db_->buy(pilot,model,Item(bit));
                m.message="Mejora comprada e instalada";
            }
        }
        refresh();
        m.session.setup=account.car(model).setup;
        return Result::stay;
    }
    if(hub.tab==HubTab::teams) {
        db_->sign(pilot,hub.row+1);
        m.message="Contrato firmado para tres carreras con comisarios";
        refresh();
        return Result::stay;
    }
    if(hub.tab==HubTab::online) return leagueAction();
    if(event.series()) {
        if(event.round==3) {
            db_->newSeason(pilot,event.kind);
            refresh();
            m.message="Nueva temporada lista";
            return Result::stay;
        }
        if(!account.car(model).owned) throw std::invalid_argument("Elige un auto propio en Tienda. El Cala R4 ya es tuyo.");
        if(!account.eligible(event,model))
            throw std::invalid_argument(hub.row?"Completa la Copa del Pacífico y consigue la licencia A":"Consigue la licencia C en Escuela");
        auto stage=meeting(event);
        m.driver.circuit=stage.circuit;
        m.session.mode=Discipline::race;
        m.session.level=stage.skill;
        m.session.weather=stage.weather;
        m.session.laps=stage.laps;
        m.session.mixed=false;
        auto chosen=m.session.weekend;
        m.session.weekend={true,true,true,stage.laps>1,stage.evolving,chosen.pit,chosen.seed,chosen.tires};
    } else if(event.kind==EventKind::exercise) {
        auto target=objective(event);
        selectCar(target.car);
        m.driver.circuit=target.circuit;
        m.session.weather=target.weather;
        m.session.mode=Discipline::timeTrial;
        m.session.weekend={};
        m.session.setup={};
        m.session.aids={true,true,false,true};
        m.session.event=event;
        // A borrowed lesson car never overwrites the active garage preset.
        return Result::drive;
    } else if(event.againstClock()) {
        if(!account.eligible(event,model)) throw std::invalid_argument("Supera la licencia anterior");
        auto target=objective(event);
        selectCar(target.car);
        m.driver.circuit=target.circuit;
        m.session.weather=target.weather;
        m.session.mode=Discipline::timeTrial;
        m.session.weekend={};
        m.session.setup=m.session.setup.stock();
        if(event.kind==EventKind::school) m.session.aids={true,true,false,true};
    } else return Result::stay;
    m.session.event=event;
    db_->choose(m.key());
    return Result::drive;
}
}
