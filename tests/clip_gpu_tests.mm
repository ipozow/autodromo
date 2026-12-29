#import <AVFoundation/AVFoundation.h>
#include "Check.hpp"
#include "app/Drive.hpp"
#include "render/Device.hpp"
#include "sim/LapRun.hpp"
#include <thread>
#include <unistd.h>

using namespace autodromo;
namespace fs=std::filesystem;
namespace {
AVAssetTrack* track(AVAsset* asset,AVMediaType type,bool present=true) {
    auto ready=dispatch_semaphore_create(0);
    __block AVAssetTrack* result;
    __block bool valid=false;
    [asset loadTracksWithMediaType:type completionHandler:^(NSArray<AVAssetTrack*>* list,NSError* error){
        result=list.firstObject;
        valid=!error && list.count==(present?1u:0u);
        dispatch_semaphore_signal(ready);
    }];
    CHECK(!dispatch_semaphore_wait(ready,dispatch_time(DISPATCH_TIME_NOW,15*NSEC_PER_SEC)));
    CHECK(valid);
    return result;
}
void inspect(const fs::path& file,const MovieEdit& edit) {
    auto url=[NSURL fileURLWithPath:[NSString stringWithUTF8String:file.c_str()]];
    AVAsset* asset=[AVURLAsset URLAssetWithURL:url options:nil];
    auto video=track(asset,AVMediaTypeVideo);
    auto audioTrack=track(asset,AVMediaTypeAudio,edit.stereo);
    NSError* error=nil;
    AVAssetReader* reader=[AVAssetReader assetReaderWithAsset:asset error:&error];
    CHECK(reader && !error);
    auto images=[AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:video outputSettings:
        @{(id)kCVPixelBufferPixelFormatTypeKey:@(kCVPixelFormatType_32BGRA)}];
    [reader addOutput:images];
    AVAssetReaderTrackOutput* sound=nil;
    if(edit.stereo) {
        sound=[AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:audioTrack outputSettings:
             @{AVFormatIDKey:@(kAudioFormatLinearPCM),AVLinearPCMIsFloatKey:@YES,AVLinearPCMBitDepthKey:@32,
               AVLinearPCMIsNonInterleaved:@NO}];
        [reader addOutput:sound];
    }
    CHECK([reader startReading]);
    int pixels=0,pcm=0;
    float peak=0;
    unsigned long long brightness=0;
    bool moving=false;
    while(auto frame=[images copyNextSampleBuffer]) @autoreleasepool {
        double t=CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(frame));
        CHECK(std::abs(t-double(pixels)/edit.fps)<.0001);
        auto image=CMSampleBufferGetImageBuffer(frame);
        CHECK(image && CVPixelBufferGetWidth(image)==1920 && CVPixelBufferGetHeight(image)==1080);
        CHECK(!CVPixelBufferLockBaseAddress(image,kCVPixelBufferLock_ReadOnly));
        auto data=static_cast<unsigned char*>(CVPixelBufferGetBaseAddress(image));
        auto stride=CVPixelBufferGetBytesPerRow(image);
        unsigned long long total=0;
        for(int y=30;y<1050;y+=20) for(int x=30;x<1890;x+=20) total+=data[y*stride+x*4+1];
        CHECK(total>20000);
        if(pixels && total!=brightness) moving=true;
        brightness=total;
        CVPixelBufferUnlockBaseAddress(image,kCVPixelBufferLock_ReadOnly);
        CFRelease(frame);
        ++pixels;
    }
    CHECK(moving && pixels==edit.frames());
    if(edit.stereo) {
        while(auto block=[sound copyNextSampleBuffer]) @autoreleasepool {
            auto f=CMAudioFormatDescriptionGetStreamBasicDescription(CMSampleBufferGetFormatDescription(block));
            CHECK(f && f->mChannelsPerFrame==2 && f->mSampleRate==48000 && f->mBytesPerFrame==8);
            auto audio=CMSampleBufferGetDataBuffer(block);
            std::vector<float> data(CMBlockBufferGetDataLength(audio)/sizeof(float));
            CHECK(!CMBlockBufferCopyDataBytes(audio,0,data.size()*sizeof(float),data.data()));
            for(float x:data) {
                CHECK(std::isfinite(x));
                peak=std::max(peak,std::abs(x));
            }
            pcm+=int(CMSampleBufferGetNumSamples(block));
            CFRelease(block);
        }
        CHECK(std::abs(pcm-pixels*800)<=2048 && peak>.001f);
    }
    CHECK(reader.status==AVAssetReaderStatusCompleted);
    std::printf("MP4 %d frames, %d stereo samples, peak %.4f, %.2f MB\n",pixels,pcm,peak,fs::file_size(file)*1.e-6);
}

