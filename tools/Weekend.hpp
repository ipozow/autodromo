#pragma once

// A showcase made entirely from the game. Every shot comes from the fixed
// step simulation, the live garage, or the in-game TV timeline. A contact
// sheet mode can check individual cuts without opening either video encoder.
struct Courses {
    const char* root;
    std::array<std::unique_ptr<Track>,circuits.size()> tracks{};
    const Track& get(Circuit id) {
        auto& track=tracks[unsigned(id)];
        if(!track) track=std::make_unique<Track>(id,root);
        return *track;
    }
    const Track& at(Circuit id) const {return *tracks.at(unsigned(id));}
};

class WeekendFilm {
    Courses& courses;
    Reel shots;
    PitRadio radio;
    static float fade(int i,int n) {
        return saturate(i/4.f)*saturate((n-1-i)/5.f);
    }
    void append(const Request& req,float gain,const char* name) {
        auto& shot=shots.emplace_back(req,gain);
        if(name) shot.cut=name;
        if(req.traffic) {
            shot.trails=std::make_unique<RivalTrails>(*req.traffic);
            shot.view.traffic=shot.trails.get();
        }
    }
    static Request driving(const Track& course,const SessionConfig& settings,Car model,Light light) {
        auto view=baseView(course);
        view.selectedLight=light;
        view.car=model;
        view.session=settings;
        return view;
    }
    void drive(const char* name,LapRun& run,Request view,int frames,Camera camera,bool hud,bool continuous=false) {
        view.camera=camera;
        view.hud=hud;
        RivalTrails wakes;
        for(int i=0;i<frames;++i) {
            for(int j=0;j<FixedClock::hz/fps;++j) run.step();
            view.time=float(run.ticks)/FixedClock::hz;
            view.pose=run.car.state();
            view.trail=run.wake();
            view.rubber=run.rubber.snapshot();
            view.race=run.field();
            view.paused=view.race.complete();
            view.trial=run.trial.read();
            view.radio=radio.update(view);
            if(run.race) {
                run.race->readTrails(wakes);
                view.traffic=&wakes;
            }
            append(view,continuous?1:fade(i,frames),i==0?name:nullptr);
        }
    }
    void tv(const char* name,LapRun& run,const Request& base,double from,int frames,Lens lens,
            bool hud=false,unsigned subject=0,unsigned rate=2) {
        VideoFrame video;
        Playback replay{.active=true,.duration=run.tape.duration(),.subject=subject,.rate=rate,.lens=lens};
        for(int i=0;i<frames;++i) {
            replay.cursor=from+double(i)*replay.speed()/fps;
            if(replay.cursor<0 || replay.cursor>replay.duration ||
               !run.tape.read(courses.at(base.selected),replay,video))
                throw std::runtime_error(std::string("Fuera de la repetición en ")+name);
            auto view=tvView(base,video);
            view.rubber=run.rubber.snapshot();
            view.hud=hud;
            append(view,fade(i,frames),i==0?name:nullptr);
        }
    }
    Options design(const Track& course,const std::filesystem::path& folder) {
        Options opt;
        opt.resources=courses.root;
        opt.records=folder;
        opt.circuit=course.id();
        opt.circuitExplicit=opt.carExplicit=true;
        opt.view.car=Car::filo;
        opt.light=Light::afternoon;
        opt.session={Discipline::race,3,1,true};
        opt.session.weekend.stewards=opt.session.weekend.strategy=true;
        opt.session.weekend.pit=PitPlan::early;
        Garage::prepare(opt);
        if(!opt.driver) throw std::runtime_error("Falta el perfil de la presentación");
        // Earn the first licence and sign through the normal menus, in
        // this isolated profile only. No credits or prizes are injected.
        {
            Garage school(opt,course,false);
            school.key(Key::career);
            if(school.key(Key::confirm)!=Garage::Result::drive) throw std::runtime_error("Falta la primera lección");
            auto lesson=opt;
            school.apply(lesson);
            LapRun test(course,-43,true,folder,lesson.view.car,opt.driver,lesson.session);
            while(!test.trial.read().last && test.ticks<120*FixedClock::hz) test.step(test.car.benchmarkInput());
            test.trial.flush();
        }
        Garage garage(opt,course,false);
        garage.key(Key::career);
        garage.choose({GarageAction::section,unsigned(HubTab::teams)});
        garage.key(Key::confirm);
        if(!garage.view().session.sponsor) throw std::runtime_error("Falta el contrato con Bahía Racing");
        garage.choose({GarageAction::section,unsigned(HubTab::design)});
        garage.rotate(-.055f);
        Vehicle engine(course,opt.view.car);
        for(int i=0;i<228;++i) {
            if(i==34 || i==68 || i==117) garage.key(Key::right);
            if(i==104 || i==160) garage.key(Key::down);
            if(i==132 || i==144) garage.key(Key::right);
            if(i==168 || i==174 || i==180) garage.key(Key::right);
            garage.rotate(.00106f);
            auto req=driving(course,garage.view().session,opt.view.car,opt.light);
            req.paused=true;
            req.time=float(i)/fps;
            auto& shot=shots.emplace_back(req,.58f*saturate(i/32.f)*saturate((227-i)/5.f));
            if(i==0) shot.cut="01-pintura";
            shot.sound=driveSound(engine.state(),false,false,req.car);
            shot.menu=std::make_unique<GarageView>(garage.view());
            shot.view.garage=shot.menu.get();
        }
        garage.key(Key::confirm);
        garage.apply(opt);
        if(opt.session.paint==Livery{} || !opt.session.weekend.strategy)
            throw std::runtime_error("Faltan los reglajes de la presentación");
        return opt;
    }
    void coast(const std::filesystem::path& folder) {
        auto& track=courses.get(Circuit::bahia);
        auto options=design(track,folder);
        auto cfg=options.session;
        auto model=options.view.car;
        auto req=driving(track,cfg,model,options.light);
        std::snprintf(req.driver.data(),req.driver.size(),"%s",options.driverName.c_str());
        LapRun run(track,-43,false,{},model,0,cfg);
        run.seek(0,1.15);
        drive("02-salida",run,req,330,Camera::chase,true);
        drive("03-costa",run,req,156,Camera::quarter,false);
        while(!run.race->servicing() && run.ticks<110*FixedClock::hz) run.step();
        if(!run.race->servicing()) throw std::runtime_error("No se encontró el primer cambio de ruedas");
        auto start=run.ticks*FixedClock::period;
        tv("04-helicoptero",run,req,23.,148,Lens::helicopter);
        tv("05-carril",run,req,start-2.55,152,Lens::reverse);
        drive("06-boxes",run,req,356,Camera::chase,true);
        while(run.field().entries[0].serviceLeft>1.2) run.step();
        drive("07-relevo",run,req,230,Camera::chase,true);
        if(!run.field().entries[0].stops) throw std::runtime_error("No se completó la parada");
    }
    void forest() {
        auto& track=courses.get(Circuit::spa);
        {
            SessionConfig cfg{Discipline::race,1,1,true};
            LapRun run(track,-43,false,{},Car::filo,0,cfg);
            auto req=driving(track,cfg,Car::filo,Light::afternoon);
            run.seek(0,45);
            tv("08-duelo",run,req,10.7,246,Lens::director,true);
            tv("09-pista",run,req,25.5,145,Lens::rail,false,1);
        }
        {
            SessionConfig cfg{Discipline::race,3,1,true,Weather::storm};
            cfg.weekend.changing=true;
            LapRun run(track,-43,false,{},Car::arco,0,cfg);
            auto req=driving(track,cfg,Car::arco,Light::night);
            run.seek(0,6.25);
            drive("10-lluvia",run,req,214,Camera::cabin,false);
            drive("11-aspersion",run,req,187,Camera::chase,true);
            run.seek(0,12.);
            tv("12-nocturna",run,req,15.3,140,Lens::boom,false,1);
        }
    }
    void mountain() {
        auto& track=courses.get(Circuit::panorama);
        SessionConfig cfg{Discipline::race,1,1,false};
        cfg.weekend.stewards=true;
        auto req=driving(track,cfg,Car::bruma,Light::sunset);
        LapRun run(track,-43,false,{},Car::bruma,0,cfg);
        run.seek(0,59.1);
        drive("13-cima",run,req,241,Camera::cabin,false);
        drive("14-descenso",run,req,191,Camera::chase,true);
        while(!run.race->complete() && run.ticks<300*FixedClock::hz) run.step();
        if(!run.race->complete()) throw std::runtime_error("No se encontró la bandera de cuadros");
        tv("15-recta",run,req,96,162,Lens::trackside);
        auto end=run.field().entries[0].crossing+Race::startTicks*FixedClock::period;
        tv("16-meta",run,req,end-4.2,252,Lens::director,true);
        auto shot=req;
        shot.pose=run.car.state();
        shot.race=run.field();
        shot.paused=shot.program=shot.hud=true;
        shot.time=float(run.ticks)/FixedClock::hz;
        if(!shot.onPodium()) throw std::runtime_error("Llegada fuera del podio");
        const int frames=int(std::lround(Request::ceremonyLength*fps));
        for(int i=0;i<frames;++i) {
            shot.ceremony=(i+.01f)/fps;
            append(shot,1,i==0?"17-copa":i==151?"18-ganador":i==338?"19-podio":nullptr);
        }
        drive("20-clasificacion",run,req,140,Camera::chase,true);
    }
public:
    explicit WeekendFilm(Courses& tracks):courses(tracks) {}
    Reel incident() {
        // A missed braking point. Use player input, not scripted steering,
        // then play back the very same run from the trackside cameras.
        auto& track=courses.get(Circuit::spa);
        SessionConfig setup{Discipline::practice};
        LapRun run(track,-43,false,{},Car::filo,0,setup);
        auto view=driving(track,setup,Car::filo,Light::afternoon);
        view.camera=Camera::cabin;
        view.hud=false;
        unsigned impact=0;
        constexpr int interval=FixedClock::hz/fps;
        for(int i=0;i<19*fps && !run.retired();++i) {
            for(int j=0;j<interval;++j) run.step({1});
            view.pose=run.car.state();
            view.trail=run.wake();
            view.rubber=run.rubber.snapshot();
            view.time=float(run.ticks)/FixedClock::hz;
            if(view.pose.tumble.active && !impact) impact=unsigned(i);
            append(view,1.f,nullptr);
        }
        if(!impact || !run.retired() || !view.pose.tumble.inverted)
            throw std::runtime_error("No se produjo el vuelco de La Source");
        constexpr int before=112,after=169;
        if(impact<before || shots.size()<impact+after) throw std::runtime_error("Falta la aproximación");
        shots.erase(shots.begin()+impact+after,shots.end());
        shots.erase(shots.begin(),shots.begin()+impact-before);
        for(unsigned i=0;i<shots.size();++i) shots[i].gain=fade(int(i),int(shots.size()));
        shots.front().cut="01-frenada";
        shots[before].cut="02-contacto";
        double hit=double(impact+1)/fps;
        tv("03-lenta",run,view,hit-.81,218,Lens::boom,true,0,1);
        tv("04-vuelco",run,view,hit+.19,182,Lens::reverse,false,0,1);
        tv("05-final",run,view,hit+1.70,106,Lens::director,false);
        view.inspecting=view.retired=view.paused=true;
        view.trail={};
        view.camera=Camera::chase;
        view.hud=true;
        for(int i=0;i<144;++i) {
            float t=i/143.f;
            view.inspectionAngle=-.56f-.92f*t*t*(3-2*t);
            append(view,0,i?nullptr:"06-peritaje");
        }
        return std::move(shots);
    }
    Reel compose(const std::filesystem::path& folder) {
        shots.reserve(4300);
        coast(folder);
        forest();
        mountain();
        return std::move(shots);
    }
};
