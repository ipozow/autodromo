# Build, validation and distribution

Start with [the prerequisites](../README.md#build-and-run). Use a physical Apple silicon Mac with a graphical session for the complete suite.

## What runs where

[GitHub Actions](../.github/workflows/ci.yml) uses an arm64 macOS 26 hosted runner with a read-only token. It verifies offline terrain reconstruction, compiles native libraries and test targets, runs CTest excluding the GPU label, audits the measurement fixtures and checks the source ZIP. It also compiles the macOS app and unsigned iPhone build when the Metal Toolchain is available on the image. The workflow cannot establish physical GPU performance. No self-hosted runner or private credentials are needed.

Use `./tools/check_metal.sh out/local-check` on a trusted checkout to build the app, run all tests, create packages and repeat the build from the source ZIP. The final exact comparison requires the same GPU and toolchain as the reference images. For other environments follow the packaging instructions below without `--exact`.

The [iPhone checks](iphone.md#graphics-and-measurement) include a CPU test for tilt, touch and safe areas (`input.phone`) and an offscreen Mac GPU test for the mobile HUD, timing and replay (`metal4.phone`). Physical iPhone tests are separate.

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

After a release build, `ctest --preset release -LE gpu` selects CPU tests and `ctest --preset release -L gpu` selects the GPU tests. Use `python3 tests/test_mediciones.py -v` for report tests and `python3 tests/test_distribution.py -v` for the offline source archive and local documentation links.

| Test family | What it exercises |
| --- | --- |
| dynamics.drive, contact, suspension, maneuvers | Longitudinal and lateral slip, load sensitivity, steering response, spinning through 90°, power oversteer and recovery on all three cars |
| dynamics.fleet | Relative acceleration, braking, car-specific audio and six complete car/circuit combinations |
| dynamics.spa, world.spa_samples | Reconstruction, projected elevations, 19 turns, gate timing, version 1 database upgrade and independent Spa records for all three models |
| dynamics.race | Count-in, forward progress, per-vehicle contacts, AI overtakes, measured gaps, classification, pausing and recovery |
| dynamics.competition | Line curvature, braking envelopes, passing and defending decisions, slipstream and races against an independent controller on each circuit |
| world.rival_geometry | Shared vertices, reduced index counts, rigid-part and material constraints |
| metal4.race | Opponent reflections and removal, rear visibility, starting lights, LOD comparison, tyre marks, mixed field and result screens |
| dynamics.records | Multi-driver history, ghost position and times across restarts, slower and faster challengers, legacy import, rollback, isolation and recovery |
| input.garage | Profiles, naming, selection, history, input navigation and safe-area hit tests |
| metal4.garage | Car selection and rotation, desktop and mobile garage pages with API and shader validation |
| dynamics.panorama, trial | Track geometry, projection, grade, interpolated crossings, sectors, corner timing, seeking, record integrity and save failures |
| dynamics.keyboard, worker | Interleaved arrow and WASD presses, sub-tick steering taps, reversal, throttle modulation, stick range, scripted laps, automatic replays, pause and resume |
| audio.synthesis | Count-in cues, surrounding engines, surface response, stereo motion, Doppler and continuity across 137-sample blocks |
| world.assets, integrity, terrain | All three car meshes, maps, materials, ambient visibility, hashes, terrain support and canopy clearance |
| world.specular, irradiance | Independent numerical integration and analytic lighting distributions |
| world.cameras, driver | Camera placement, plan scale and driver articulation |
| metal4.device, render, validation | Device capabilities, Bahía Clara rendering, MetalFX when available, API and shader validation with the [MSL fallback](architecture.md) |
| metal4.fence | Spatial and temporal fence error over 60 frames against triple resolution on each axis |
| metal4.mount, ghost-validation | Ghost on and off, rear view, timing inset, 23 corner cameras, braking signs and validation |
| diagnostics.telemetry | Sector rounding, interval statistics, pacing, largest differences and CSV output |
| input.extended, session | Controller mapping, virtual input, garage transitions, persistent profile selection, focus loss, scale and session changes using real simulation and a private Metal target |

Run `build/release/competition_tests assets` to check the line and speed plan for each car, the aerodynamic wake, traffic decisions and three one-lap races against an independent controller.

Run `build/release/race_tests assets all` for the extended traffic matrix. It checks every combination of three circuits, three player cars, three difficulty levels and both field compositions with a stationary player. The test checks that the other five drivers finish without a recovery and that the fastest finisher's time decreases with each step in difficulty. It also runs five-lap mixed races with a scripted player.

For the 162 playable configurations, run `build/release/race_tests assets matrix`. Each run uses the real simulation with scripted player inputs, from the grid to the player’s finish. It also varies race length across 1, 3 and 5 laps. It checks lap progression, the running order, interval signs, overtakes, classification, time-trial isolation and the absence of automatic recoveries. The regular suite separately tests a player victory with the time-trial steering controller on Bahía Clara. See [race measurement commands](racing.md#repeatable-measurements).

### Steering and recovery

Run `build/release/maneuver_tests` after the Release build. The test accelerates from the outside of the Bahía Clara straight to 120 km/h. After 163 ticks of full throttle and right lock it compares two copies of the same vehicle. Both drivers lift. One centres the steering immediately. The other requests 85% opposite lock for 55 ticks before centring. The final readings are 144 ticks (0.6 s) after the lift.

| Car | Initial sideslip | Centred | Countersteered |
| --- | ---: | ---: | ---: |
| Cala R4 | 6.80° | 10.44° | 0.46° |
| Bruma S6 | 6.26° | 10.42° | −0.06° |
| Filo V8 | 6.07° | 6.12° | −0.95° |

Sideslip is the signed angle between vehicle heading and travel direction. All three comparisons stay on asphalt. A separate test uses the actual keyboard ramp from 100 km/h. A third checks that a car passing through 90° of yaw under the handbrake retains momentum and cannot shift straight into reverse. These are controlled comparisons of game behaviour. The values are specific to these manoeuvres and the 0.5.0 tuning.

### Mac keyboard recovery

Run `build/release/maneuver_tests` to reproduce this comparison. The Filo V8 enters from 3.6 m off centre on the Bahía Clara straight. Hold the accelerator and the key toward the opposite side for 168 steps (0.7 s). Release both and measure another 144 steps (0.6 s). Repeat in both directions. The reference uses the original steering ramp, an unmetered accelerator and a straight wheel request on release. Both runs use the same vehicle model. The test checks that all four wheels stay on asphalt, that steering travel is preserved and that peak lateral acceleration still exceeds 1.15 g.

| Entry speed | Peak sideslip, reference → new | Sideslip 0.6 s after release, reference → new |
| ---: | ---: | ---: |
| 65 km/h | 12.72° → 5.33° | 12.72° → 0.20° |
| 80 km/h | 7.59° → 5.06° | 7.11° → 0.32° |
| 100 km/h | 6.49° → 5.28° | 4.15° → 0.79° |
| 120 km/h | 4.66° → 4.29° | 1.14° → 0.44° |

In 0.5.2, all eight Filo V8 runs reached 99% of the return travel in 23 steps (95.8 ms) and exact centre in 24 steps (100 ms). The test checks that the rack moves monotonically to zero, both front wheels remain straight and the chassis still has yaw velocity when the rack centres. A short tap receives a minimum four-step impulse before the return starts. A new input can interrupt either phase.

The same executable checks 720 steering releases across the three cars. It combines five entry speeds (35, 65, 80, 100 and 120 km/h), two directions, eight hold durations (4 to 192 steps) and three pedal choices (coast, keep accelerating or brake). It checks every step for a quarter of a second after release. The rack must centre within 100 ms without crossing zero or turning again.

`input.extended` exercises a virtual GameController button on a separate queue, including duplicate releases and callbacks that outlive their session. `input.session` drives a Filo V8 through Metal submissions. The test withholds the AppKit release, schedules the independent release 20 ms into a 220 ms gap between submissions and checks for neutral steering on the next frame. It repeats with both arrows. These tests use synthetic events and leave the physical keyboard untouched.

A separate run starts each car at 100 km/h. An unmetered accelerator and a held direction bring it to 6° of sideslip. At that point the test releases the accelerator and compares a straight wheel request, releasing the key and pressing the opposite key for 55 steps. With the opposite key, the rack crossed centre in 10 steps on all three cars. This measures simulated steering travel after the command, excluding hardware and display latency.

Run `build/release/keyboard_tests assets --fleet` for 27 laps covering every car and circuit with three input schedules. The test uses a fixed 200 ms interval, then two irregular schedules with higher speed targets. Run `build/release/keyboard_tests assets --sweep` for 250 paired direct and assisted Bruma S6 laps on Mount Panorama. The 0.5.2 Release build completed all 27 fleet laps and all 250 assisted laps without a wall impact or the car centre leaving the road. These are deterministic control tests. The [simulation limits](architecture.md#039--tyre-grip-and-control-near-the-limit) still apply.

## Sanitizers and concurrency

The sanitize preset combines AddressSanitizer and UndefinedBehaviorSanitizer. The [vendor exception](../cmake/metal-cpp.supp) only suppresses null checks for metal-cpp's Foundation NSObject header. Run ThreadSanitizer separately to exercise background saves, parallel record loading, failure handling and shutdown.

```sh
cmake -S . -B build/thread-check -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_CXX_FLAGS='-fsanitize=thread -fno-omit-frame-pointer' \
  -DCMAKE_OBJCXX_FLAGS='-fsanitize=thread -fno-omit-frame-pointer'
cmake --build build/thread-check -j3 --target trial_tests worker_tests records_tests race_tests competition_tests gamepad_tests keyboard_tests
TSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/thread-check --output-on-failure -R 'dynamics\.(worker|trial|records|race|competition|keyboard)$|input\.extended$'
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
"$APP" --garage-smoke --size 1440x900
ASAN_OPTIONS=detect_stack_use_after_return=1 \
  UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1:suppressions="$PWD/cmake/metal-cpp.supp" \
  ./build/sanitize/Autodromo.app/Contents/MacOS/Autodromo --session-smoke --size 1440x900
```

The `--smoke` check sends both edges of a left tap within one display callback. Later it holds right, presses left and keeps both down. Before releasing the last key it moves focus away from the view. It requires a tap, right turn, reversal and centred wheel in presented frames. Add `--car filo --track spa` to repeat with the V8. The `--controls` report measures the interval from the start of callback 67 to the first presented frame with a centred rack. It includes display scheduling and skipped frames. Physical switch latency is outside that measurement.

The garage window check sends AppKit key and mouse events within its own window, creates a temporary local profile, selects another car, switches tracks and validates the original profile. The temporary database is separate from Application Support. These checks are separate from the headless Metal tests. They do not replace a physical controller, listening on speakers and headphones, real vehicle calibration, a road survey or long foreground sessions across the [target devices](../ROADMAP.md).

## Captures and preview

```sh
APP=./build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --lap 2 --follow --at 108.57 --size 1920x1080 --capture build/contrarreloj.png
"$APP" --lap 2 --follow --at 108.57 --camera cabin --no-hud --size 1920x1080 --capture build/cabina.png
"$APP" --light sunset --no-hud --size 1920x1080 --capture build/atardecer.png
"$APP" --car cala --track bahia --at 6 --camera quarter --size 1920x1080 --capture build/cala.png
mkdir -p build/studio
build/release/garage_gpu_tests build/release/generated build/studio
"$APP" --lap 2 --follow --at 199.7 --completed --times --size 1920x1080 --capture build/tiempos.png
"$APP" --lap 2 --follow --at 199.7 --completed --review 14 --cursor 4.8 --telemetry --size 1920x1080 --capture build/dipper.png
"$APP" --size 1920x1080 --benchmark 24480 --warmup 60 --follow --no-hints --mute --csv build/trial-05.csv
python3 tools/medir.py build/trial-05.csv --warmup 60 --frames 24480 --output 1920x1080 \
  --trial --all-turns --splits build/splits-05.csv
cmake --build --preset release --target make_preview
./build/release/make_preview build/release/Autodromo.app/Contents/Resources build/Panorama.mp4 --panorama
./build/release/make_preview build/release/Autodromo.app/Contents/Resources build/Spa.mp4 --spa-race
```

`--car cala|bruma|filo` sets the vehicle. Automated runs default to the Bruma S6. The garage GPU test creates a disposable profile and renders the three cars, two sets of menus and full history from a simulated five-lap session. `--at` advances seconds from the grid or selected lap. `--follow` varies that lap's line and braking, or varies lap two from the grid. `--ghost best|previous|hidden` chooses a reference. The default is `best`. Automated runs never use personal records. The optional exports write new 1080p H.264 files at 60 frames per second with 48 kHz AAC stereo. The Mount Panorama edit is 45 seconds long. The 30-second Spa edit operates the garage with a disposable profile, then follows the same Filo V8 through the start, La Source, Eau Rouge and classification of a one-lap mixed race. All race cuts come from one continuous simulation. A synthesized idle under the menu and a coasting engine fade under the results are part of the edit. The export renders offline and does not capture the desktop. The encoding rate is independent of live display performance. See [social video tools](../tools/spot/README.md) for other cuts.

## Packaging

```sh
cmake --preset release
cmake --build --preset release
./tools/empaquetar.sh out/local
python3 tools/verificar_entrega.py out/local
```

Use an empty destination. The packager installs the bundle, checks arm64, verifies the ad hoc signature and checks the asset digests and notices. It produces `Autodromo-arm64.zip`, `Autodromo-fuentes.zip` and a local `SHA256SUMS` that also covers unpacked resources. The public download manifest covers downloadable archives only. The local app has no Developer ID notarization.

In a Git checkout the source packager reads the working contents of tracked files. Review and stage intended additions first. It includes community files and licenses. Build products and full measurement records stay out. An offline extraction can reconstruct the archive using a restricted source file list.

The verification script checks both ZIPs, installs into a temporary path with spaces, rebuilds the app and both optional video exporters with CMake, runs CTest and report tests, checks the corner times used by the short edit and verifies six captures from each app. On the same reference machine add `--exact` to compare all twelve images against the checked-in PNGs, generated assets, license files and the repacked source ZIP byte for byte. Signed executables and app ZIP metadata can differ between builds.

## Historical evidence

The [measurement archive](https://github.com/ipozow/autodromo/releases/tag/v0.2.0) includes `docs/mediciones/panorama/pruebas.log` from December 13, 2026 on macOS 26.6.2 and M1 Pro. That earlier 0.2 checkpoint passed 25 cases each in Release (28.21 s), Debug (87.49 s), Xcode Debug (92.04 s) and ASan/UBSan (44.32 s). The two ThreadSanitizer cases took 19.33 s. These are historical test durations. Check the Actions run and release notes for the exact public revision.
