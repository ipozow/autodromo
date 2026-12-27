// Offline, deterministic capture. No window or audio output device is opened.
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#include "app/DriveSound.hpp"
#include "app/Garage.hpp"
#include "sim/LapRun.hpp"
#include "render/Renderer.hpp"
#include "render/Device.hpp"
#include "Recovery.hpp"
#include <cstring>
#include <array>
#include <charconv>
#include <cstdio>
#include <future>
#include <thread>

using namespace autodromo;
namespace {
constexpr int width=1920,height=1080,fps=60,samples=Synth::sampleRate/fps;
static_assert(Synth::sampleRate%fps==0 && FixedClock::hz%fps==0);

void check(bool ok,AVAssetWriter* writer,const char* stage) {
    if(!ok) throw std::runtime_error(std::string(stage)+(writer.error?writer.error.localizedDescription.UTF8String:""));
}
template<class T> struct Reference {
    T ref=nullptr;
    ~Reference(){ if(ref) CFRelease(ref); }
};
struct Movie {
    AVAssetWriter* writer;
    AVAssetWriterInput* video;
    AVAssetWriterInput* audio;
    AVAssetWriterInputPixelBufferAdaptor* frames;
    Reference<CMAudioFormatDescriptionRef> pcm;
    explicit Movie(const char* path) {
        NSError* error=nil;
        auto url=[NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        writer=[[AVAssetWriter alloc] initWithURL:url fileType:AVFileTypeMPEG4 error:&error];
        if(!writer) throw std::runtime_error(error.localizedDescription.UTF8String);
        // The final Metal pass has already applied the sRGB display curve.
        // Identify the primaries, transfer and Y'CbCr conversion in the file
        // so decoders do not have to guess from its frame dimensions.
        NSDictionary* color=@{AVVideoColorPrimariesKey:AVVideoColorPrimaries_ITU_R_709_2,
                              AVVideoTransferFunctionKey:AVVideoTransferFunction_IEC_sRGB,
                              AVVideoYCbCrMatrixKey:AVVideoYCbCrMatrix_ITU_R_709_2};
        NSDictionary* videoFormat=@{AVVideoCodecKey:AVVideoCodecTypeH264,AVVideoColorPropertiesKey:color,
            AVVideoWidthKey:@(width),AVVideoHeightKey:@(height),
            AVVideoCompressionPropertiesKey:@{AVVideoAverageBitRateKey:@(27'000'000),
                AVVideoExpectedSourceFrameRateKey:@(fps),AVVideoMaxKeyFrameIntervalKey:@(fps*2),
                AVVideoProfileLevelKey:AVVideoProfileLevelH264HighAutoLevel}};
        video=[AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo outputSettings:videoFormat];
        auto source=@{(id)kCVPixelBufferPixelFormatTypeKey:@(kCVPixelFormatType_32BGRA),
                      (id)kCVPixelBufferWidthKey:@(width),(id)kCVPixelBufferHeightKey:@(height),
                      (id)kCVPixelBufferIOSurfacePropertiesKey:@{}};
        frames=[AVAssetWriterInputPixelBufferAdaptor assetWriterInputPixelBufferAdaptorWithAssetWriterInput:video
                                                                                sourcePixelBufferAttributes:source];
        auto channels=@{AVFormatIDKey:@(kAudioFormatMPEG4AAC),AVSampleRateKey:@(Synth::sampleRate),
            AVNumberOfChannelsKey:@2,AVEncoderBitRateKey:@192000};
        AudioStreamBasicDescription format{Synth::sampleRate,kAudioFormatLinearPCM,kAudioFormatFlagsNativeFloatPacked,
                                           8,1,8,2,32,0};
        check(CMAudioFormatDescriptionCreate(nullptr,&format,0,nullptr,0,nullptr,nullptr,&pcm.ref)==noErr,
              writer,"Formato PCM. ");
        audio=[AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeAudio outputSettings:channels
                                               sourceFormatHint:pcm.ref];
        check([writer canAddInput:video],writer,"Configuración de video. ");
        [writer addInput:video];
        check([writer canAddInput:audio],writer,"Configuración de audio. ");
        [writer addInput:audio];
        writer.shouldOptimizeForNetworkUse=YES;
        check([writer startWriting],writer,"Inicio de grabación. ");
        [writer startSessionAtSourceTime:kCMTimeZero];
    }
    void waitFor(AVAssetWriterInput* stream,int index) {
        auto deadline=Clock::now()+std::chrono::seconds(10);
        while(!stream.readyForMoreMediaData) {
            if(writer.status!=AVAssetWriterStatusWriting || Clock::now()>=deadline) {
                std::fprintf(stderr,"Secuencia %s, fotograma %d\n",stream==video?"video":"audio",index);
                check(false,writer,"Codificación bloqueada. ");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    template<class Copy> void picture(int i,Copy copy) {
        waitFor(video,i);
        Reference<CVPixelBufferRef> pixel;
        check(frames.pixelBufferPool && CVPixelBufferPoolCreatePixelBuffer(nullptr,frames.pixelBufferPool,&pixel.ref)==kCVReturnSuccess,
              writer,"Reserva de píxeles. ");
        check(CVPixelBufferLockBaseAddress(pixel.ref,0)==kCVReturnSuccess,writer,"Acceso a píxeles. ");
        auto base=static_cast<std::byte*>(CVPixelBufferGetBaseAddress(pixel.ref));
        auto stride=CVPixelBufferGetBytesPerRow(pixel.ref);
        try { copy(base,stride); }
        catch (...) {CVPixelBufferUnlockBaseAddress(pixel.ref,0);throw;}
        CVPixelBufferUnlockBaseAddress(pixel.ref,0);
        check([frames appendPixelBuffer:pixel.ref withPresentationTime:CMTimeMake(i,fps)],writer,"Fotograma. ");
    }
    void frame(Renderer& renderer,int i) {
        picture(i,[&](std::byte* base,size_t stride) {renderer.copyFrame({base,stride*height},stride);});
    }
    void sound(const std::array<float,samples*2>& input,int i) {
        waitFor(audio,i);
        Reference<CMBlockBufferRef> buffer;
        check(CMBlockBufferCreateWithMemoryBlock(nullptr,nullptr,sizeof(input),nullptr,nullptr,0,sizeof(input),0,&buffer.ref)==noErr,
              writer,"Carga de audio. ");
        check(CMBlockBufferReplaceDataBytes(input.data(),buffer.ref,0,sizeof(input))==noErr,writer,"Copia de audio. ");
        CMSampleTimingInfo timing{CMTimeMake(1,Synth::sampleRate),CMTimeMake(i*samples,Synth::sampleRate),kCMTimeInvalid};
        Reference<CMSampleBufferRef> block;
        size_t bytesPerFrame=sizeof(float)*2;
        check(CMSampleBufferCreateReady(nullptr,buffer.ref,pcm.ref,samples,1,&timing,1,&bytesPerFrame,&block.ref)==noErr,
              writer,"Conversión de audio. ");
        check([audio appendSampleBuffer:block.ref],writer,"Audio. ");
    }
    void finish(int count) {
        [writer endSessionAtSourceTime:CMTimeMake(count,fps)];
        auto done=dispatch_semaphore_create(0);
        [writer finishWritingWithCompletionHandler:^{dispatch_semaphore_signal(done);}];
        check(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,30*NSEC_PER_SEC))==0 &&
              writer.status==AVAssetWriterStatusCompleted,writer,"Final de grabación. ");
    }
};
struct Shot {
    Request view;
    float gain{1};
    // A frame may outlive the menu or the worker that produced it. Both
    // borrowed pointers must remain valid through video and audio encoding.
    std::unique_ptr<GarageView> menu;
    std::unique_ptr<RivalTrails> trails;
    std::optional<Sound> sound;
    Shot(const Request& request,float volume):view(request),gain(volume) {}
};
using Reel=std::vector<Shot>;
Request baseView(const Track& track) {
    Request request;
    request.width=width; request.height=height;
    request.hints=false; request.performance=false;
    request.selected=track.id();
    return request;
}
Reel bay(const Track& track,int duration) {
    Vehicle vehicle(track);
    auto request=baseView(track);
    Reel result;
    result.reserve(duration*fps);
    for(int i=0;i<duration*fps;++i) {
        float t=float(i)/fps;
        for(int j=0;j<FixedClock::hz/fps;++j)
            vehicle.step(t<.65f?Controls{}:vehicle.benchmarkInput());
        request.time=t;
        request.camera=t<5.f?Camera::chase:t<8.6f?Camera::quarter:t<11.3f?Camera::front:
                       t<16.2f?Camera::cabin:t<19.4f?Camera::nose:Camera::chase;
        request.hud=request.camera==Camera::chase;
        request.pose=vehicle.state();
        result.push_back({request,saturate((duration-t)*2)});
    }
    return result;
}
// The driver, timing line, ghost, timesheet and local replay are the same as
// in the app. Every cut advances the simulation or the read-only replay cursor.
Reel panorama(const Track& track) {
    LapRun run(track);
    run.seek(0,0,true);
    Reel result;
    result.reserve(45*fps);
    Light lighting=Light::sunset;
    auto snapshot=[&] {
        auto req=baseView(track);
        req.selectedLight=lighting;
        req.time=float(run.ticks)/FixedClock::hz;
        req.pose=run.car.state();
        req.trail=run.wake();
        req.trial=run.trial.read();
        return req;
    };
    auto cut=[&](int frames,auto record) {
        for(int i=0;i<frames;++i) {
            float fade=saturate(std::min(i,frames-i)/5.f);
            Request req=record(i);
            result.push_back({req,req.sheet?0.f:fade});
        }
    };
    auto drive=[&](int frames,Camera camera,bool hud) {
        cut(frames,[&](int) {
            for(int j=0;j<FixedClock::hz/fps;++j) run.step();
            auto req=snapshot();
            req.camera=camera;
            req.hud=hud;
            return req;
        });
    };
    auto advance=[&](unsigned lap,double seconds) {
        const unsigned limit=run.ticks+FixedClock::hz*300;
        while(run.trial.lap()<lap && run.ticks<limit) run.step();
        if(run.trial.lap()!=lap || run.trial.read().elapsed>seconds)
            throw std::runtime_error("Se perdió el punto de corte");
        while(run.trial.lap()==lap && run.trial.read().elapsed<seconds && run.ticks<limit) run.step();
        if(run.ticks>=limit || run.trial.lap()!=lap || run.trial.read().phase!=TrialPhase::timed)
            throw std::runtime_error("La simulación no alcanzó el corte en una vuelta válida");
    };
    drive(114,Camera::front,false);
    drive(190,Camera::chase,true);
    lighting=Light::afternoon;
    advance(1,12.4);
    drive(162,Camera::quarter,false);
    lighting=Light::day;
    advance(1,47.1);
    drive(209,Camera::cabin,false);
    advance(1,195.4);
    cut(432,[&](int i) {
        for(int j=0;j<FixedClock::hz/fps;++j) run.step();
        auto req=snapshot();
        if(i==240 && (!req.trial.hasGhost || req.trial.lap!=2))
            throw std::runtime_error("Falta el fantasma al pasar por meta");
        return req;
    });
    advance(2,90.6);
    drive(210,Camera::cabin,true);
    advance(2,104.5);
    drive(448,Camera::chase,true);
    advance(2,116.0);
    drive(148,Camera::chase,true);
    auto paused=snapshot();
    if(paused.trial.corner!=14) throw std::runtime_error("Se perdió The Dipper");
    cut(438,[&](int i) {
        auto replay=run.trial.review(defaultGhost,false,14,double(i)/fps,i>=146);
        if(!replay || replay->clip.duration<=double(i)/fps)
            throw std::runtime_error("Falta la comparación de The Dipper");
        return turnView(paused,*replay,track,Camera::trackside,false);
    });
    advance(2,196.7);
    drive(165,Camera::chase,true);
    auto sheet=snapshot();
    sheet.trial=run.trial.read(defaultGhost,true);
    sheet.paused=sheet.sheet=true;
    if(sheet.trial.lap!=2 || !sheet.trial.completed)
        throw std::runtime_error("Falta el resultado de la segunda vuelta");
    cut(184,[&](int){return sheet;});
    return result;
}
Reel spaRace(const Track& track,const char* assets) {
    Reel result;
    result.reserve(30*fps);
    Options selected;
    selected.resources=assets;
    selected.light=Light::afternoon;
    selected.circuit=Circuit::spa;
    selected.circuitExplicit=true;
    selected.records=std::filesystem::temp_directory_path()/NSUUID.UUID.UUIDString.UTF8String;
    if(!std::filesystem::create_directory(selected.records)) throw std::runtime_error("Falta la carpeta de captura");
    struct Scratch {
        std::filesystem::path path;
        ~Scratch() {
            std::error_code ignored;
            std::filesystem::remove_all(path,ignored);
        }
    } scratch{selected.records};
    Garage::prepare(selected);
    if(!selected.driver) throw std::runtime_error("Falta el perfil temporal");
    Garage garage(selected,track,false);
    garage.key(Key::right);
    Vehicle idling(track,garage.view().driver.car);
    auto menu=[&](int frames,float orbit) {
        for(int i=0;i<frames;++i) {
            garage.rotate(orbit/frames);
            auto req=baseView(track);
            req.paused=true;
            req.car=garage.view().driver.car;
            req.selectedLight=selected.light;
            req.time=float(result.size())/fps;
            // Bring the selected car's idle in under the opening orbit.
            float gain=saturate(req.time*3.f)*(.54f+.33f*saturate(req.time-3.5f));
            auto& shot=result.emplace_back(req,gain);
            shot.sound=driveSound(idling.state(),false,false,req.car);
            shot.menu=std::make_unique<GarageView>(garage.view());
            shot.view.garage=shot.menu.get();
        }
    };
    // Use an isolated local profile and the game's own input path.
    garage.rotate(-.051f);
    menu(78,.102f);
    garage.choose({GarageAction::track});
    menu(91,0);
    garage.key(Key::confirm);
    garage.key(Key::mode);
    garage.key(Key::right);
    garage.choose({GarageAction::lapCount,1});
    garage.key(Key::ghost);
    menu(101,0);
    garage.key(Key::confirm);
    if(garage.key(Key::confirm)!=Garage::Result::drive)
        throw std::runtime_error("No se pudo iniciar la carrera");
    garage.apply(selected);
    if(selected.circuit!=Circuit::spa || selected.view.car!=Car::filo ||
       selected.session!=SessionConfig{Discipline::race,1,1,true})
        throw std::runtime_error("Configuración inesperada desde el garaje");
    LapRun run(track,-43,false,{},selected.view.car,0,selected.session);
    RivalTrails traffic;
    std::optional<Vehicle> coast;
    auto drive=[&](int frames,Camera camera,bool hud,bool fadeIn,bool fadeOut) {
        for(int i=0;i<frames;++i) {
            for(int j=0;j<FixedClock::hz/fps;++j) run.step();
            auto req=baseView(track);
            req.camera=camera;
            req.hud=hud;
            req.selectedLight=selected.light;
            req.session=selected.session;
            req.car=run.car.model();
            req.time=float(run.ticks)/FixedClock::hz;
            req.pose=run.car.state();
            req.race=run.field();
            req.trial=run.trial.read();
            req.trail=run.wake();
            req.paused=req.race.complete();
            std::snprintf(req.driver.data(),req.driver.size(),"%s",selected.driverName.c_str());
            float envelope=(fadeIn?saturate(i/5.f):1)*(fadeOut?saturate((frames-i)/5.f):1);
            auto& shot=result.emplace_back(req,envelope);
            if(req.race.complete()) {
                // Continue the engine sound over the frozen classification
                // with a coasting copy. Race positions and times stay final.
                if(!coast) coast.emplace(run.car);
                for(int j=0;j<FixedClock::hz/fps;++j) coast->step({});
                shot.sound=driveSound(coast->state(),false,false,req.car);
                shot.gain*=square(saturate((frames-1-i)/float(2.66*fps)));
            }
            run.race->readTrails(traffic);
            if(std::any_of(traffic.begin(),traffic.end(),[](auto& t){return t.has_value();})) {
                shot.trails=std::make_unique<RivalTrails>(traffic);
                shot.view.traffic=shot.trails.get();
            }
        }
    };
    auto seek=[&](double seconds) {
        unsigned next=unsigned(std::lround(seconds*FixedClock::hz));
        if(next<run.ticks) throw std::runtime_error("Se perdió el punto de corte de Spa");
        while(run.ticks<next) run.step();
    };
    // All cuts follow a single forward simulation. Keep every intermediate
    // physics step, including the intervals outside the finished edit.
    drive(394,Camera::chase,true,false,false);
    drive(146,Camera::front,false,false,true);
    seek(12.5);
    drive(180,Camera::chase,true,true,true);
    seek(24.5);
    drive(230,Camera::chase,true,true,false);
    drive(190,Camera::cabin,true,false,true);
    // Locate the finish with the same inputs so a change of race pace
    // cannot turn the entire final shot into a frozen results screen.
    LapRun scout(track,-43,false,{},selected.view.car,0,selected.session);
    while(!scout.field().complete() && scout.ticks<360*FixedClock::hz)
        for(int i=0;i<FixedClock::hz;++i) scout.step();
    auto finish=scout.field();
    if(!finish.complete()) throw std::runtime_error("No se encontró la meta de Spa");
    seek(finish.seconds+Race::startTicks*FixedClock::period-3.84);
    drive(390,Camera::chase,true,true,false);
    if(result.size()!=30*fps || !result.back().view.race.complete() ||
       result[26*fps].view.race.complete() || !result[28*fps].view.race.complete())
        throw std::runtime_error("No se alcanzó la meta en la secuencia de Spa");
    return result;
}
// A 30-second Mac capture of the four powertrains, driver feedback and
// retirement. No profile store, saved ghost, external footage or music.
Reel conditions(const Track& track) {
    Reel reel;
    reel.reserve(30*fps);
    constexpr unsigned stride=FixedClock::hz/fps;
    auto take=[&](LapRun& run,SessionConfig session,Light lighting,Camera camera,int frames,
                  int fadeIn,int fadeOut,bool straight=false) {
        for(int i=0;i<frames;++i) {
            for(unsigned tick=0;tick<stride;++tick) {
                if(straight) run.step(run.car.state().damage.wrecked()?Controls{}:Controls{1});
                else run.step();
            }
            auto view=baseView(track);
            view.car=run.car.model();
            view.session=session;
            view.selectedLight=lighting;
            view.camera=camera;
            view.hud=false;
            view.time=float(run.ticks)/FixedClock::hz;
            view.pose=run.car.state();
            view.race=run.field();
            view.trial=run.trial.read();
            view.trail=run.wake();
            float gain=fadeIn?saturate(float(i)/fadeIn):1.f;
            if(fadeOut) gain*=saturate(float(frames-1-i)/fadeOut);
            auto& shot=reel.emplace_back(view,gain);
            if(run.race) {
                shot.trails=std::make_unique<RivalTrails>();
                run.race->readTrails(*shot.trails);
                shot.view.traffic=shot.trails.get();
            }
        }
    };
    SessionConfig field{Discipline::race,3,1,true,Weather::storm};
    LapRun electric(track,-43,false,{},Car::arco,0,field);
    electric.seek(0,6.5);
    take(electric,field,Light::day,Camera::chase,162,6,0);
    take(electric,field,Light::day,Camera::cabin,222,0,8);
    SessionConfig trial;
    trial.aids.line=true;
    LapRun guided(track,-43,true,{},Car::filo,0,trial);
    guided.seek(0,53.4);
    take(guided,trial,Light::afternoon,Camera::chase,252,8,0);
    // The line has no actuator. Resume from the same tick, with the
    // dashboard and the driver's steering as the only visual cues.
    trial.aids.line=false;
    guided.car.setAids(trial.aids);
    take(guided,trial,Light::afternoon,Camera::cabin,228,0,8);

    // Find the first destructive impact by driving straight through the
    // La Source braking zone. Reproduce it at normal speed, retaining
    // the complete run-up, coast and inspection state of the simulation.
    LapRun scout(track,-43,true,{},Car::filo);
    while(!scout.car.state().damage.wrecked() && scout.ticks<20*FixedClock::hz)
        scout.step({1});
    if(!scout.car.state().damage.wrecked() || scout.ticks<3*FixedClock::hz)
        throw std::runtime_error("No se alcanzó la barrera de La Source");
    LapRun impact(track,-43,true,{},Car::filo);
    while(impact.ticks+3*FixedClock::hz<scout.ticks) impact.step({1});
    take(impact,trial,Light::afternoon,Camera::cabin,75,8,0,true);
    take(impact,trial,Light::afternoon,Camera::quarter,210,0,18,true);
    for(unsigned i=0;i<FixedClock::hz && !impact.retired();++i) impact.step({});
    if(!impact.retired()) throw std::runtime_error("La inspección requiere una retirada");
    for(int i=0;i<180;++i) {
        auto view=baseView(track);
        view.car=impact.car.model();
        view.pose=impact.car.state();
        view.time=float(impact.ticks)/FixedClock::hz;
        view.selectedLight=Light::afternoon;
        view.inspecting=view.retired=view.paused=true;
        float t=float(i)/179.f;
        view.inspectionAngle=-.34f-.97f*t*t*(3-2*t);
        reel.emplace_back(view,0.f);
    }
    field.weather=Weather::dry;
    LapRun six(track,-43,false,{},Car::bruma,0,field);
    six.seek(0,6.4);
    take(six,field,Light::sunset,Camera::front,147,12,6);
    while(six.ticks<26*FixedClock::hz && !six.race->complete()) six.step();
    if(six.race->complete()) throw std::runtime_error("La carrera de Bruma terminó antes de Eau Rouge");
    take(six,field,Light::sunset,Camera::chase,138,6,6);
    LapRun four(track,-43,true,{},Car::cala);
    four.seek(0,36.5);
    take(four,trial,Light::sunset,Camera::chase,186,6,43);
    if(reel.size()!=30*fps) throw std::runtime_error("Duración incorrecta de la demostración");
    return reel;
}
void recordRecovery(const char* assets,const char* output) {
    static_assert(fps==60 && width==2*recovery::width && height==1080);
    auto device=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if(!device) throw std::runtime_error("Falta el dispositivo Metal");
    Track track(Circuit::bahia,assets);
    recovery::Comparison traces(track);
    Renderer renderer(device.get(),track,assets,0,4,Light::afternoon);
    Movie movie(output);
    std::vector<std::byte> image(size_t(width)*height*4);
    // Both encoders may wait for the other track to advance. The traces
    // are immutable, so either worker can render at its own rate.
    auto audioTrack=std::async(std::launch::async,[&] {
        @autoreleasepool {
            std::array<Synth,2> engines;
            for(int i=0;i<recovery::frames;++i) @autoreleasepool {
                recovery::Cursor cursor(i);
                std::array<float,samples*2> sound{};
                for(int j=0;j<2;++j) {
                    const auto& trace=j?traces.b:traces.a;
                    auto view=recovery::view(trace[recovery::before+cursor.tick],cursor);
                    auto controls=driveSound(view,&track);
                    controls.gain*=cursor.slow?.69f:1.f;
                    if(cursor.still) controls.gain=0;
                    std::array<float,samples> left{},right{};
                    engines[j].render(left.data(),right.data(),samples,controls);
                    for(int k=0;k<samples;++k) {
                        float frame=float(i)+float(k)/samples;
                        float fade=saturate(std::min(frame/9.f,(recovery::frames-frame)/19.f));
                        // Each car has its own channel. Re-synthesise at
                        // measured RPM to preserve pitch at quarter speed.
                        sound[2*k+j]=.5f*fade*(left[k]+right[k]);
                    }
                }
                movie.sound(sound,i);
            }
            [movie.audio markAsFinished];
        }
    });
    for(int i=0;i<recovery::frames;++i) @autoreleasepool {
        recovery::Cursor cursor(i);
        for(int j=0;j<2;++j) {
            const auto& trace=j?traces.b:traces.a;
            renderer.draw(recovery::view(trace[recovery::before+cursor.tick],cursor));
            auto offset=4*(width*recovery::top+j*recovery::width);
            renderer.copyFrame(std::span(image).subspan(offset),4*width);
        }
        {
            spot::Art graphics(image.data(),width,height,true);
            recovery::captions(graphics,traces,cursor);
        }
        movie.picture(i,[&](std::byte* destination,size_t stride) {
            for(int y=0;y<height;++y)
                std::memcpy(destination+stride*y,image.data()+4*width*y,4*width);
        });
    }
    [movie.video markAsFinished];
    audioTrack.get();
    movie.finish(recovery::frames);
    std::printf("%d frames, %d samples per channel. %s\n",recovery::frames,recovery::frames*samples,output);
}
void record(const char* assets,const char* output,int duration,bool spa,bool weather) {
    auto device=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    queryDevice(device.get()).print();
    Track track(spa || weather?Circuit::spa:duration?Circuit::bahia:Circuit::panorama,assets);
    auto shots=weather?conditions(track):spa?spaRace(track,assets):duration?bay(track,duration):panorama(track);
    int count=int(shots.size());
    std::unique_ptr<Renderer> renderer;
    Light lighting=Light::day;
    Movie movie(output);
    // Audio and video encoders exert backpressure at different timestamps.
    // Feed independent streams from the same immutable sequence of positions.
    auto soundtrack=std::async(std::launch::async,[&] {
        @autoreleasepool {
            Synth motor;
            for(int i=0;i<count;++i) @autoreleasepool {
                const auto& view=shots[i].view;
                std::array<float,samples> left{},right{};
                std::array<float,samples*2> interleaved{};
                auto sound=shots[i].sound?*shots[i].sound:driveSound(view,&track);
                sound.gain*=shots[i].gain;
                motor.render(left.data(),right.data(),samples,sound);
                for(int j=0;j<samples;++j) {interleaved[2*j]=left[j]; interleaved[2*j+1]=right[j];}
                movie.sound(interleaved,i);
            }
            [movie.audio markAsFinished];
        }
    });
    for(int i=0;i<count;++i) @autoreleasepool {
        const auto& shot=shots[i].view;
        if(!renderer || lighting!=shot.selectedLight) {
            renderer.reset();
            lighting=shot.selectedLight;
            renderer=std::make_unique<Renderer>(device.get(),track,assets,0,4,lighting);
        }
        renderer->draw(shot);
        movie.frame(*renderer,i);
    }
    [movie.video markAsFinished];
    soundtrack.get();
    movie.finish(count);
    std::printf("%d frames, %d samples per channel. %s\n",count,count*samples,output);
}
}
int main(int argc,char** argv) {
    if(argc!=4) {std::fprintf(stderr,"make_preview resources output.mp4 --panorama | --spa-race | --conditions | --recovery | seconds\n");return 1;}
    @autoreleasepool {
        try {
            std::string_view arg=argv[3];
            int seconds{};
            if(arg!="--panorama" && arg!="--spa-race" && arg!="--conditions" && arg!="--recovery") {
                auto result=std::from_chars(arg.data(),arg.data()+arg.size(),seconds);
                if(result.ec!=std::errc{} || result.ptr!=arg.end() || seconds<1 || seconds>180)
                    throw std::runtime_error("Duración esperada entre 1 y 180 s");
            }
            if(std::filesystem::exists(argv[2])) throw std::runtime_error("La salida ya existe");
            if(arg=="--recovery") recordRecovery(argv[1],argv[2]);
            else record(argv[1],argv[2],seconds,arg=="--spa-race",arg=="--conditions");
            return 0;
        } catch(const std::exception& e) {std::fprintf(stderr,"Captura. %s\n",e.what());return 2;}
    }
}
