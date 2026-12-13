# Build, validation and distribution

Start with [the prerequisites](../README.md#build-and-run). Use a physical Apple silicon Mac with a graphical session for the complete suite.

## What runs where

[GitHub Actions](../.github/workflows/ci.yml) uses an arm64 macOS 26 hosted runner with a read-only token. It verifies offline terrain reconstruction, compiles native libraries and test targets, runs CTest excluding the GPU label, audits the measurement fixtures and checks the source ZIP. It also compiles the app when the Metal Toolchain is available on the image. The workflow cannot establish physical GPU performance. No self-hosted runner or private credentials are needed.

Use `./tools/check_metal.sh out/local-check` on a trusted checkout to build the app, run all tests, create packages and repeat the build from the source ZIP. The final exact comparison requires the same GPU and toolchain as the reference images. For other environments follow the packaging instructions below without `--exact`.

## Development builds

```sh
cmake --preset xcode
cmake --build --preset xcode
ctest --preset xcode
open build/xcode/Autodromo.xcodeproj
```

Select the Autodromo scheme and My Mac destination. Xcode uses Debug. The release and debug presets use Unix Makefiles. Run each configuration separately or use this loop.

```sh
for preset in release debug xcode sanitize; do
  cmake --preset "$preset" && cmake --build --preset "$preset" && ctest --preset "$preset" || exit 1
done
```

After a release build, `ctest --preset release -LE gpu` selects CPU tests and `ctest --preset release -L gpu` selects the seven GPU tests. Use `python3 tests/test_mediciones.py -v` for the seven report tests and `python3 tests/test_distribution.py -v` for the offline source archive and local documentation links.

| Test family | What it exercises |
| --- | --- |
| dynamics.drive, contact, suspension, maneuvers | Wheel and tire forces, suspension response, driving maneuvers |
| dynamics.panorama, trial | Track geometry, projection, grade, interpolated crossings, sectors, corner timing, seeking, record integrity and save failures |
| dynamics.keyboard, worker | Digital steering, reversal, stick range, scripted laps, automatic replays, pause and resume |
| audio.synthesis | Engine, surface response, stereo motion, Doppler and continuity across 137-sample blocks |
| world.assets, integrity, terrain | Original car mesh, maps, materials, ambient visibility, hashes, terrain support and canopy clearance |
| world.specular, irradiance | Independent numerical integration and analytic lighting distributions |
| world.cameras, driver | Camera placement, plan scale and driver articulation |
| metal4.device, render, validation | Device capabilities, Bahía Clara rendering, MetalFX when available, API and shader validation with the [MSL fallback](architecture.md) |
| metal4.fence | Spatial and temporal fence error over 60 frames against triple resolution on each axis |
| metal4.mount, ghost-validation | Ghost on and off, rear view, timing inset, 23 corner cameras, braking signs and validation |
| diagnostics.telemetry | Sector rounding, interval statistics, pacing, largest differences and CSV output |
| input.extended, session | Controller mapping, virtual input, focus loss, scale and session changes using real simulation and a private Metal target |

## Sanitizers and concurrency

The sanitize preset combines AddressSanitizer and UndefinedBehaviorSanitizer. The [vendor exception](../cmake/metal-cpp.supp) only suppresses null checks for metal-cpp's Foundation NSObject header. Run ThreadSanitizer separately to exercise background saves, parallel record loading, failure handling and shutdown.

```sh
cmake -S . -B build/thread-check -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_CXX_FLAGS='-fsanitize=thread -fno-omit-frame-pointer'
cmake --build build/thread-check -j6 --target trial_tests worker_tests
TSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/thread-check --output-on-failure -R 'dynamics\.(worker|trial)'
```

## Visible window

Keep the session unlocked with the app in front. A hidden or locked display may drop every drawable. Run the last command after building the sanitize preset.

```sh
APP=./build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --smoke --size 1440x900 --csv build/smoke-final.csv
python3 tools/medir.py build/smoke-final.csv --screen --warmup 0 --controls
"$APP" --trial-smoke --size 1440x900 --csv build/trial-final.csv
python3 tools/medir.py build/trial-final.csv --screen --warmup 0 --review
"$APP" --session-smoke --size 1440x900
ASAN_OPTIONS=detect_stack_use_after_return=1 \
  UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1:suppressions="$PWD/cmake/metal-cpp.supp" \
  ./build/sanitize/Autodromo.app/Contents/MacOS/Autodromo --session-smoke --size 1440x900
```

These checks are separate from the headless Metal tests. They do not replace a physical controller, listening on speakers and headphones, real vehicle calibration, a road survey or long foreground sessions across the [target devices](../ROADMAP.md).

## Captures and preview

```sh
APP=./build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --lap 2 --follow --at 108.57 --size 1920x1080 --capture build/contrarreloj.png
"$APP" --lap 2 --follow --at 108.57 --camera cabin --no-hud --size 1920x1080 --capture build/cabina.png
"$APP" --light sunset --no-hud --size 1920x1080 --capture build/atardecer.png
"$APP" --lap 2 --follow --at 199.7 --completed --times --size 1920x1080 --capture build/tiempos.png
"$APP" --lap 2 --follow --at 199.7 --completed --review 14 --cursor 4.8 --telemetry --size 1920x1080 --capture build/dipper.png
cmake --build --preset release --target make_preview
./build/release/make_preview build/release/Autodromo.app/Contents/Resources build/Panorama.mp4 --panorama
```

`--at` advances seconds from the grid or selected lap. `--follow` varies that lap's line and braking, or varies lap two from the grid. `--ghost previous|best|hidden` chooses a reference. Automated runs never use personal records. The optional export writes a new 45-second 1080p H.264 file at 60 frames per second with 48 kHz AAC stereo. It renders offline and does not capture the desktop. See [social video tools](../tools/spot/README.md) for other cuts.

## Packaging

```sh
cmake --preset release
cmake --build --preset release
./tools/empaquetar.sh out/local
python3 tools/verificar_entrega.py out/local
```

Use an empty destination. The packager installs the bundle, checks arm64, verifies the ad hoc signature and checks the asset digests and notices. It produces `Autodromo-arm64.zip`, `Autodromo-fuentes.zip` and a local `SHA256SUMS` that also covers unpacked resources. The public download manifest covers downloadable archives only. The local app has no Developer ID notarization.

In a Git checkout the source packager reads the working contents of tracked files. Review and stage intended additions first. It includes community files and licenses. Build products and full measurement records stay out. An offline extraction can reconstruct the archive using a restricted source file list.

The verification script checks both ZIPs, installs into a temporary path with spaces, rebuilds with CMake, runs CTest and report tests, then checks four captures from each app. On the same reference machine add `--exact` to compare all eight images against the checked-in PNGs, generated assets, license files and the repacked source ZIP byte for byte. Signed executables and app ZIP metadata can differ between builds.

## Historical evidence

The [measurement archive](https://github.com/ipozow/autodromo/releases/tag/v0.2.0) includes `docs/mediciones/panorama/pruebas.log` from December 13, 2026 on macOS 26.6.2 and M1 Pro. That earlier 0.2 checkpoint passed 25 cases each in Release (28.21 s), Debug (87.49 s), Xcode Debug (92.04 s) and ASan/UBSan (44.32 s). The two ThreadSanitizer cases took 19.33 s. These are historical test durations. Check the Actions run and release notes for the exact public revision.
