#include "Drive.hpp"
#include "render/PhotoLayout.hpp"
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <unistd.h>

namespace autodromo {
void Drive::adjustPhoto(Key key) {
    switch(key) {
        case Key::up:case Key::down:
            photo_.select(key==Key::up?-1:1);
            break;
        case Key::left:case Key::right:
            photo_.hold=0;
            photo_.adjust(photo_.selected,key==Key::left?-1:1);
            break;
        case Key::camera:photo_.reset(photo_.preset+1);break;
        case Key::reset:photo_.reset();break;
        case Key::hud:
            photo_.result={};
            photo_.hidden=!photo_.hidden;
            break;
        case Key::inset:photo_.thirds=!photo_.thirds;break;
        case Key::confirm:
            photo_.requested=true;
            photo_.result={};
            break;
        case Key::times:case Key::replay:case Key::pause:case Key::inspect:
            photo_={};
            release();
            input_.clear();
            resetClock();
            break;
        default:break;
    }
}
void Drive::pressPhoto(float x,float y) {
    const auto& view=options_.view;
    PhotoLayout l(view.width,view.height);
    float dx=x*l.w-l.x,py=y*l.h;
    if(photo_.hidden) return adjustPhoto(Key::hud);
    if(dx>=0 && dx<=l.width && py>=l.first && py<l.first+Photo::controls*l.row) {
        photo_.selected=unsigned((py-l.first)/l.row);
        if(dx<34 || dx>l.width-34) adjustPhoto(dx<34?Key::left:Key::right);
    } else if(dx>=0 && dx<=l.width && py>=l.foot && py<l.foot+44) {
        adjustPhoto(dx<l.width*.5f?Key::camera:Key::inset);
    } else if(dx>=0 && dx<=l.width && py>=l.saveY && py<l.saveY+44) {
        adjustPhoto(Key::confirm);
    } else if(x*l.w>=l.w-164 && x*l.w<=l.w-28 && py>=l.y && py<=l.y+39) {
        adjustPhoto(Key::inspect);
    } else if(view.padHints && x*l.w>=l.w-164 && x*l.w<=l.w-28 && py>=l.y+46 && py<=l.y+85) {
        openEditor();
    } else rotating_=true;
}
void Drive::savePhoto(Request& view) {
    namespace fs=std::filesystem;
    photo_.requested=false;
    try {
        auto dir=options_.photos;
        if(dir.empty()) throw std::runtime_error("Carpeta de fotos no disponible");
        fs::create_directories(dir);
        auto name=(dir/".autodromo-XXXXXX.png").string();
        int fd=mkstemps(name.data(),4);
        if(fd==-1) throw std::system_error(errno,std::generic_category(),"Preparar foto");
        close(fd);
        struct Temporary {
            const char* path;
            ~Temporary(){if(path) unlink(path);}
        } tmp{name.c_str()};
        // The full-resolution scene is already integrated. Resolve it
        // without the control panel, reticle or results banner.
        view.hud=false;
        renderer_.draw(view);
        renderer_.saveFrame(name);
        std::time_t now=std::time(nullptr);
        std::tm local{};
        localtime_r(&now,&local);
        char stamp[32]{};
        std::strftime(stamp,sizeof stamp,"%Y%m%d-%H%M%S",&local);
        auto track=options_.circuit==Circuit::spa?"Spa":
                   options_.circuit==Circuit::panorama?"Panorama":"Bahia";
        // Atomic publication on the destination volume. The second
        // press in the same second can never replace an earlier photo.
        for(unsigned i=1;i<=999;++i) {
            std::snprintf(photo_.file.data(),photo_.file.size(),"%s-%s-%02u.png",track,stamp,i);
            if(renamex_np(tmp.path,(dir/photo_.file.data()).c_str(),RENAME_EXCL)==0) {
                tmp.path=nullptr;
                break;
            }
            if(errno!=EEXIST || i==999) throw std::system_error(errno,std::generic_category(),"Guardar foto");
        }
        photo_.result=Photo::Result::saved;
    } catch(const std::exception& e) {
        photo_.result=Photo::Result::error;
        std::fprintf(stderr,"Foto: %s\n",e.what());
    }
    view.photo=photo_;
    view.hud=true;
}
}
