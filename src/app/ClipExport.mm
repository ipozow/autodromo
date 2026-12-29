#include "ClipExport.hpp"
#include "MovieWriter.hpp"
#include "DriveSound.hpp"
#include "Options.hpp"
#include "render/Device.hpp"
#include <ctime>
#include <future>
#include <pthread.h>
#include <unistd.h>

namespace autodromo {
namespace {
namespace fs=std::filesystem;
using namespace movie;
static_assert(fps==MovieEdit::fps);

// A private directory on the destination volume keeps partial encodes out
// of the movie library. Only a successfully finalized file is published.
struct Destination {
    fs::path temp,movie;
    explicit Destination(const fs::path& dir) {
        if(dir.empty()) throw std::runtime_error("Carpeta de videos no disponible");
        fs::create_directories(dir);
        auto name=(dir/".autodromo-XXXXXX").string();
        if(!mkdtemp(name.data())) throw std::system_error(errno,std::generic_category(),"Crear carpeta temporal");
        temp=name;
        movie=temp/"replay.mp4";
    }
    ~Destination() {
        // A cancelled writer can leave sidecar atoms next to its output.
        // Remove only this private mkdtemp directory after draining its pool.
        std::error_code ec;
        fs::remove_all(temp,ec);
        if(ec) std::fprintf(stderr,"Video temporal: %s\n",ec.message().c_str());
    }
    std::string publish(Circuit track) {
        std::time_t now=std::time(nullptr);
        std::tm local{};
        localtime_r(&now,&local);
        char stamp[32]{},name[96]{};
        std::strftime(stamp,sizeof stamp,"%Y%m%d-%H%M%S",&local);
        auto venue=track==Circuit::spa?"Spa":track==Circuit::panorama?"Panorama":"Bahia";
        for(unsigned n=1;n<=999;++n) {
            std::snprintf(name,sizeof name,"%s-%s-%02u.mp4",venue,stamp,n);
            if(renamex_np(movie.c_str(),(temp.parent_path()/name).c_str(),RENAME_EXCL)==0) return name;
            if(errno!=EEXIST) break;
        }
        throw std::system_error(errno,std::generic_category(),"Guardar video");
    }
};

class Job final : public ClipExport {
    const Track& track;
    const MovieEdit edit;
    const Read read;
    const fs::path assets,dir;
    Request live;
    std::atomic_bool interrupted{},done{};
    std::atomic_int frames{};
    MovieEdit::Result result{MovieEdit::error};
    std::string name;
    pthread_t thread{};
    bool launched{};
    std::atomic_bool cancelled{};
    // Read the same immutable sequence on independent clocks. AVFoundation
    // can request the next AAC packet while withholding input capacity for
    // H.264. Feeding audio from the render loop would stall both streams.
    void mix(Movie& recorder) {
        @autoreleasepool {
            auto synth=std::make_unique<Synth>();
            auto pose=std::make_unique<VideoFrame>();
            int count=edit.frames();
            for(int i=0;i<count;++i) @autoreleasepool {
                if(interrupted) return;
                if(!read(edit.frame(i),*pose)) throw std::runtime_error("Audio de repetición interrumpido");
                Sound command=driveSound(tvView(live,*pose),&track);
                std::array<float,samples> l{},r{};
                std::array<float,2*samples> pcm{};
                synth->render(l.data(),r.data(),samples,command);
                for(int j=0;j<samples;++j) {
                    int offset=i*samples+j;
                    float t=saturate(float(std::min(offset,count*samples-offset-1))/(.025f*Synth::sampleRate));
                    float fade=t*t*(3.f-2.f*t);
                    pcm[j*2]=l[j]*fade;
                    pcm[j*2+1]=r[j]*fade;
                }
                recorder.sound(pcm,i);
            }
            [recorder.audio markAsFinished];
        }
    }
    void render() {
        if(interrupted) return;
        Destination target(dir);
        auto required=static_cast<std::uintmax_t>(edit.estimateMB()*1'200'000)+96*1024*1024;
        if(fs::space(dir).available<required) {result=MovieEdit::noSpace;return;}
        @autoreleasepool { encode(target); }
    }
    void encode(Destination& target) {
        auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        if(!gpu) throw std::runtime_error("Metal no disponible");
        auto renderer=std::make_unique<Renderer>(gpu.get(),track,assets,0,4,live.selectedLight);
        if(interrupted) return;
        auto pose=std::make_unique<VideoFrame>();
        Movie recorder(target.movie.c_str(),edit.stereo,&interrupted);
        std::future<void> audio;
        if(edit.stereo) audio=std::async(std::launch::async,[&] {
            try {mix(recorder);}
            catch(...) {interrupted=true;throw;}
        });
        auto count=edit.frames();
        try {
            for(int i=0;!interrupted && i<count;++i) @autoreleasepool {
                if(!read(edit.frame(i),*pose)) throw std::runtime_error("Repetición interrumpida");
                auto shot=tvView(live,*pose);
                renderer->draw(shot);
                recorder.frame(*renderer,i);
                frames=i+1;
            }
            if(!interrupted) [recorder.video markAsFinished];
            if(audio.valid()) audio.get();
            if(interrupted) return;
            recorder.finish(count);
            if(interrupted) return;
            name=target.publish(live.selected);
            result=MovieEdit::saved;
        } catch(...) {
            interrupted=true;
            if(audio.valid()) audio.wait();
            throw;
        }
    }
    void work() noexcept {
        pthread_setname_np("Autodromo.ClipExport");
        @autoreleasepool {
            try {render();}
            catch(const std::exception& e) {
                if(!cancelled) std::fprintf(stderr,"Video: %s\n",e.what());
            }
        }
        if(cancelled && result!=MovieEdit::saved) result=MovieEdit::cancelled;
        done.store(true,std::memory_order_release);
    }
public:
    Job(const Options& options,const Track& track,const MovieEdit& edit,Read reader)
        :track(track),edit(edit),read(std::move(reader)),assets(options.resources),dir(options.movies),live(options.view) {
        live.selectedLight=options.light;
        live.session=options.session;
        live.width=width;
        live.height=height;
        live.adaptive=live.showScale=live.performance=live.hints=live.details=false;
        live.scale=1;
        live.bloom=live.motion=live.contacts=live.useFX=true;
        live.program=true;
        live.edit=nullptr;
        live.garage=nullptr;
        live.traffic=nullptr;
        live.hud=edit.overlay;
        live.intervalMs=1000./fps;
        live.muted=!edit.stereo;
        live.targetPresentation=live.callbackTime=0;
        live.displayed.reset();
    }
    void launch() {
        // Scene construction uses several large local geometry tables.
        pthread_attr_t attr;
        int err=pthread_attr_init(&attr);
        if(!err) {
            err=pthread_attr_setstacksize(&attr,4*1024*1024);
            if(!err) err=pthread_create(&thread,&attr,[](void* opaque)->void* {
                static_cast<Job*>(opaque)->work();
                return nullptr;
            },this);
            pthread_attr_destroy(&attr);
        }
        if(err) throw std::system_error(err,std::generic_category(),"Iniciar exportación");
        launched=true;
    }
    void cancel() override {cancelled=true;interrupted=true;}
    bool poll(MovieEdit& state) override {
        state.progress=unsigned(frames.load());
        if(!done.load(std::memory_order_acquire)) return false;
        state.result=result;
        state.file=name;
        state.progress=unsigned(frames.load());
        return true;
    }
    ~Job() override {
        if(launched) {
            if(!done.load()) cancel();
            pthread_join(thread,nullptr);
        }
    }
};
}
std::unique_ptr<ClipExport> ClipExport::start(const Options& options,const Track& track,const MovieEdit& edit,Read read) {
    auto job=std::make_unique<Job>(options,track,edit,std::move(read));
    job->launch();
    return job;
}
}
