#include "Check.hpp"
#include "sim/LapRun.hpp"
#include "app/DriveSound.hpp"

using namespace autodromo;

namespace {
void network(const Track& track) {
    // Display ticks drift around 60 Hz, including a loss of contact.
    // A fresh host frame may arrive at the same tick as the result.
    RaceTape tape;
    std::array<TireTrail,2> tire{};
    RaceView grid{};
    grid.phase=RacePhase::racing;
    grid.participants=2;
    grid.order={1,0};
    grid.laps=1;
    Vehicle car(track,Car::filo);
    car.reset(55,1.8f);
    auto player=car.state();
    car.reset(57,-1.8f);
    auto other=car.state();
    auto push=[&](unsigned tick,bool end=false) {
        grid.seconds=double(tick)/FixedClock::hz;
        grid.opponents[0]=other;
        grid.opponents[0].position.x+=float(grid.seconds)*.3f;
        tape.duel(player,grid,tire,tick,end);
    };
    for(unsigned tick=0;tick<14520;tick+=(tick%7==0?5:4)) {
        if(tick>=12720 && tick<12960) continue;
        push(tick);
    }
    push(14521);
    grid.entries[1].retired=true;
    push(14521,true);
    push(14520); // late packet
    Playback playback{.active=true,.subject=1};
    playback.duration=tape.duration();
    CHECK(playback.duration==14521./240.);
    VideoFrame frame;
    for(double t:{.0001,2.,15.1,15.502,16.,33.,52.9,54.02,56.03,60.1,playback.duration}) {
        playback.cursor=t;
        CHECK(tape.read(track,playback,frame));
        CHECK(frame.camera.subject==1 && frame.camera.position==1 && frame.field.participants==2);
        CHECK(std::abs(frame.field.seconds-t)<1.e-5);
        CHECK(std::abs(frame.field.opponents[0].position.x-other.position.x-.3f*t)<.001);
    }
    CHECK(frame.field.entries[1].retired);
    playback.cursor=53.7;
    playback.subject=3;
    CHECK(tape.read(track,playback,frame));
    CHECK(frame.field.seconds<53 && frame.field.seconds>52.9 && !frame.camera.subject);
    CHECK(frame.camera.position==2 && !frame.field.entries[1].retired);
}
void replay(const Track& track) {
    SessionConfig cfg{Discipline::race,3,1,true,Weather::rain};
    cfg.weekend.changing=true;
    LapRun run(track,-43,false,{},Car::filo,0,cfg);
    Playback playback{.active=true};
    VideoFrame frame;
    CHECK(!run.tape.read(track,playback,frame));
    run.seek(0,8.);
    auto old=run.car.state();
    auto grid=run.field();
    run.seek(0,57.);
    auto current=run.car.state();
    auto ticks=run.ticks;
    CHECK(run.tape.duration()==65);
    playback.duration=run.tape.duration();
    for(auto lens:{Lens::director,Lens::rail,Lens::trackside,Lens::boom,Lens::reverse,Lens::helicopter}) {
        playback.lens=lens;
        for(unsigned i=0;i<fieldSize;++i) {
            playback.subject=i;
            for(auto seek:{32.,8.,7.975,63.875,0.,12.055,64.999,65.}) {
                playback.cursor=seek;
                CHECK(run.tape.read(track,playback,frame));
                auto& c=frame.camera;
                const auto& pose=i?frame.field.opponents[i-1]:frame.player;
                CHECK(c.subject==i && c.active && !c.still && c.duration==playback.duration);
                CHECK(std::isfinite(c.fov) && c.fov>=5.f && c.fov<90);
                CHECK(simd_distance(c.eye,c.aim)>2.7f && simd_distance(c.aim,Trackside::source(pose))<7.f);
                CHECK(c.position && c.position<=fieldSize);
                if(seek==8.) {
                    CHECK(simd_distance(frame.player.position,old.position)<.0001f);
                    if(i) CHECK(simd_distance(pose.position,grid.opponents[i-1].position)<.0001f);
                    CHECK(std::abs(frame.field.seconds-grid.seconds)<1.e-6);
                }
                if(seek==65.) CHECK(simd_distance(frame.player.position,current.position)<.0001f);
                Request base;
                base.session=cfg;base.car=Car::filo;
                auto view=tvView(base,frame);
                CHECK(!rearOverlay(view) && !view.trial.hasGhost && view.tv.subject==i && view.traffic);
                auto audio=driveSound(view,&track);
                CHECK(audio.trackside && audio.car==frame.field.entries[i].model);
            }
        }
    }
    CHECK(run.ticks==ticks && simd_equal(current.position,run.car.state().position));
    playback.cursor=64.99;
    playback.advance(.08,0);
    CHECK(playback.still && playback.cursor==65.);
    playback.advance(.07,-1);
    CHECK(playback.cursor<65 && playback.still);
    playback.cursor=std::numeric_limits<double>::quiet_NaN();
    CHECK(!run.tape.read(track,playback,frame));
}
void highlights() {
    RaceView race;
    race.phase=RacePhase::racing;
    race.seconds=5;
    race.participants=2;
    race.entries[0].progress=10;
    race.entries[1].progress=11;
    Pose car;
    car.speed=race.opponents[0].speed=24;
    race.opponents[0].position={3,1};
    Highlights index;
    auto sample=[&](unsigned tick,float progress,PitPhase pit=PitPhase::track){
        auto prev=race;
        race.entries[0].progress=progress;
        race.entries[0].pitPhase=pit;
        index.sample(tick,prev,race,car,car);
    };
    sample(0,8);
    sample(126,12);
    sample(180,13);
    sample(210,9);
    sample(400,8);
    CHECK(index.events().empty()); // A brief nose in front.
    sample(450,12,PitPhase::lane);
    sample(590,14);
    sample(780,15);
    CHECK(index.events().empty()); // A pit-lane pass.
    sample(804,10);
    sample(950,7);
    CHECK(index.events().size()==1 && index.events().front().tick==804);
    CHECK(index.events().front().type==Moment::pass && index.events().front().subject==1);
    CHECK(index.focus(0,3.35,1) && index.focus(0,3.35,0) && !index.focus(0,3.35,2));
    Pose crash=car;
    crash.tumble.active=true;
    index.sample(1500,race,race,car,crash);
    CHECK(index.events().size()==2 && index.events().back().type==Moment::roll);
    auto cue=index.jump(0,2,true);
    CHECK(cue && cue->start>4 && cue->start<5 && cue->id==0);
    auto previous=index.jump(0,cue->start,false);
    CHECK(previous && previous->id==1);
    index.trim(900);
    CHECK(index.events().size()==1 && index.jump(900,0,true)->id==0);
    index.trim(1600);
    CHECK(!index.jump(1600,2,false));
    for(unsigned i=0;i<120;++i) index.sample(1800+600*i,race,race,car,crash);
    CHECK(index.events().size()==Highlights::limit);
}
void finish(const Track& track) {
    SessionConfig cfg{Discipline::race,1,2,true};
    LapRun run(track,-43,false,{},Car::filo,0,cfg);
    run.seek(0,260);
    CHECK(run.race->complete());
    CHECK(std::abs(run.tape.duration()-run.ticks*FixedClock::period)<1.e-8);
    Playback replay{.active=true,.still=true};
    replay.cursor=replay.duration=run.tape.duration();
    VideoFrame frame;
    CHECK(run.tape.read(track,replay,frame));
    CHECK(frame.field.complete() && frame.camera.pinCount>=2);
    CHECK(frame.field.entries[0].finish==run.field().entries[0].finish);
    CHECK(simd_equal(frame.player.position,run.car.state().position));
    CHECK(run.tape.jump(replay,true) && !replay.still);
    CHECK(replay.cursor<1.);
    replay.cursor=3.;
    CHECK(run.tape.read(track,replay,frame) && frame.camera.moment==Moment::start);
    replay.cursor=0;
    CHECK(run.tape.jump(replay,false) && replay.cursor>50);
    bool arrival=false;
    for(unsigned i=0;i<frame.camera.pinCount;++i) arrival|=frame.camera.pins[i].type==Moment::finish;
    CHECK(arrival);
}
void practice(const Track& track) {
    LapRun run(track,-43,false);
    run.seek(0,60);
    CHECK(run.tape.duration()==45.);
    Playback playback{.active=true,.subject=4};
    VideoFrame frame;
    CHECK(run.tape.read(track,playback,frame));
    CHECK(frame.time==15 && !frame.field.active() && !frame.camera.subject);
    playback.cursor=45;
    CHECK(run.tape.read(track,playback,frame));
    CHECK(frame.time==60 && simd_equal(frame.player.position,run.car.state().position));
    run.recover();
    run.step();
    CHECK(run.tape.read(track,playback,frame) && frame.time==60);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    for(auto id:circuits) replay(Track(id,argv[1]));
    practice(Track{});
    network(Track{});
    highlights();
    finish(Track{});
}
