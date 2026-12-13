// Offline pixel comparison at the same simulation ticks, without a HUD.
// The three colour components are display-referred sRGB code values [0,255].
#include "render/Device.hpp"
#include "render/Renderer.hpp"
#include "sim/LapRun.hpp"
#include <string_view>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>

using namespace autodromo;
namespace {
constexpr unsigned width = 3456, height = 2234;
using Image = std::vector<std::byte>;
struct Error {
    double mean{}, rms{};
    unsigned p99{};
};
Error difference(const Image& reference, const Image& other) {
    if (reference.size() != other.size() || reference.size() != width * height * 4)
        throw std::runtime_error("Resoluciones incompatibles");
    std::uint64_t sum = 0, squared = 0;
    std::array<unsigned, 256> byPeak{};
    constexpr unsigned pixels = width * height;
    for (unsigned i = 0; i < pixels; ++i) {
        int peak = 0;
        for (unsigned channel = 0; channel < 3; ++channel) {
            unsigned p = i * 4 + channel;
            int e = std::abs(int(reference[p]) - int(other[p]));
            sum += e;
            squared += e * e;
            peak = std::max(peak, e);
        }
        ++byPeak[peak];
    }
    unsigned seen = 0, p99 = 0;
    while (p99 < 255 && (seen += byPeak[p99]) * 100 < pixels * 99) ++p99;
    return {double(sum) / (3 * pixels), std::sqrt(double(squared) / (3 * pixels)), p99};
}

struct Path {
    unsigned percent;
    bool fx;
};
void capture(Renderer& renderer, Request r, Path path, Image& image) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    r.scale = path.percent / 100.f;
    r.useFX = path.fx;
    renderer.draw(r);
    renderer.copyFrame(image, width * 4);
    const auto& latest = renderer.metrics().latest;
    if (latest.metalFX != path.fx || latest.width != std::lround(width * r.scale) ||
        latest.height != std::lround(height * r.scale) || latest.outputWidth != width ||
        latest.outputHeight != height || latest.msaa != 4 || !latest.motion)
        throw std::runtime_error("Se usó una ruta de imagen diferente a la solicitada");
}
}

int main(int argc, char** argv) {
    const bool mountain = argc == 4 && std::string_view(argv[3]) == "--panorama";
    if (argc != 3 && !mountain) {
        std::fprintf(stderr, "Usage: compare_scale resource_directory output.csv [--panorama]\n");
        return 1;
    }
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    try {
        auto gpu = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        auto caps = queryDevice(gpu.get());
        if (!caps.spatial) throw std::runtime_error("Para comparar ambas rutas se necesita MetalFX espacial");
        Track track(mountain ? Circuit::panorama : Circuit::bahia, argv[1]);
        LapRun run(track, -43, mountain);
        if (mountain) run.seek(2, 0, true);
        Renderer renderer(gpu.get(), track, argv[1]);
        std::ofstream csv(argv[2]);
        csv.exceptions(std::ios::failbit | std::ios::badbit);
        csv << "camera,tick,time_s,station_m,internal_w,internal_h,output_w,output_h,"
               "percent,metal4fx,mae_rgb,rms_rgb,p99_max_rgb\n";
        Request r;
        r.width = width;
        r.height = height;
        r.hud = false;
        r.motion = true;
        Image ref(4 * width * height), other(ref.size());
        constexpr int bahia[] = {3, 5, 7, 9, 11, 13};
        constexpr int panorama[] = {4, 25, 50, 80, 96, 109, 117, 126, 134, 138, 151, 174};
        std::span<const int> seconds = mountain ? std::span<const int>(panorama) : std::span<const int>(bahia);
        r.timed = mountain;
        r.selected = track.id();
        // CSV ticks are relative to the beginning of the selected lap. Lights,
        // wind, trails and animations still use the full simulation clock.
        const auto start = run.ticks;
        for (int second : seconds) {
            const auto tick = second * FixedClock::hz;
            while (run.ticks - start < unsigned(tick)) run.step();
            r.pose = run.car.state();
            if (mountain) {
                r.trial = run.trial.read();
                if (r.trial.lap != 2 || !r.trial.hasGhost)
                    throw std::runtime_error("Falta la referencia de la primera vuelta");
                r.trail = run.wake();
            }
            r.time = float(run.ticks) / FixedClock::hz;
            for (auto camera : {Camera::chase, Camera::cabin}) {
                r.camera = camera;
                capture(renderer, r, {100, false}, ref);
                for (Path path : {Path{80, true}, Path{80, false}, Path{67, true}}) {
                    capture(renderer, r, path, other);
                    auto diff = difference(ref, other);
                    const auto& latest = renderer.metrics().latest;
                    csv << (camera == Camera::chase ? "chase" : "cabin") << ',' << tick << ','
                        << second << ',' << run.car.contact().road.distance << ',' << latest.width << ','
                        << latest.height << ',' << width << ',' << height << ',' << path.percent << ','
                        << path.fx << ',' << diff.mean << ',' << diff.rms << ',' << diff.p99 << '\n';
                }
            }
        }
        csv.close();
        std::printf("%zu referencias y %zu reconstrucciones a %u por %u\n",
                    seconds.size() * 2, seconds.size() * 6, width, height);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Comparación: %s\n", error.what());
        return 2;
    }
}
