#include "Check.hpp"
#include "app/Drive.hpp"
#include "render/Device.hpp"
#include "render/PhotoLayout.hpp"
#include "sim/LapRun.hpp"
#include <fstream>
#include <unistd.h>

using namespace autodromo;
namespace fs=std::filesystem;
namespace {
std::string data(const fs::path& file) {
    std::ifstream input(file,std::ios::binary);
    CHECK(input);
    return std::string(std::istreambuf_iterator<char>(input),{});
}
void session(MTL::Device* gpu,Options config) {
    Drive game(gpu,config);
    auto submit=[&] {
        auto frame=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        CHECK(!game.frame(nullptr,{},0,0,0));
    };
    auto tap=[&](Key k) {game.key(k,true);game.key(k,false);submit();};
    auto button=[&](Button b) {game.button(b,true);game.button(b,false);submit();};
    submit();
    tap(Key::replay);
    CHECK(game.broadcasting() && !game.idle());
    tap(Key::handbrake);
    CHECK(game.idle());
    game.scrub(.42f);
    auto when=game.view().time;
    auto position=game.view().pose.position;
    button(Button::menu);
    CHECK(game.photo().active && game.panel()==Panel::photo && !game.idle());
    button(Button::rightShoulder);
    CHECK(game.photo().preset==1 && game.photo().sample==1);
    button(Button::leftShoulder);
    CHECK(game.photo().thirds);
    float az=game.photo().value[Photo::orbit];
    tap(Key::left);
    CHECK(game.photo().value[Photo::orbit]==az-1 && game.photo().sample==1);
    tap(Key::up);
    CHECK(game.photo().selected==Photo::shutter);
    tap(Key::right);
    game.press(.6f,.4f);
    CHECK(game.rotating());
    game.rotate(.021f);
    game.release();
    CHECK(game.photo().value[Photo::orbit]<az-1);
    auto save=[&](bool key) {
        if(key) tap(Key::confirm);
        else button(Button::a);
        for(unsigned j=0;!game.idle() && j<=Photo::samples;++j) submit();
        CHECK(game.idle() && game.photo().sample==Photo::samples+1);
        CHECK(game.photo().result==Photo::Result::saved);
        auto file=config.photos/game.photo().file.data();
        CHECK(fs::file_size(file)>config.view.width*config.view.height/3);
        return file;
    };
    auto first=save(true);
    auto copy=data(first);
    button(Button::x);
    CHECK(game.photo().hidden);
    auto second=save(false);
    CHECK(first!=second && data(first)==copy && data(second)==copy);
    button(Button::b);
    CHECK(!game.photo().active && game.panel()==Panel::replay && game.idle());
    tap(Key::down);
    tap(Key::handbrake);
    CHECK(!game.idle());
    PhotoLayout layout(config.view.width,config.view.height);
    game.press(1.f-80/layout.w,142/layout.h);
    submit();
    CHECK(game.photo().active);
    tap(Key::reset);
    tap(Key::camera);
    tap(Key::camera);
    CHECK(game.photo().preset==2 && data(save(true))!=copy);
    tap(Key::pause);
    CHECK(game.panel()==Panel::replay && !game.idle());
    CHECK(when==game.view().time && simd_equal(position,game.view().pose.position));
    tap(Key::replay);
    CHECK(game.panel()==Panel::pause && !game.broadcasting());
    CHECK(game.finish());
}
void preview(MTL::Device* gpu,const Options& c) {
    Track track(c.circuit,c.resources);
    Renderer renderer(gpu,track,c.resources,0,c.samples,c.light);
    LapRun race(track,-43,false,{},c.view.car,1,c.session);
    race.seek(0,c.leadSeconds);
    VideoFrame frame;
    Playback play{.active=true,.still=true,.cursor=12,.duration=race.tape.duration(),.lens=Lens::reverse};
    CHECK(race.tape.read(track,play,frame));
    auto base=tvView(c.view,frame);
    base.session=c.session;
    base.selectedLight=c.light;
    base.selected=c.circuit;
    renderer.draw(base);
    renderer.saveFrame(c.photos/"controls.png");
    for(unsigned preset=0;preset<5;++preset) {
        Photo photo;
        photo.active=true;
        photo.reset(preset);
        photo.thirds=preset==1;
        while(photo.busy()) {
            auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
            auto view=base;
            photo.advance(view.width,view.height,0,.016f);
            Playback exposed=play;
            exposed.cursor=photo.cursor(play.cursor,play.duration);
            CHECK(race.tape.read(track,exposed,frame));
            view=tvView(base,frame);
            photo.compose(view,track);
            view.hud=photo.sample==Photo::samples;
            renderer.draw(view);
            auto path=[&](const char* name){return c.photos/(name+std::to_string(preset)+".png");};
            if(view.hud) renderer.saveFrame(path("panel"));
            if(!photo.busy()) renderer.saveFrame(path("lens"));
        }
    }
}
}
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    CHECK(gpu);
    Options c;
    c.offscreen=c.scripted=c.view.muted=c.view.paused=true;
    c.session={Discipline::race,3,1,true};
    c.resources=argv[1];
    c.circuit=Circuit::bahia;
    c.light=Light::afternoon;
    c.view.width=argc==3?1440:840;
    c.view.height=argc==3?810:472;
    c.view.car=Car::bruma;
    c.leadSeconds=28;
    c.samples=argc==3?4:2;
    if(argc==3) c.photos=argv[2];
    else {
        c.photos=fs::temp_directory_path()/("ad-photos-"+std::to_string(getpid()));
        CHECK(fs::create_directory(c.photos));
    }
    session(gpu.get(),c);
    if(argc==3) preview(gpu.get(),c);
    else fs::remove_all(c.photos);
    std::puts("Photo mode | camera, gamepad, exposure, clean PNG and paused replay passed");
}
