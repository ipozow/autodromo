// Capture real game states. stdout is a media pipe, status goes to stderr.
#include "Edit.hpp"
#include "Lettering.hpp"
#include "Mix.hpp"
#include <Accelerate/Accelerate.h>
#include <unistd.h>
#include <charconv>
#include <system_error>

namespace spot {
using Pixel=std::array<unsigned char,4>;
using Picture=std::vector<Pixel>;

void emit(FILE* stream,const void* bytes,size_t bytesCount) {
    if(std::fwrite(bytes,1,bytesCount,stream)!=bytesCount)
        throw std::system_error(errno,std::generic_category(),"Salida de vídeo");
}
int number(std::string_view token) {
    int value{};
    auto last=token.data()+token.size();
    auto [p,err]=std::from_chars(token.data(),last,value);
    if(err!=std::errc{} || p!=last) throw std::invalid_argument("Número de fotograma inválido");
    return value;
}
struct Exposure {
    Stage stage;
    unsigned w,h;
    bool draft;
    Picture frame;
    std::vector<std::array<unsigned,3>> flux;
    std::array<unsigned,256> linear{};
    std::array<unsigned char,65536> display{};
    Exposure(const char* assets,const Track& track,unsigned width,unsigned height,bool proof)
     :stage(assets,track),w(width),h(height),draft(proof),frame(w*h),flux(w*h) {
        for(unsigned i=0;i<linear.size();++i) {
            double x=i/255.;
            linear[i]=unsigned(std::round(65535*(x<=.04045?x/12.92:std::pow((x+.055)/1.055,2.4))));
        }
        for(unsigned i=0;i<display.size();++i) {
            double x=i/65535.;
            display[i]=static_cast<unsigned char>(std::round(255*(x<=.0031308?x*12.92:1.055*std::pow(x,1/2.4)-.055)));
        }
    }
    void shoot(Take& s,Picture& output) {
        // Set a fixed gate for each shot. A moving lens changes parallax in
        // the renderer. No interpolation between already rendered frames.
        auto aa=draft?1.18f:1.32f;
        auto even=[](float x){return unsigned(std::lround(.5f*x))*2;};
        unsigned fw=even(w*aa),fh=even(h*aa);
        unsigned rw=even(fw*s.zoom),rh=even(fh*s.zoom);
        if(w>h) rw=std::max(rw,even(fw*std::max(s.x,1-s.x)*2)+2);
        else rh=std::max(rh,even(fh*std::max(s.y,1-s.y)*2)+2);
        int left=int(std::lround(rw*.5f-fw*s.x)),top=int(std::lround(rh*.5f-fh*s.y));
        if(left<0 || top<0 || left+fw>rw || top+fh>rh)
            throw std::runtime_error("Encuadre fuera de la imagen");
        stage.shoot(s.frame,rw,rh);
        vImage_Buffer input{stage.pixels.data()+4*(top*rw+left),fh,fw,rw*4};
        vImage_Buffer scaled{output.data(),h,w,w*4};
        if(vImageScale_ARGB8888(&input,&scaled,nullptr,kvImageHighQualityResampling)!=kvImageNoError)
            throw std::runtime_error("No se pudo reducir la captura de Metal");
    }
    void expose(std::span<Take> sequence) {
        if(sequence.size()==1) {shoot(sequence.front(),frame);return;}
        std::fill(flux.begin(),flux.end(),std::array<unsigned,3>{});
        for(auto& shot:sequence) {
            auto samplePool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
            shoot(shot,frame);
            for(size_t i=0;i<frame.size();++i)
                for(int j=0;j<3;++j) flux[i][j]+=linear[frame[i][j]];
        }
        unsigned n=unsigned(sequence.size());
        for(size_t i=0;i<frame.size();++i) {
            for(int j=0;j<3;++j) frame[i][j]=display[(flux[i][j]+n/2)/n];
            frame[i][3]=255;
        }
    }
};
int render(int argc,char** argv,FILE* stream) {
    if(argc<3) throw std::invalid_argument("make_trailer <resources> audio|audio15|select15|4x5|16x9 [inicio fin paso divisor muestras]");
    auto assets=argv[1];
    auto format=std::string_view(argv[2]);
    if(format=="select15") {
        std::fputs("select='",stream);
        for(size_t i=0;i<shortEdit.size();++i) {
            auto part=shortEdit[i];
            std::fprintf(stream,"%sbetween(n,%d,%d)",i?"+":"",part.first,part.first+part.frames-1);
        }
        std::fputs("',setpts=N/(30*TB),",stream);
        return 0;
    }
    Track track(Circuit::panorama,assets);
    bool audio=format=="audio" || format=="audio15",wide=format=="16x9";
    if(!audio && !wide && format!="4x5") throw std::invalid_argument("Formato desconocido");
    auto arg=[&](int i,int value){return i<argc?number(argv[i]):value;};
    int from=arg(3,0),until=arg(4,end),every=arg(5,1),scale=arg(6,1),samples=arg(7,48);
    if(from<0 || from>=until || until>end || every<1 || scale<1 || scale>5 || samples<1 || samples>64)
        throw std::invalid_argument("Intervalo o calidad no válidos");
    if(audio) samples=1;
    unsigned w=(wide?1920:1080)/scale,h=(wide?1080:1350)/scale;
    std::vector<Take> shots;
    std::array<size_t,end+1> counts{};
    for(int i=from;i<until;i+=every) {
        if(audio) {
            for(int j=0;j<blocks;++j) shots.push_back(cutAt(i+float(j)/blocks,wide));
            continue;
        }
        auto shot=cutAt(i,wide);
        // In-car and live spectator cameras already have shutter vectors.
        // A camera moving with the car instead integrates the whole scene
        // with a 180 degree shutter and the game's own pose interpolator.
        int target=(i>=wheel && i<grid) || (i>=sprint && i<high)?48:
                   (i>=grid && i<mountain)?24:i>=logo?20:12;
        int n=std::min(samples,shot.hud?1:shot.tracking()?target:2);
        counts[i]=size_t(n);
        for(int j=0;j<n;++j) {
            auto s=cutAt(i+.50f*j/n,wide);
            if(s.tracking() && n>2) s.frame.motion=false;
            shots.push_back(s);
        }
    }
    sample(shots,track);
    if(audio) {
        if(shots.size()!=end*blocks) throw std::invalid_argument("La mezcla requiere el montaje completo");
        auto stereo=mix(shots,format=="audio15");
        emit(stream,stereo.data(),stereo.size()*sizeof(float));
        return 0;
    }
    Exposure film(assets,track,w,h,scale>1);
    for(int i=from,index=0;i<until;index+=counts[i],i+=every) {
        auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        auto& s=shots[index];
        film.expose(std::span(shots).subspan(index,counts[i]));
        lettering(film.frame.data(),w,h,wide,i,s,track);
        emit(stream,film.frame.data(),4*w*h);
        if(i%30==0 || i+every>=until) std::fprintf(stderr,"Frame %d / %d\n",i+1,until);
    }
    return 0;
}
} // namespace spot

int main(int argc,char** argv) try {
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    FILE* stream=fdopen(dup(STDOUT_FILENO),"wb");
    if(!stream || dup2(STDERR_FILENO,STDOUT_FILENO)<0) throw std::runtime_error("No hay canal de exportación");
    int status=spot::render(argc,argv,stream);
    if(std::fclose(stream)) throw std::runtime_error("No se pudo finalizar la secuencia");
    return status;
} catch(const std::exception& e) {
    std::fprintf(stderr,"Tráiler: %s\n",e.what());
    return 1;
}
