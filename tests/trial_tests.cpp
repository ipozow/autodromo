#include "sim/TimeTrial.hpp"
#include "Check.hpp"
#include <bit>
#include <fstream>
#include <thread>
#include <chrono>
#include <unistd.h>

using namespace autodromo;
namespace {
constexpr double dt=FixedClock::period;
constexpr double tolerance=.00004;
void closeTo(double actual,double expected,double tol=tolerance) {
    if(std::abs(actual-expected)>tol) std::fprintf(stderr,"%.9f vs %.9f\n",actual,expected);
    CHECK(std::abs(actual-expected)<=tol);
}

void particlePhase() {
    auto compare=[](float x) {
        auto bits=[](float f){return std::bit_cast<std::uint32_t>(f);};
        CHECK(bits(TireTrail::phase(x))==bits(std::remainder(x,3.87f)));
    };
    // A half period switches which side of the contact the plume starts
    // on. Preserve signed zero and both neighbours of a rounding boundary.
    compare(-0.f);
    for(int i=-8500;i<=8500;++i) {
        compare(i*3.87f);
        float center=(i+.5f)*3.87f;
        compare(center);
        compare(std::nextafter(center,INFINITY));
        compare(std::nextafter(center,-INFINITY));
    }
}
void arrivalTime() {
    Trackside listener{{0,.62f,0},{1,0,0}};
    for(float speed:{0.f,34.3f,-34.3f,72.f,-72.f}) {
        // Linear motion at constant height. t + (100 + speed*t)/c = 1.
        auto result=listener.listen(1.,1./120,[&](double t) {
            CHECK(t>=0 && t<=1.);
            Pose p{};
            p.position.x=100+speed*float(t);
            p.rpm=1000+2000*float(t);
            return p;
        });
        closeTo(result.seconds,243./(343.+speed),.000002);
        closeTo(result.emitted.rpm,1000+2000*result.seconds,.001);
        closeTo(result.pan,1.);
        closeTo(result.rate,343./(343.+speed),.00001);
    }
    auto high=listener.listen(1.,1./120,[](double t) {
        Pose p{}; p.height=10+30*float(t); return p;
    });
    closeTo(high.seconds,333./373.);
    closeTo(high.pan,0.);
    closeTo(high.rate,343./373.);
    auto missing=listener.listen(.01,1./120,[](double){Pose p{};p.position.x=25;return p;});
    CHECK(missing.seconds<0);
}

void audibleTurns(const Track& track,const TimeTrial& trial) {
    unsigned cases=0;
    double maxError=0;
    for(unsigned i=1;i<=track.turns().size();++i) {
        auto mic=Trackside::at(track.at(track.turns()[i-1].apex));
        auto first=trial.review(GhostMode::previous,true,i,0);
        CHECK(first);
        const double start=first->timing.elapsed;
        float fastest=1,slowest=1;
        for(double t=0;t<first->clip.duration;t+=.05) {
            auto a=trial.review(GhostMode::previous,true,i,t);
            auto b=trial.review(GhostMode::hidden,true,i,t);
            CHECK(a && b);
            const auto& heard=a->clip.sound;
            CHECK(heard.seconds>=0 && heard.seconds<a->timing.elapsed);
            CHECK(heard.seconds==b->clip.sound.seconds && heard.pan==b->clip.sound.pan);
            CHECK(heard.rate==b->clip.sound.rate && std::abs(heard.pan)<=1);
            CHECK(heard.rate>=.75f && heard.rate<1.48f);
            double path=simd_distance(mic.eye,Trackside::source(heard.emitted));
            closeTo(path,heard.distance,.0001);
            auto error=std::abs(heard.seconds+path/Trackside::soundSpeed-a->timing.elapsed);
            maxError=std::max(error,maxError);
            if(heard.seconds>=start) {
                auto source=trial.review(GhostMode::previous,true,i,heard.seconds-start);
                CHECK(source && simd_distance(heard.emitted.position,source->car.position)<.002f);
                closeTo(heard.emitted.rpm,source->car.rpm,.1);
            }
            fastest=std::max(fastest,heard.rate);
            slowest=std::min(slowest,heard.rate);
            ++cases;
        }
        CHECK(fastest>1.015f && slowest<.985f);
    }
    std::printf("Trackside | %u arrivals | max residual %.2f us\n",cases,1.e6*maxError);
    CHECK(maxError<1./48000);
}

// Synthetic constant-speed reference. Distances here are exact binary fractions.
// A fractional tick at the line checks substep timing independently of physics.
struct Driver {
    const Track& track;
    TimeTrial trial;
    double position{-.0625};
    Pose pose{},sample{};
    Driver(const Track& t,std::filesystem::path folder={},RecordKey slot={},bool timed=true)
        :track(t),trial(t,timed,folder,slot.driver,slot.car,slot.weather,slot.aids) {
        pose=place();
        trial.start(wrapped(float(position),track.length()));
    }
    Pose place() const {
        auto st=track.at(float(position));
        Pose p=sample;
        p.position=st.point;
        p.height=st.height;
        p.heading=std::atan2(st.forward.x,-st.forward.y);
        p.roadPitch=std::atan(st.grade);
        p.roadRoll=std::atan(st.bank);
        for(auto& wheel:p.wheels) wheel.angle=std::remainder(float(position)/Vehicle::radius,tau);
        return p;
    }
    void step(double metres=.25) {
        auto a=pose;
        position+=metres;
        pose=place();
        pose.speed=metres/dt;
        trial.advance(wrapped(float(position),track.length()),a,pose);
    }
    void to(double s,double metres=.25) {
        while(position<s) step(metres);
    }
};

void categories(const Track& track,const std::filesystem::path& folder) {
    RecordBook db(folder);
    RecordKey key{1,Car::arco,track.id(),Weather::storm,{true,true,true,false}};
    db.choose(key);
    auto length=track.length();
    Pose sample{};
    sample.rpm=16340;
    sample.battery=.68f;
    sample.powerKW=-107.f;
    sample.damage={.01f,.25f,.75f,.12f,.16f,{0,.8f,.3f,.02f}};
    sample.tractionActive=true;
    sample.stabilityActive=true;
    sample.strike.deltaV=9; // transient debris must never replay
    constexpr std::array tire{0.f,22.f,300.f,91.51f};
    constexpr std::array brake{0.f,22.f,1500.f,518.74f};
    constexpr std::array deflation{0.f,1.f,.333f,.071f};
    constexpr std::array pickup{0.f,.19f,.6f,1.f};
    constexpr std::array effort{0.f,2575.f,3025.f,4675.f};
    for(unsigned i=0;i<4;++i) {
        sample.brakes[i]=BrakeContact::measure(1,effort[i]);
        sample.wheels[i].tireC=tire[i];
        sample.wheels[i].brakeC=brake[i];
        sample.wheels[i].deflation=deflation[i];
        sample.wheels[i].pickup=pickup[i];
        sample.wheels[i].load=16.f*std::array{0,9,530,1023}[i];
        sample.wheels[i].slip=i/3.f;
        if(i==3) sample.wheels[i].surface=Surface::runoff;
    }
    auto checkWheels=[&](const Pose& p) {
        CHECK(!p.strike.active() && !p.absActive && !p.torqueCut);
        for(unsigned i=0;i<4;++i) {
            CHECK(p.brakes[i].measured() && !p.brakes[i].release);
            closeTo(p.brakes[i].frictionNm(),100*std::round(effort[i]/100));
            closeTo(p.wheels[i].tireC,tire[i],1./6+.0001);
            closeTo(p.wheels[i].brakeC,brake[i],.2501);
            closeTo(p.wheels[i].deflation,deflation[i],.00049);
            closeTo(p.wheels[i].pickup,std::round(pickup[i]*7)/7);
            CHECK(p.wheels[i].load==sample.wheels[i].load);
            CHECK(p.wheels[i].surface==sample.wheels[i].surface);
            closeTo(p.wheels[i].slip,sample.wheels[i].slip);
        }
    };
    {
        Driver drive(track,folder,key);
        drive.sample=sample;
        drive.pose=drive.place();
        drive.to(length);
        drive.trial.flush();
        auto result=drive.trial.read();
        CHECK(result.reward==lapReward() && result.rewardLap==1);
        CHECK(drive.trial.read(defaultGhost,true).reward==Reward{});
        auto replay=drive.trial.review(defaultGhost,true,1,0);
        CHECK(replay && replay->timing.reward==Reward{});
        checkWheels(replay->car);
        CHECK(db.read(key,[](const LapTimes&,TapeView tape) {
            return tape.format==5 && !tape.keys.empty() && tape.keys.size()%232==0;
        }));
        drive.to(2*length,.125);
        drive.trial.flush();
        result=drive.trial.read();
        CHECK(!result.improved && result.reward==lapReward() && result.rewardLap==2);
        auto history=db.history(key);
        CHECK(history.total==2 && history.laps[0].event && history.laps[1].event);
        CHECK(history.laps[0].event!=history.laps[1].event);
        CHECK(db.save(key,history.laps)==Reward{} && db.history(key).total==2);
        CHECK((db.active().career==Career{80,4,0,0,0,2}));
        drive.trial.recover(result.distance);
        CHECK(!drive.trial.read().rewardLap);
    }
    // An impossible sample must fail before either the lap or its payment
    // reaches storage. In particular a NaN cannot be cast to an integer.
    {
        RecordKey invalid{1,Car::arco,track.id(),Weather::dry};
        Driver broken(track,folder,invalid);
        broken.sample.wheels[0].pickup=NAN;
        broken.to(length);
        broken.trial.flush();
        CHECK(broken.trial.read().storage==RecordStatus::failed);
        CHECK(!db.history(invalid).total && db.career(1).credits==80);
    }
    // All physical interventions share one category. The line alone does
    // not move a lap out of the manual category.
    key.aids={false,false,false,true};
    {
        Driver restored(track,folder,key);
        restored.to(8);
        auto live=restored.trial.read();
        CHECK(live.hasGhost && !live.rewardLap && live.reward==Reward{});
        CHECK(live.ghost.gear==1 && live.ghost.rpm==sample.rpm);
        CHECK(live.ghost.battery==sample.battery && live.ghost.powerKW==sample.powerKW);
        CHECK(live.ghost.damage==sample.damage && live.ghost.tractionActive && live.ghost.stabilityActive);
        CHECK(!live.ghost.absActive);
        checkWheels(live.ghost);
    }
    for(auto weather:{Weather::dry,Weather::rain,Weather::storm}) for(bool assisted:{false,true}) {
        if(weather==Weather::storm && assisted) continue;
        RecordKey slot{key.driver,key.car,key.circuit,weather,{true,assisted,false,false}};
        db.choose(slot);
        CHECK(!db.drivers()[0].laps && !db.history(slot).total);
        Driver fresh(track,folder,slot);
        CHECK(!fresh.trial.read().best);
        fresh.to(length,.125+.03125*(unsigned(weather)*2+assisted));
        fresh.trial.flush();
        auto best=fresh.trial.read().best;
        CHECK(best>0 && db.drivers()[0].best==best && db.drivers()[0].laps==1);
        slot.aids.line=false;
        CHECK(db.history(slot).best==best && db.history(key).total==2);
        CHECK(TimeTrial(track,true,folder,1,key.car,weather,slot.aids).read().best==best);
    }
    CHECK((db.career(key.driver)==Career{280,14,0,0,0,7}));
    auto other=db.create("Otro");
    key.driver=other.id;
    {
        Driver interrupted(track,folder,key);
        interrupted.to(200);
        interrupted.trial.recover(interrupted.trial.read().distance);
        interrupted.to(length);
        interrupted.sample.damage.drive=1;
        interrupted.to(2*length);
        interrupted.trial.flush();
        CHECK(interrupted.trial.read().phase==TrialPhase::invalid);
        Driver practice(track,folder,key,false);
        practice.to(length);
        practice.trial.flush();
        CHECK(practice.trial.read().phase==TrialPhase::practice);
    }
    CHECK(!db.history(key).total && db.active().career==Career{});
}

void phases(const Track& track) {
    Driver d(track);
    CHECK(d.trial.read().phase==TrialPhase::approach);
    CHECK(!d.trial.read(GhostMode::previous,true).completed);
    CHECK(!d.trial.review(GhostMode::previous,true,1,0));
    d.step();
    auto v=d.trial.read();
    CHECK(v.lap==1 && v.phase==TrialPhase::timed && !v.hasGhost);
    closeTo(v.elapsed,.75*dt);
    for(unsigned i=0;i<140;++i) d.step(-.25);
    CHECK(d.trial.read().wrongWay);
    d.to(40);
    v=d.trial.read();
    CHECK(v.lap==1 && !v.wrongWay && v.best==0 && v.last==0);
    closeTo(v.elapsed,280*dt+d.position/60.,.00005);
    d.trial.recover(v.distance);
    CHECK(d.trial.read().phase==TrialPhase::invalid);
    CHECK(d.trial.read().invalid==TrialInvalid::recovery);
    d.to(track.length()+1);
    CHECK(d.trial.lap()==2 && d.trial.read().best==0 && !d.trial.read().hasGhost);
    d.step(40);
    CHECK(d.trial.read().phase==TrialPhase::invalid);
    CHECK(d.trial.read().invalid==TrialInvalid::discontinuity);
    TimeTrial free(track,false);
    free.start(track.length()-.05f);
    free.advance(.05f,d.pose,d.pose);
    free.recover(14);
    CHECK(free.lap()==0 && free.read().phase==TrialPhase::practice);
}
void limitContacts(const Track& track) {
    constexpr unsigned ticks=FixedClock::hz/4;
    // Each painted grid slot and the enlarged pit straight are legal.
    auto grid=startingGrid(track.id());
    Vehicle car(track);
    for(unsigned position=0;position<6;++position) {
        car.reset(grid.station(position),grid.offset(position));
        TimeTrial start(track);
        start.start(car.contact().road.distance);
        for(unsigned i=0;i<12*FixedClock::hz;++i) {
            car.step(i<ticks?Controls{.brake=1}:car.benchmarkInput());
            start.advance(car);
            if(start.lap() && start.read().elapsed>.3) break;
        }
        CHECK(start.read().phase==TrialPhase::timed && start.read().invalid==TrialInvalid::none);
    }
    Driver d(track);
    d.to(track.length()+4.);
    const auto prior=d.trial.read().best;
    CHECK(prior>0);
    auto where=d.trial.read().distance;
    auto hold=[&](const Pose& pose,unsigned count) {
        while(count--) d.trial.advance(where,pose,pose);
    };
    auto width=track.at(where).width;
    car.reset(where,width);
    hold(car.state(),2*ticks); // half the car on the kerb
    auto edge=width+Track::kerbWidth+Vehicle::halfAxle;
    car.reset(where,edge+.06f);
    for(auto& tire:car.state().wheels) CHECK(tire.surface!=Surface::asphalt && tire.surface!=Surface::kerb);
    hold(car.state(),2*ticks); // the inner tire still overlaps the edge
    car.reset(where,edge+.36f);
    auto outside=car.state();
    hold(outside,ticks-1);
    auto touching=outside;
    touching.wheels[0].surface=Surface::kerb;
    touching.wheels[0].load=0; // unloading a wheel cannot cause a penalty
    hold(touching,1);
    hold(outside,ticks-1);
    CHECK(d.trial.read().phase==TrialPhase::timed);
    hold(outside,1);
    auto invalid=d.trial.read();
    CHECK(invalid.phase==TrialPhase::invalid && invalid.invalid==TrialInvalid::limits);
    CHECK(!invalid.hasGhost && invalid.best==prior && invalid.last==prior && !invalid.reward.credits);
    auto completed=d.trial.read(GhostMode::best,true);
    CHECK(completed.completed && completed.elapsed==prior && completed.invalid==TrialInvalid::none);
    d.to(2.*track.length());
    CHECK(d.trial.read().phase==TrialPhase::timed && d.trial.read().invalid==TrialInvalid::none);
    CHECK(d.trial.read().hasGhost && d.trial.read().best==prior);
    CHECK(!d.trial.read().justFinished && d.trial.read().last==prior);

    // A violation expiring on the finish tick must neither count this
    // crossing twice nor make the next lap disappear.
    Driver atLine(track);
    atLine.to(track.length()-.4);
    where=atLine.trial.read().distance;
    car.reset(where,edge+.36f);
    for(unsigned i=1;i<ticks;++i) atLine.trial.advance(where,car.state(),car.state());
    CHECK(atLine.trial.read().phase==TrialPhase::timed);
    atLine.trial.advance(.01f,car.state(),car.state());
    auto next=atLine.trial.read();
    CHECK(next.phase==TrialPhase::timed && next.lap==2 && !next.last && !next.best);
    CHECK(!next.justFinished);
}
void laSource(const Track& spa,const std::filesystem::path& folder) {
    RecordBook db(folder);
    RecordKey key{1,Car::bruma,spa.id()};
    auto drive=[&](float line,bool invalid) {
        Vehicle car(spa,key.car);
        TimeTrial trial(spa,true,folder,key.driver,key.car);
        trial.start(car.contact().road.distance);
        bool cut=false;
        for(int tick=0;tick<300*FixedClock::hz && trial.lap()<2;++tick) {
            // Same accelerator and steering controller for all three laps.
            // Move its target inwards only on the approach to La Source.
            float look=car.contact().road.distance+7+std::max(0.f,car.state().speed)*.63f;
            float t=saturate((std::abs(look-spa.turns().front().apex)-8)/45);
            car.step(car.benchmarkInput(1,line*(1-t*t*(3-2*t))));
            trial.advance(car);
            CHECK(!car.state().impact);
            auto state=trial.read();
            if(state.phase==TrialPhase::invalid) {
                CHECK(state.invalid==TrialInvalid::limits);
                cut=true;
            }
        }
        trial.flush();
        auto end=trial.read();
        CHECK(end.lap==2 && cut==invalid && end.invalid==TrialInvalid::none);
        CHECK(end.justFinished==!invalid);
        CHECK(end.reward==(invalid?Reward{}:lapReward()));
        CHECK(end.hasGhost && end.storage==RecordStatus::saved);
        return end;
    };
    auto baseline=drive(0,false);
    auto rejected=drive(10,true);
    CHECK(rejected.best==baseline.last && !rejected.last && db.career(1).laps==1);
    CHECK(db.history(key).total==1 && db.recentAwards(1).size()==1);
    CHECK(TimeTrial(spa,true,folder,1).read().best==baseline.last);
    auto clean=drive(6,false);
    CHECK(clean.last>0 && clean.last<baseline.last && clean.best==clean.last);
    CHECK(db.history(key).total==2 && db.recentAwards(1).size()==2);
    CHECK(TimeTrial(spa,true,folder,1).read().best==clean.last);
}
void replayContacts(const Track& track) {
    Driver d(track);
    constexpr std::array pressure{1.f,.985f,.66f,0.f};
    double apex=track.turns().front().apex;
    d.to(apex-35);
    while(d.position<apex+21) {
        auto a=d.pose;
        d.position+=.25;
        auto p=d.place();
        p.speed=60; p.throttle=.36f; p.torqueCut=true;
        p.absActive=true;
        p.impact=.66f; p.impactPan=-.31f;
        for(int j=0;j<4;++j) {
            p.wheels[j].load=3187+j*361+64.f*float(d.position-apex);
            p.wheels[j].surface=Surface(j==0?4:j);
            p.wheels[j].slip=.82f;
            float along=float(d.position-apex);
            p.wheels[j].tireC=77.f+4*j+.5f*along;
            p.wheels[j].brakeC=614.f+31*j-6.f*along;
            p.wheels[j].deflation=.36f+.05f*j+.01f*along;
            p.wheels[j].pickup=(2+j+(j>=2))/7.f;
            p.brakes[j]=BrakeContact::measure(pressure[j],500.f*(1+j));
        }
        d.trial.advance(float(d.position),a,p);
        d.pose=p;
    }
    d.to(apex+63);
    auto seek=[&](double cursor){return d.trial.review(GhostMode::previous,false,1,cursor,true);};
    auto replay=seek(2.7);
    CHECK(replay && replay->trail && replay->clip.trace && replay->car.torqueCut);
    CHECK(replay->car.absActive && !replay->car.tractionActive && !replay->car.stabilityActive);
    CHECK(!replay->clip.comparison);
    // Between consecutive 120 Hz keys a rolling wheel must not jump to
    // the next key's contact force up to half a metre ahead of its lift.
    for(int step=0;step<17;++step) {
        auto point=seek(2.7+step/1920.);
        CHECK(point);
        for(int j=0;j<4;++j)
            closeTo(point->car.wheels[j].load-replay->car.wheels[j].load,step*2.,.12);
    }
    CHECK(replay->clip.trace->apexGap==0);
    for(float gap:replay->clip.trace->gap) CHECK(gap==0);
    closeTo(replay->car.impact,.66);
    closeTo(replay->car.impactPan,-.31);
    for(int j=0;j<4;++j) {
        auto& tire=replay->car.wheels[j];
        auto brake=replay->car.brakes[j];
        CHECK(brake.measured() && bool(brake.release)==(pressure[j]<.99f));
        closeTo(brake.reduction(),1-pressure[j],.02);
        closeTo(brake.frictionNm(),500*(1+j));
        CHECK(tire.surface==Surface(j==0?4:j));
        // This synthetic lap starts a quarter-tick into the first step.
        // Reuse the force from the end of that step, 3/16 metre ahead.
        closeTo(tire.load,3187+j*361+64*(replay->timing.distance-apex+.1875),8.01);
        closeTo(tire.slip,.82,.002);
        auto along=replay->timing.distance-apex;
        closeTo(tire.tireC,77+4*j+.5*along,.168);
        closeTo(tire.brakeC,614+31*j-6*along,.252);
        closeTo(tire.deflation,.36+.05*j+.01*along,.0005);
        closeTo(tire.pickup,(2+j+(j>=2))/7.);
    }
    std::array<TireTrail::Segment,TireTrail::maxSegments> first,second;
    unsigned n=replay->trail->encode(first);
    CHECK(n>15 && !seek(.2)->trail);
    auto revisit=seek(2.7);
    CHECK(revisit->trail->encode(second)==n);
    for(unsigned i=0;i<n;++i) {
        CHECK(simd_distance(first[i].a,second[i].a)==0);
        CHECK(simd_distance(first[i].b,second[i].b)==0);
        CHECK(simd_distance(first[i].stamp,second[i].stamp)==0);
    }
}

void compare(const Track& track,const std::filesystem::path& folder) {
    Driver d(track,folder);
    const double L=track.length();
    auto split=track.sectors();
    for(unsigned i=0;i<track.turns().size();++i) {
        d.to(track.turns()[i].apex+56);
        auto v=d.trial.read();
        CHECK(!v.hasGhost && !v.reference && v.corner>=i+1 && v.cornerTime>0);
    }
    d.to(L);
    auto v=d.trial.read();
    CHECK(v.lap==2 && v.improved && v.hasGhost && !v.wrongWay);
    closeTo(v.elapsed,(d.position-L)/60.);
    closeTo(v.last,L/60.);
    closeTo(v.best,v.last);
    closeTo(v.lastTimes[0],split[0]/60.);
    closeTo(v.lastTimes[1],(split[1]-split[0])/60.);
    closeTo(v.lastTimes[2],(L-split[1])/60.);
    auto completed=d.trial.read(GhostMode::previous,true);
    CHECK(completed.completed && completed.lap==1 && completed.improved);
    CHECK(!completed.hasGhost && completed.last==0 && completed.best==0);
    closeTo(completed.elapsed,v.last);
    CHECK(!d.trial.review(GhostMode::previous,false,1,0));
    double start=d.position;
    double elapsed=v.elapsed;
    d.to(L+track.turns()[0].apex+63,.125);
    v=d.trial.read();
    CHECK(v.corner==1 && v.hasGhost);
    closeTo(v.cornerTime,120./30.);
    closeTo(v.cornerDelta,120./60.);
    closeTo(v.corners[0],v.cornerTime);
    closeTo(v.lastCorners[0],120./60.);
    closeTo(v.bestCorners[0],v.lastCorners[0]);
    CHECK(v.corners[1]==0 && v.lastCorners[1]>0);
    closeTo(v.elapsed,elapsed+(d.position-start)/30.);
    closeTo(v.delta,v.elapsed-(d.position-L)/60.);
    closeTo(v.ghostDistance,v.elapsed*60.,.004);
    auto st=track.at(v.ghostDistance);
    CHECK(simd_distance(st.point,v.ghost.position)<.008f);
    CHECK(std::abs(v.ghost.height-st.height)<.002f);
    CHECK(std::abs(angleDiff(v.ghost.heading,std::atan2(st.forward.x,-st.forward.y)))<.002f);
    auto hidden=d.trial.read(GhostMode::hidden);
    CHECK(!hidden.hasGhost && hidden.delta==v.delta);
    CHECK(!hidden.inset && v.inset && !completed.inset);
    closeTo(v.inset->offset,v.cornerAge);
    closeTo(v.inset->duration,2.);
    auto same=d.trial.review(GhostMode::previous,false,1,1.6+v.cornerAge);
    CHECK(same && !same->timing.inset);
    CHECK(simd_distance(v.inset->car.position,same->car.position)<.001f);
    CHECK(simd_distance(v.inset->ghost.position,same->timing.ghost.position)<.001f);
    CHECK(!d.trial.review(GhostMode::previous,false,0,0));
    CHECK(!d.trial.review(GhostMode::previous,false,2,0));
    CHECK(!d.trial.review(GhostMode::previous,false,1,-1));
    auto joined=d.trial.review(GhostMode::previous,false,1,1.6);
    CHECK(joined && joined->timing.hasGhost);
    // This driver is twice as slow. Absolute lap delta is already several
    // seconds, but both tapes must line up again at the corner's entry.
    closeTo(joined->timing.ghostDistance,track.turns()[0].apex-65,.002);
    closeTo(joined->timing.distance,joined->timing.ghostDistance,.002);
    closeTo(joined->clip.delta,0);
    auto behind=d.trial.review(GhostMode::best,false,1,2.6,true);
    CHECK(behind && behind->timing.hasGhost);
    closeTo(behind->timing.ghostDistance-behind->timing.distance,30,.004);
    closeTo(behind->clip.delta,.5);
    closeTo(behind->car.speed,30.);
    closeTo(behind->timing.ghost.speed,60.);
    closeTo(behind->clip.referenceKmh,216.f);
    CHECK(!joined->clip.trace && behind->clip.trace);
    const auto& trace=*behind->clip.trace;
    closeTo(trace.length,120.);
    closeTo(trace.apex,track.turns()[0].apex);
    for(unsigned i=0;i<trace.count;++i) {
        closeTo(trace.lap[i].kmh,108.);
        closeTo(trace.reference[i].kmh,216.);
        closeTo(trace.lap[i].lateral,0.,.01);
        closeTo(trace.gap[i],2.*i/(trace.count-1));
    }
    closeTo(trace.apexGap,65./60.);
    closeTo(trace.apexKmh,108.);
    closeTo(trace.referenceApexKmh,216.);
    closeTo(trace.gap.back()-trace.apexGap,55./60.);
    closeTo(behind->clip.turnTime,4.);
    closeTo(behind->clip.comparison,2.);
    auto loop=d.trial.review(GhostMode::hidden,false,1,2.6+behind->clip.duration);
    CHECK(loop && !loop->timing.hasGhost);
    closeTo(loop->timing.distance,behind->timing.distance);
    closeTo(d.trial.read().elapsed,v.elapsed);
    d.to(L+split[0]+.25,.125);
    v=d.trial.read();
    CHECK(v.sector==1 && v.splitAge<.1 && v.sectorTimes[0]>v.referenceTimes[0]);
    d.to(L+L*.6,.125);
    CHECK(!d.trial.read().hasGhost && d.trial.read().delta>0);
    d.to(2*L,.125);
    auto latest=d.trial.read(GhostMode::previous),best=d.trial.read();
    CHECK(best.mode==GhostMode::best && best.best<best.last);
    CHECK(latest.lap==3 && !latest.improved && latest.hasGhost && latest.best<latest.last);
    closeTo(latest.reference,latest.last);
    closeTo(best.reference,best.best);
    auto prior=d.trial.read(GhostMode::previous,true);
    CHECK(prior.completed && prior.lap==2 && !prior.improved);
    closeTo(prior.elapsed,latest.last);
    closeTo(prior.last,latest.best);
    closeTo(prior.delta,prior.elapsed-prior.last);
    auto archive=d.trial.review(GhostMode::previous,true,1,5.75);
    CHECK(archive && archive->timing.hasGhost);
    closeTo(archive->clip.delta,2.);
    d.to(2*L+45);
    CHECK(d.trial.read().ghostDistance>d.trial.read(GhostMode::previous).ghostDistance+18);
    d.to(3*L,.3125);
    auto record=d.trial.read();
    CHECK(record.lap==4 && record.improved && record.best==record.last && record.best<best.best);
    auto recent=d.trial.read(GhostMode::best,true);
    CHECK(recent.lap==3 && recent.improved);
    closeTo(recent.last,latest.last);
    closeTo(recent.best,best.best);
    closeTo(recent.delta,record.last-best.best);
    CHECK(recent.delta<0 && recent.last>recent.best);
    auto old=d.trial.review(GhostMode::previous,true,1,2.1,true);
    auto oldBest=d.trial.review(GhostMode::best,true,1,2.1,true);
    CHECK(old && oldBest && old->timing.hasGhost && oldBest->timing.hasGhost);
    closeTo(old->clip.comparison,4.);
    closeTo(oldBest->clip.comparison,2.);
    for(auto replay:{&*old,&*oldBest}) {
        CHECK(replay->clip.trace && replay->clip.trace->apexGap<0);
        closeTo(replay->clip.trace->gap.back(),replay->timing.cornerDelta);
        closeTo(replay->clip.trace->gap.front(),0.);
    }
    CHECK(old->clip.trace->apexGap<oldBest->clip.trace->apexGap);
    d.trial.recover(record.distance);
    CHECK(!d.trial.review(GhostMode::previous,false,1,1.8));
    CHECK(d.trial.review(GhostMode::previous,true,1,1.8));
    std::printf("%s | S1 %.3f  S2 %.3f  S3 %.3f | %.3f | delta at turn 1 +%.3f\n",track.name(),
        record.lastTimes[0],record.lastTimes[1],record.lastTimes[2],record.best,hidden.cornerDelta);
}
void limit(const Track& track) {
    Driver d(track);
    d.to(1);
    for(unsigned i=0;i<TimeTrial::limitSeconds*FixedClock::hz;++i) d.step(0);
    CHECK(d.trial.read().phase==TrialPhase::invalid && !d.trial.read().last);
    CHECK(d.trial.read().invalid==TrialInvalid::timeout);
}
void persistence(const Track& track,const std::filesystem::path& folder) {
    auto name=folder/(track.mountain()?"mount-panorama.ghost":"bahia-clara.ghost");
    CHECK(std::filesystem::file_size(name)>10000);
    {
        Driver readBack(track,folder);
        readBack.step();
        auto fastest=readBack.trial.read();
        CHECK(fastest.best>0 && fastest.hasGhost && fastest.last==0);
        CHECK(!readBack.trial.read(GhostMode::previous).hasGhost);
        readBack.to(151);
        CHECK(readBack.trial.read(GhostMode::best).delta>0);
    }
    {
        std::fstream file(name,std::ios::in|std::ios::out|std::ios::binary);
        // Add one valid pickup level in the first contact without
        // changing the checksum. A format 5 file must reject the edit.
        constexpr auto offset=24+sizeof(LapTimes)+38*sizeof(float);
        float contact{};
        file.seekg(offset);
        file.read(reinterpret_cast<char*>(&contact),sizeof(contact));
        CHECK(file && contact>=0 && contact<float(1u<<21));
        contact+=float(1u<<21);
        file.seekp(offset);
        file.write(reinterpret_cast<const char*>(&contact),sizeof(contact));
        CHECK(file.good());
    }
    CHECK(TimeTrial(track,true,folder).read().best==0);
    std::filesystem::resize_file(name,11);
    CHECK(TimeTrial(track,true,folder).read().best==0);
    std::filesystem::remove(name);
}

void cadence(const Track& track) {
    for(double rate:{30.,60.,144.}) {
        Driver d(track);
        FixedClock clock;
        for(int i=0;i<rate*95;++i)
            clock.advance(1./rate,[&]{ d.step(); });
        auto v=d.trial.read();
        CHECK(clock.ticks()==95*FixedClock::hz);
        CHECK(v.lap==4 && v.hasGhost);
        closeTo(v.elapsed,95.-(.0625+3.*track.length())/60.);
        closeTo(v.delta,0);
        CHECK(simd_distance(v.ghost.position,d.pose.position)<.02f);
    }
}
void completeWrite(Driver& d,RecordStatus expected) {
    using namespace std::chrono_literals;
    auto limit=std::chrono::steady_clock::now()+10s;
    while(d.trial.read().storage==RecordStatus::saving && std::chrono::steady_clock::now()<limit) {
        d.step();
        std::this_thread::sleep_for(1ms);
    }
    CHECK(d.trial.read().storage==expected);
}
void liveRecord(const Track& track,const std::filesystem::path& folder) {
    auto path=folder/"mount-panorama.ghost";
    {
        Driver d(track,folder);
        CHECK(d.trial.read().storage==RecordStatus::memory);
        d.to(track.length());
        CHECK(d.trial.read().storage==RecordStatus::saving && d.trial.read().hasGhost);
        completeWrite(d,RecordStatus::saved);
        // The game is still running. A second reader can already replay the lap.
        Driver other(track,folder);
        other.to(10);
        auto lap=other.trial.read(GhostMode::best);
        CHECK(lap.storage==RecordStatus::saved && lap.hasGhost);
        closeTo(lap.best,d.trial.read().last);
        d.to(2.*track.length(),.125);
        CHECK(d.trial.read().storage==RecordStatus::saved && !d.trial.read().improved);
        // A regular file in place of a folder must not stop timing, destroy a
        // record, or prevent the driver from racing against the in-memory lap.
        Driver failed(track,path);
        failed.to(track.length());
        completeWrite(failed,RecordStatus::failed);
        CHECK(failed.trial.read().hasGhost);
    }
    CHECK(TimeTrial(track,true,folder).read().storage==RecordStatus::saved);
    std::filesystem::remove(path);
    CHECK(std::filesystem::is_empty(folder));
}
void realDriver(const Track& track,const std::filesystem::path& folder) {
    Vehicle car(track);
    TimeTrial trial(track,true,folder);
    trial.start(car.contact().road.distance);
    unsigned key=0;
    std::array<Pose,16> samples{};
    for(int i=0;i<520*FixedClock::hz && trial.lap()<3;++i) {
        car.step(car.benchmarkInput());
        trial.advance(car);
        auto v=trial.read();
        CHECK(v.phase!=TrialPhase::invalid && !v.wrongWay);
        if(v.lap==1 && key<samples.size() && v.elapsed>=10.+10*key)
            samples[key++]=car.state();
        if(v.lap==2 && v.elapsed>=10 && v.elapsed<170 && std::fmod(v.elapsed,10)<dt) {
            auto index=unsigned(v.elapsed/10)-1;
            CHECK(v.hasGhost && index<key && simd_distance(v.ghost.position,samples[index].position)<.35f);
            CHECK(std::abs(v.ghost.height-samples[index].height)<.05f);
        }
    }
    auto v=trial.read();
    CHECK(v.lap==3 && v.best>0 && v.last>0 && v.hasGhost && key==samples.size());
    audibleTurns(track,trial);
    std::printf("Two complete physics laps | last %.4f s best %.4f s\n",v.last,v.best);
}
}
int main(int argc,char** argv) {
    particlePhase();
    CHECK(argc==2);
    auto folder=std::filesystem::temp_directory_path()/("AutodromoTrials-"+std::to_string(getpid()));
    Track track(Circuit::panorama,argv[1]),bay,spa(Circuit::spa,argv[1]);
    arrivalTime();
    for(auto circuit:{&track,&bay,&spa}) limitContacts(*circuit);
    laSource(spa,folder/"limits");
    std::filesystem::remove_all(folder/"limits");
    categories(bay,folder/"weather");
    std::filesystem::remove_all(folder/"weather");
    phases(track);
    replayContacts(track);
    compare(track,folder);
    compare(bay,folder);
    persistence(track,folder);
    persistence(bay,folder);
    liveRecord(track,folder);
    cadence(bay);
    limit(track);
    realDriver(track,folder);
    auto result=TimeTrial(track,true,folder).read();
    CHECK(result.best>0 && result.storage==RecordStatus::saved);
    std::filesystem::remove(folder/"mount-panorama.ghost");
    std::filesystem::remove(folder);
}
