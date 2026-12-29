#include "Options.hpp"
#include "online/Client.hpp"
#include <charconv>
#include <sstream>
#include <cstdio>
#include <string_view>
#include <stdexcept>

namespace autodromo {
namespace {
template<class T>T number(std::string_view text,T lo,T hi) {
    T n{};
    bool valid;
    if constexpr(std::is_floating_point_v<T>) {
        // Floating-point from_chars requires macOS 26. Parse CLI decimal
        // points independently of the language of the driver's Mac.
        std::istringstream input{std::string(text)};
        input.imbue(std::locale::classic());
        valid=!text.empty() && text.front()!='+' && (input>>std::noskipws>>n) && input.eof();
    } else {
        auto [end,err]=std::from_chars(text.data(),text.data()+text.size(),n);
        valid=err==std::errc{} && end==text.data()+text.size();
    }
    if(!valid || !(lo<=n && n<=hi))
        throw std::runtime_error("Parámetro fuera de rango: "+std::string(text));
    return n;
}
}
Options arguments(int argc,char** argv) {
    Options o;
    o.view.width=1920;o.view.height=1080;
    bool fixedScale=false;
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
        } else if(arg=="--scale") {
            o.view.scale=number<float>(next(),.5f,1.f);
            fixedScale=true;
        } else if(arg=="--adaptive") o.view.adaptive=true;
        else if(arg=="--dynamic") o.session.weekend.changing=true;
        else if(arg=="--server") {
            o.serverExplicit=true;
            o.server=next();
            if(o.server.ends_with('/')) o.server.pop_back();
            if(!online::validOrigin(o.server)) throw std::invalid_argument("Uso: --server https://host o http://127.0.0.1:puerto");
        }
        else if(arg=="--wheel") o.wheel=true;
        else if(arg=="--ffb") {o.wheel=true;o.feedback=number<float>(next(),0,.30f);}
        else if(arg=="--manual") o.session.setup.transmission=Transmission::sequential;
        else if(arg=="--clutch") o.session.setup.transmission=Transmission::clutch;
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
            else if(key=="night") o.light=Light::night;
            else if(key=="cycle") o.light=Light::cycle;
            else throw std::runtime_error("Usa --light day, afternoon, sunset, night o cycle");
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
        else if(arg=="--weekend" || arg=="--qualify" || arg=="--class-grid" ||
                arg=="--stewards" || arg=="--strategy") {
            raceSettings=true;
            auto& weekend=o.session.weekend;
            if(arg=="--weekend") weekend.qualifying=weekend.byClass=weekend.stewards=weekend.strategy=true;
            else if(arg=="--qualify") weekend.qualifying=true;
            else if(arg=="--class-grid") weekend.byClass=true;
            else if(arg=="--stewards") weekend.stewards=true;
            else {
                weekend.strategy=true;
                auto plan=next();
                if(plan=="auto") weekend.pit=PitPlan::balanced;
                else if(plan=="early") weekend.pit=PitPlan::early;
                else if(plan=="late") weekend.pit=PitPlan::late;
                else if(plan=="call") weekend.pit=PitPlan::call;
                else throw std::runtime_error("Usa --strategy auto, early, late o call");
            }
        }
        else if(arg=="--tires" || arg=="--pit-tires") {
            auto kind=next();
            Compound selection;
            if(kind=="road") selection=Compound::road;
            else if(kind=="hard") selection=Compound::endurance;
            else if(kind=="soft") selection=Compound::soft;
            else if(kind=="rain") selection=Compound::rain;
            else if(kind=="touring") selection=Compound::touring;
            else if(arg=="--pit-tires" && kind=="auto") selection=Compound::automatic;
            else throw std::runtime_error("Neumáticos válidos: road, hard, soft, touring o rain");
            if(arg=="--pit-tires") {
                o.session.weekend.tires=selection;
                raceSettings=o.session.weekend.strategy=true;
            } else o.session.setup.compound=selection;
        }
        else if(arg=="--fuel") o.session.setup.fuel=number<unsigned>(next(),1,48);
        else if(arg=="--pressure") o.session.setup.pressure=number<unsigned>(next(),165,245);
        else if(arg=="--springs") o.session.setup.springs=number<int>(next(),-2,2);
        else if(arg=="--diff") o.session.setup.differential=number<int>(next(),-2,2);
        else if(arg=="--wing") o.session.setup.wing=number<int>(next(),-2,2);
        else if(arg=="--brake-bias") o.session.setup.tune.bias=number<int>(next(),-4,4);
        else if(arg=="--rear-trim") o.session.setup.tune.rearPressure=number<int>(next(),-4,4);
        else if(arg=="--bump") o.session.setup.tune.bump=number<int>(next(),-4,4);
        else if(arg=="--rebound") o.session.setup.tune.rebound=number<int>(next(),-4,4);
        else if(arg=="--bars") o.session.setup.tune.bars=number<int>(next(),-4,4);
        else if(arg=="--coast-lock") o.session.setup.tune.coast=number<int>(next(),-4,4);
        else if(arg=="--aero-balance") o.session.setup.tune.aero=number<int>(next(),-4,4);
        else if(arg=="--gearing") o.session.setup.tune.gearing=number<int>(next(),-4,4);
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
        else if(arg=="--broadcast") {
            o.replay.active=true;
            o.replay.cursor=number<double>(next(),0,1800);
        } else if(arg=="--subject") o.replay.subject=number<unsigned>(next(),0,fieldSize-1);
        else if(arg=="--lens") o.replay.lens=Lens(number<unsigned>(next(),0,5));
        else if(arg=="--review") o.review=number<unsigned>(next(),1,32);
        else if(arg=="--completed") o.completed=true;
        else if(arg=="--cursor") {o.cursor=number<double>(next(),0,1200); specifiedCursor=true;}
        else if(arg=="--at") o.leadSeconds=number<float>(next(),0,600);
        else if(arg=="--capture") o.capture=next();
        else if(arg=="--serial") o.serial=true;
        else if(arg=="--paced") o.paced=true;
        else if(arg=="--csv") o.csv=next();
        else if(arg=="--warmup"){o.warmup=number<unsigned>(next(),0,20000);specifiedWarmup=true;}
        else if(arg=="--mute") o.view.muted=true;
        else if(arg=="--no-radio") o.view.teamRadio=false;
        else if(arg=="--telemetry") o.view.details=true;
        else if(arg=="--no-hints") o.view.hints=false;
        else if(arg=="--no-hud") o.view.hud=false;
        else if(arg=="--no-fx") o.view.useFX=false;
        else if(arg=="--full-grid") o.view.fullGrid=true;
        else if(arg=="--frustum-only") o.view.frustumOnly=true;
        else if(arg=="--profile-gpu") o.view.profileGPU=true;
        else if(arg=="--blur") o.view.motion=true;
        else if(arg=="--no-bloom") o.view.bloom=false;
        else if(arg=="--no-ao") o.view.contacts=false;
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
    if(!o.session.setup.valid()) throw std::runtime_error("La presión trasera debe quedar entre 165 y 245 kPa");
    if(o.session.weekend.changing && o.session.timed())
        throw std::runtime_error("Usa --dynamic con --race o --practice");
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
    if(o.serial && (!o.offscreen || !o.scripted)) throw std::runtime_error("--serial requiere --benchmark");
    if(o.paced && (!o.offscreen || !o.scripted || o.serial))
        throw std::runtime_error("--paced requiere --benchmark sin --serial");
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
    if(o.replay.active && (o.review || o.view.sheet || o.capture.empty() || o.scripted || !o.leadSeconds))
        throw std::runtime_error("Usa --broadcast con --capture y --at");
    if((o.replay.subject || o.replay.lens!=Lens::director) && !o.replay.active)
        throw std::runtime_error("Usa --broadcast para seleccionar piloto o cámara de TV");
    if(o.replay.subject && !o.session.racing()) throw std::runtime_error("Usa --race para ver a un rival");
    if(!o.review && (specifiedCursor || o.view.camera==Camera::trackside))
        throw std::runtime_error("--cursor y la cámara trackside requieren --review");
    if(!o.review && !o.view.sheet && o.completed)
        throw std::runtime_error("--completed requiere --times o --review");
    if(o.review && !specifiedCamera) o.view.camera=Camera::trackside;
    if(!specifiedWarmup && o.scripted && !o.trialSmoke) o.warmup=60;
    if((o.wheel || o.session.setup.transmission!=Transmission::automatic) &&
       (o.frames || o.sessionSmoke || o.garageSmoke))
        throw std::runtime_error("El volante y el cambio manual requieren conducción interactiva");
    if(o.view.adaptive && (fixedScale || (o.offscreen && !o.paced) || o.noPresent))
        throw std::runtime_error("--adaptive requiere ventana o --paced y escala automática");
    if(!fixedScale && !o.frames && !o.garageSmoke && !o.sessionSmoke) o.view.adaptive=true;
    return o;
}
void usage() {
    std::puts("Autódromo " AUTODROMO_VERSION " · Apple Silicon\n"
              "  --car cala|bruma|filo|arco    select vehicle (default bruma)\n"
              "  --light day|afternoon|sunset|night|cycle   select lighting\n"
              "  --dynamic                 moving front and day/night in practice or race\n"
              "  --weather dry|rain|storm    select track conditions\n"
              "  --guide --traction --stability --abs    enable individual aids\n"
              "  --no-aids               reset aid selection\n"
              "  --track panorama|bahia|spa    select circuit\n"
              "  --garage-smoke          check profiles and garage input with a temporary store\n"
              "  --session-smoke         exercise virtual controller and session switching in a window\n"
              "  --no-present            render garage/session checks privately without display timing\n"
              "  --race                  race five AI drivers (one-make by default)\n"
              "  --weekend               qualifying, class grid, stewarding and pit strategy\n"
              "  --qualify --class-grid --stewards  enable individual race rules\n"
              "  --strategy auto|early|late|call  assisted pit stop (Z requests or cancels)\n"
              "  --tires road|hard|soft|touring|rain   initial compound in practice and racing\n"
              "  --pit-tires auto|road|hard|soft|touring|rain   service choice (F cycles while racing)\n"
              "  --fuel 1..48 --pressure 165..245 --springs -2..2 --diff -2..2 --wing -2..2\n"
              "  --brake-bias --rear-trim --bump --rebound --bars --coast-lock --aero-balance --gearing\n"
              "                          each takes -4..4 clicks from standard (practice and race)\n"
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
              "  --broadcast S --subject 0..5 --lens 0..5   TV replay from the start of the tape\n"
              "  --review N --cursor S   review corner N at second S of the replay\n"
              "  --completed             use the last complete lap with --times or --review\n"
              "  --benchmark N           run a repeatable offscreen drive\n"
              "  --serial                wait for GPU completion between benchmark frames\n"
              "  --paced                 issue frames at 60 Hz and audit GPU completion deadlines\n"
              "  --window-benchmark N    run a real-time drive in a window\n"
              "  --full-grid             disable AI level of detail in offscreen race comparisons\n"
              "  --frustum-only          bypass terrain occlusion in offscreen comparisons\n"
              "  --profile-gpu           include Metal stage timestamps in --csv\n"
              "  --warmup N --csv path   omit N rows from the summary and log every row\n"
              "  --capture image.png     save the final offscreen frame\n"
              "  --at seconds            simulate until this time before capture\n"
              "  --server ORIGIN         opt-in league host (HTTPS or loopback)\n"
              "  --wheel                 acquire a racing wheel and pedals when focused\n"
              "  --ffb 0.15              opt in to force feedback, wheel required (0 to 0.30)\n"
              "  --manual | --clutch     sequential paddles or manual gearbox with clutch\n"
              "  --adaptive              adapt to the target refresh rate in a window or with --paced\n"
              "  --size 1920x1080        request an output size in pixels\n"
              "  --fullscreen            use native macOS full screen\n"
              "  --panel                 cover the main display with a borderless window\n"
              "  --latency 1|2           set preferred latency (automatic by default)\n"
              "  --camera chase|cabin|quarter|nose|front|trackside --start meters\n"
              "  --scale 0.5..1 --msaa 1|2|4 --no-fx --blur --no-blur --no-bloom --no-ao\n"
              "  --no-hud --telemetry --no-hints --mute --no-radio\n"
              "  --trial-smoke           check time trials and replays in a window\n"
              "  --smoke                 check window, controls and muted audio output");
}
}