void session(MTL::Device* gpu,const Options& config) {
    Drive game(gpu,config);
    const auto& e=game.editor();
    auto submit=[&] {
        @autoreleasepool {CHECK(!game.frame(nullptr,{},0,0,0));}
    };
    auto tap=[&](Key k) {game.key(k,true);game.key(k,false);submit();};
    auto button=[&](Button b) {game.button(b,true);game.button(b,false);submit();};
    auto finish=[&](bool cancel=false) {
        auto deadline=Clock::now()+std::chrono::seconds(90);
        bool requested=false;
        while(game.needsRefresh()) {
            CHECK(Clock::now()<deadline);
            if(cancel && !requested && e.progress>=3) {
                tap(Key::pause);
                requested=true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(60));
            submit();
        }
        CHECK(!e.busy() && game.idle() && requested==cancel);
    };
    submit();
    tap(Key::replay);
    tap(Key::handbrake);
    CHECK(game.broadcasting() && game.idle());
    auto when=game.view().time;
    auto where=game.view().pose.position;
    game.scrub(.44f);
    button(Button::menu);
    button(Button::menu);
    CHECK(game.panel()==Panel::film && game.idle());
    auto in=e.in;
    tap(Key::right);
    CHECK(e.in>in);
    button(Button::y);
    CHECK(e.in==in);
    tap(Key::pause);
    CHECK(game.panel()==Panel::replay);
    Timeline t(config.view.width,config.view.height);
    game.press(1-112/t.w,184/t.h);
    CHECK(game.panel()==Panel::film && e.stereo && e.overlay);
    game.press(t.at(e.out,e.take.duration)/t.w,t.rail()/t.h);
    CHECK(e.selected==MovieEdit::end && game.rotating());
    game.rotate(float((e.in+2.4-e.out)/e.take.duration)*t.span()/t.w);
    game.release();
    CHECK(std::abs(e.seconds()-2.4)<1.e-4 && e.frames()==144);
    button(Button::rightShoulder);
    CHECK(e.take.lens==Lens::trackside);
    button(Button::down);
    button(Button::right);
    CHECK(e.take.subject==1);
    button(Button::x);
    CHECK(!game.idle() && e.preview());
    button(Button::b);
    CHECK(game.idle() && !e.preview());
    button(Button::a);
    CHECK(game.needsRefresh() && e.busy());
    finish(true);
    CHECK(e.result==MovieEdit::cancelled);
    CHECK(fs::is_empty(config.movies));
    tap(Key::confirm);
    CHECK(e.busy());
    game.suspend();
    finish();
    CHECK(e.result==MovieEdit::saved && !e.file.empty());
    auto first=config.movies/e.file;
    auto size=fs::file_size(first);
    inspect(first,e);
    tap(Key::mute);
    tap(Key::hud);
    button(Button::leftShoulder);
    CHECK(!e.stereo && !e.overlay && e.take.speed()==2.f && e.frames()==72);
    game.press((t.x+t.width*.5f)/t.w,(t.save+20)/t.h);
    finish();
    CHECK(e.result==MovieEdit::saved && config.movies/e.file!=first);
    CHECK(fs::file_size(first)==size);
    inspect(config.movies/e.file,e);
    tap(Key::lookBack);
    CHECK(game.panel()==Panel::replay && game.idle());
    CHECK(when==game.view().time && simd_equal(where,game.view().pose.position));
    tap(Key::replay);
    CHECK(game.panel()==Panel::pause);
    CHECK(game.finish());
}
void panels(MTL::Device* gpu,const Options& c) {
    Track circuit(c.circuit,c.resources);
    Renderer renderer(gpu,circuit,c.resources,0,4,c.light);
    LapRun race(circuit,-43,false,{},c.view.car,1,c.session);
    race.seek(0,c.leadSeconds);
    Playback play{.active=true,.still=true,.cursor=8,.duration=race.tape.duration(),.subject=2,.lens=Lens::boom};
    MovieEdit edit;
    edit.begin(play,fieldSize,true);
    edit.selected=MovieEdit::subject;
    VideoFrame frame;
    CHECK(race.tape.read(circuit,play,frame));
    auto view=tvView(c.view,frame);
    view.session=c.session;
    view.selectedLight=c.light;
    view.selected=c.circuit;
    view.width=1440;
    view.height=810;
    auto save=[&](const char* n){renderer.draw(view);renderer.saveFrame(c.movies/n);};
    save("tv.png");
    view.edit=&edit;
    save("edit.png");
    edit.result=MovieEdit::encoding;
    edit.progress=edit.frames()*3/4;
    save("encode.png");
    edit.result=MovieEdit::saved;
    edit.file="Bahia-20261229-080720-01.mp4";
    save("saved.png");
    view.program=true;
    view.tv.still=false;
    view.edit=nullptr;
    save("program.png");
}
}
int main(int argc,char** argv) {
    @autoreleasepool {
        CHECK(argc==2 || argc==3);
        auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        CHECK(gpu);
        Options c;
        c.offscreen=c.scripted=c.view.paused=true;
        c.session={Discipline::race,3,1,true};
        c.resources=argv[1];
        c.circuit=Circuit::bahia;
        c.light=Light::afternoon;
        c.view.width=840;
        c.view.height=472;
        c.view.car=Car::bruma;
        c.leadSeconds=18;
        c.samples=2;
        if(argc==3) c.movies=argv[2];
        else c.movies=fs::temp_directory_path()/("ad-clips-"+std::to_string(getpid()));
        CHECK(fs::create_directory(c.movies));
        session(gpu.get(),c);
        if(argc==3) panels(gpu.get(),c);
        else fs::remove_all(c.movies);
        std::puts("Video | trim, camera, pilot, speed, cancel, stereo and silent MP4 passed");
    }
}
