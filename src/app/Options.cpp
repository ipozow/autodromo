#include "Options.hpp"
#include <charconv>
#include <cstdio>
#include <string_view>
#include <stdexcept>

namespace autodromo {
namespace {
template<class T>T number(std::string_view text,T lo,T hi) {
    T n{};
    auto [end,err]=std::from_chars(text.data(),text.data()+text.size(),n);
    if(err!=std::errc{} || end!=text.data()+text.size() || !(lo<=n && n<=hi))
        throw std::runtime_error("Parámetro fuera de rango: "+std::string(text));
    return n;
}
}
Options arguments(int argc,char** argv) {
    Options o;
    o.view.width=1920;o.view.height=1080;
    bool raceSettings=false,specifiedWarmup=false,specifiedCamera=false,specifiedCursor=false;
    for(int i=1;i<argc;++i) {
        std::string_view arg=argv[i];
        auto next=[&]() -> std::string_view {
            if(++i>=argc) throw std::runtime_error("Falta el valor de "+std::string(arg));
            return argv[i];
        };
        if(arg=="--benchmark" || arg=="--window-benchmark") {
            o.frames=number<unsigned>(next(),1,1000000);
            o.offscreen=arg=="--benchmark";
            o.scripted=true;
        } else if(arg=="--size") {
            auto pair=next();
            auto cut=pair.find('x');
            if(cut==pair.npos) throw std::runtime_error("Tamaño esperado: ANCHOxALTO");
            o.view.width=number<unsigned>(pair.substr(0,cut),480,7680);
            o.view.height=number<unsigned>(pair.substr(cut+1),320,4320);
            o.explicitSize=true;
        } else if(arg=="--camera") {
            specifiedCamera=true;
            auto camera=next();
            if(camera=="chase") o.view.camera=Camera::chase;
            else if(camera=="cabin") o.view.camera=Camera::cabin;
            else if(camera=="quarter") o.view.camera=Camera::quarter;
            else if(camera=="nose") o.view.camera=Camera::nose;
            else if(camera=="front") o.view.camera=Camera::front;
            else if(camera=="trackside") o.view.camera=Camera::trackside;
            else throw std::runtime_error("Cámara desconocida");
        } else if(arg=="--scale") o.view.scale=number<float>(next(),.5f,1.f);
        else if(arg=="--latency") o.latency=number<unsigned>(next(),1,2);
        else if(arg=="--msaa") {
            o.samples=number<unsigned>(next(),1,4);
            if(o.samples==3) throw std::runtime_error("Muestras válidas: 1, 2, 4");
        }
        else if(arg=="--car") {
            auto id=next();
            auto car=std::find_if(cars.begin(),cars.end(),[&](Car c){return id==spec(c).id;});
            if(car==cars.end()) throw std::runtime_error("Usa --car cala, bruma, filo o arco");
            o.view.car=*car;
            o.carExplicit=true;
        } else if(arg=="--weather") {
            o.weatherExplicit=true;
            auto weather=next();
            if(weather=="dry") o.session.weather=Weather::dry;
            else if(weather=="rain") o.session.weather=Weather::rain;
            else if(weather=="storm") o.session.weather=Weather::storm;
            else throw std::runtime_error("Usa --weather dry, rain o storm");
        } else if(arg=="--guide" || arg=="--traction" || arg=="--stability" || arg=="--abs" || arg=="--no-aids") {
            o.aidsExplicit=true;
            if(arg=="--guide") o.session.aids.line=true;
            if(arg=="--traction") o.session.aids.traction=true;
            if(arg=="--stability") o.session.aids.stability=true;
            if(arg=="--abs") o.session.aids.abs=true;
            if(arg=="--no-aids") o.session.aids={};
        } else if(arg=="--light") {
            auto key=next();
            if(key=="day") o.light=Light::day;
            else if(key=="afternoon") o.light=Light::afternoon;
            else if(key=="sunset") o.light=Light::sunset;
            else throw std::runtime_error("Usa --light day, afternoon o sunset");
        } else if(arg=="--track") {
            o.circuitExplicit=true;
            auto name=next();
            if(name=="panorama") o.circuit=Circuit::panorama;
            else if(name=="bahia") o.circuit=Circuit::bahia;
            else if(name=="spa") o.circuit=Circuit::spa;
            else throw std::runtime_error("Circuito desconocido");
        }
        else if(arg=="--start") o.startDistance=number<float>(next(),-7004,7004);
        else if(arg=="--lap") o.lap=number<unsigned>(next(),1,5);
        else if(arg=="--practice" || arg=="--race") {
            if(o.session.mode!=Discipline::timeTrial) throw std::runtime_error("Elige una sola modalidad");
            o.session.mode=arg=="--race"?Discipline::race:Discipline::practice;
        }
        else if(arg=="--mixed-grid") {
            raceSettings=o.session.mixed=true;
        }
        else if(arg=="--laps") {
            o.session.laps=number<unsigned>(next(),1,5);
            if(o.session.laps%2==0) throw std::runtime_error("Usa --laps 1, 3 o 5");
            raceSettings=true;
        } else if(arg=="--difficulty") {
            o.session.level=number<unsigned>(next(),0,2);
            raceSettings=true;
        }
        else if(arg=="--session-smoke") o.sessionSmoke=true;
        else if(arg=="--garage-smoke") o.garageSmoke=true;
        else if(arg=="--no-present") o.noPresent=true;
        else if(arg=="--no-inset") o.view.autoReplay=false;
        else if(arg=="--ghost") {
            auto mode=next();
            if(mode=="previous") o.ghost=GhostMode::previous;
            else if(mode=="best") o.ghost=GhostMode::best;
            else if(mode=="hidden") o.ghost=GhostMode::hidden;
            else throw std::runtime_error("Usa --ghost previous, best o hidden");
        }
        else if(arg=="--no-ghost") o.ghost=GhostMode::hidden;
        else if(arg=="--follow") o.follow=true;
        else if(arg=="--times") {o.view.sheet=true; o.view.paused=true;}
        else if(arg=="--review") o.review=number<unsigned>(next(),1,32);
        else if(arg=="--completed") o.completed=true;
        else if(arg=="--cursor") {o.cursor=number<double>(next(),0,1200); specifiedCursor=true;}
        else if(arg=="--at") o.leadSeconds=number<float>(next(),0,600);
        else if(arg=="--capture") o.capture=next();
        else if(arg=="--csv") o.csv=next();
        else if(arg=="--warmup"){o.warmup=number<unsigned>(next(),0,20000);specifiedWarmup=true;}
        else if(arg=="--mute") o.view.muted=true;
        else if(arg=="--telemetry") o.view.details=true;
        else if(arg=="--no-hints") o.view.hints=false;
        else if(arg=="--no-hud") o.view.hud=false;
        else if(arg=="--no-fx") o.view.useFX=false;
        else if(arg=="--full-grid") o.view.fullGrid=true;
        else if(arg=="--frustum-only") o.view.frustumOnly=true;
        else if(arg=="--profile-gpu") o.view.profileGPU=true;
        else if(arg=="--blur") o.view.motion=true;
        else if(arg=="--no-bloom") o.view.bloom=false;
        else if(arg=="--no-blur") o.view.motion=false;
        else if(arg=="--fullscreen") o.fullscreen=true;
        else if(arg=="--panel") o.panel=true;
        else if(arg=="--trial-smoke") o.trialSmoke=true;
        else if(arg=="--smoke") {o.smoke=true; o.view.muted=true; o.frames=160;}
        else if(arg=="--help" || arg=="-h") o.help=true;
        else if(arg.starts_with("-psn_")) continue;
        else if(arg=="-NSDocumentRevisionsDebugMode" || arg=="-ApplePersistenceIgnoreState") (void)next();
        else throw std::runtime_error("Opción desconocida: "+std::string(arg));
    }
    if(raceSettings && !o.session.racing()) throw std::runtime_error("Usa --race con --laps, --difficulty o --mixed-grid");
    if(o.session.racing() && (o.startDistance!=-43 || o.smoke))
        throw std::runtime_error("Las carreras salen en la parrilla");
    if(!o.capture.empty()) {
        if(o.frames && !o.offscreen) throw std::runtime_error("--capture requiere una ejecución fuera de pantalla");
        o.offscreen=true;
        if(!o.frames) o.frames=1;
    }
    if(o.noPresent && ((!o.garageSmoke && !o.sessionSmoke) || o.latency || o.panel || o.fullscreen))
        throw std::runtime_error("--no-present se usa con --garage-smoke o --session-smoke sin opciones de presentación");
    if(o.garageSmoke) {
        if(o.sessionSmoke || o.frames || o.trialSmoke || o.offscreen || o.lap || o.follow ||
           o.carExplicit || o.circuitExplicit || o.leadSeconds || !o.session.timed())
            throw std::runtime_error("--garage-smoke requiere una sesión de garaje independiente");
        o.view.muted=true;
    }
    if(o.sessionSmoke) {
        if(o.frames || o.offscreen || specifiedWarmup || o.smoke || o.trialSmoke || o.lap || o.follow ||
            !o.session.timed() || o.circuit!=Circuit::panorama || o.leadSeconds || specifiedCamera)
            throw std::runtime_error("--session-smoke requiere su propia sesión de Mount Panorama");
        o.view.muted=true;
        o.light=Light::day;
        o.view.autoReplay=o.view.hud=true;
        o.view.details=false;
        o.ghost=defaultGhost;
    }
    if(o.trialSmoke) {
        if(o.frames || o.offscreen || specifiedWarmup || o.smoke || !o.session.timed() || o.circuit!=Circuit::panorama)
            throw std::runtime_error("--trial-smoke requiere una prueba independiente de Mount Panorama");
        o.scripted=true;
        o.frames=170;
        o.view.muted=true;
        o.follow=true;
        o.lap=2;
        o.leadSeconds=118.5f;
        o.ghost=defaultGhost;
    }
    if(o.smoke && (o.offscreen || o.scripted)) throw std::runtime_error("--smoke es una prueba de ventana independiente");
    if(o.panel && (o.fullscreen || o.offscreen))
        throw std::runtime_error("--panel requiere una ventana sin --fullscreen");
    if(o.offscreen && o.latency>0) throw std::runtime_error("--latency requiere una ventana");
    if(o.offscreen && o.fullscreen) throw std::runtime_error("--fullscreen requiere una ventana");
    if(specifiedWarmup && !o.scripted) throw std::runtime_error("--warmup requiere un benchmark");
    if(o.view.fullGrid && (!o.offscreen || !o.session.racing())) throw std::runtime_error("--full-grid requiere una prueba fuera de pantalla con --race");
    if(o.view.frustumOnly && !o.offscreen) throw std::runtime_error("--frustum-only requiere una prueba fuera de pantalla");
    if(o.view.profileGPU && o.csv.empty()) throw std::runtime_error("--profile-gpu requiere --csv");
    if(!o.csv.empty() && !o.frames) throw std::runtime_error("--csv requiere una ejecución con número finito de fotogramas");
    if(!o.offscreen && !o.scripted && o.leadSeconds>0) throw std::runtime_error("--at requiere una medición o captura");
    if(o.lap && (!o.session.timed() || (!o.offscreen && !o.scripted)))
        throw std::runtime_error("--lap requiere una contrarreloj en una medición o captura");
    if(o.follow && (!o.session.timed() || o.lap==1 || (!o.offscreen && !o.scripted)))
        throw std::runtime_error("--follow requiere contrarreloj de prueba desde la parrilla o desde --lap 2 o superior");
    if((o.view.sheet || o.review) && (o.capture.empty() || o.scripted || !o.session.timed() || (o.view.sheet && o.review)))
        throw std::runtime_error("Usa --times o --review con una captura de contrarreloj sin benchmark");
    if(!o.review && (specifiedCursor || o.view.camera==Camera::trackside))
        throw std::runtime_error("--cursor y la cámara trackside requieren --review");
    if(!o.review && !o.view.sheet && o.completed)
        throw std::runtime_error("--completed requiere --times o --review");
    if(o.review && !specifiedCamera) o.view.camera=Camera::trackside;
    if(!specifiedWarmup && o.scripted && !o.trialSmoke) o.warmup=60;
    return o;
}
void usage() {
    std::puts("Autódromo " AUTODROMO_VERSION " · Apple Silicon\n"
              "  --car cala|bruma|filo|arco    select vehicle (default bruma)\n"
              "  --light day|afternoon|sunset   select lighting\n"
              "  --weather dry|rain|storm    select track conditions\n"
              "  --guide --traction --stability --abs    enable individual aids\n"
              "  --no-aids               reset aid selection\n"
              "  --track panorama|bahia|spa    select circuit\n"
              "  --garage-smoke          check profiles and garage input with a temporary store\n"
              "  --session-smoke         exercise virtual controller and session switching in a window\n"
              "  --no-present            render garage/session checks privately without display timing\n"
              "  --race                  race five AI drivers (one-make by default)\n"
              "  --mixed-grid            all four models, with their own performance\n"
              "  --laps 1|3|5            race distance (default 3)\n"
              "  --difficulty 0|1|2      AI pace (default 1)\n"
              "  --practice              drive without time trial timing\n"
              "  --no-inset              disable automatic corner replays\n"
              "  --ghost MODE            best (default), previous or hidden\n"
              "  --no-ghost              hide the reference car on track\n"
              "  --lap N                 measure --at from the start of lap N\n"
              "  --follow                vary the selected lap or lap two from the grid\n"
              "  --times                 capture the timing table while paused\n"
              "  --review N --cursor S   review corner N at second S of the replay\n"
              "  --completed             use the last complete lap with --times or --review\n"
              "  --benchmark N           run a repeatable offscreen drive\n"
              "  --window-benchmark N    run a real-time drive in a window\n"
              "  --full-grid             disable AI level of detail in offscreen race comparisons\n"
              "  --frustum-only          bypass terrain occlusion in offscreen comparisons\n"
              "  --profile-gpu           include Metal stage timestamps in --csv\n"
              "  --warmup N --csv path   omit N rows from the summary and log every row\n"
              "  --capture image.png     save the final offscreen frame\n"
              "  --at seconds            simulate until this time before capture\n"
              "  --size 1920x1080        request an output size in pixels\n"
              "  --fullscreen            use native macOS full screen\n"
              "  --panel                 cover the main display with a borderless window\n"
              "  --latency 1|2           set preferred latency (automatic by default)\n"
              "  --camera chase|cabin|quarter|nose|front|trackside --start meters\n"
              "  --scale 0.5..1 --msaa 1|2|4 --no-fx --blur --no-blur --no-bloom\n"
              "  --no-hud --telemetry --no-hints --mute\n"
              "  --trial-smoke           check time trials and replays in a window\n"
              "  --smoke                 check window, controls and muted audio output");
}
}
