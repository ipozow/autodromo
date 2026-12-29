# Build, validation and distribution

Start with [the prerequisites](../README.md#build-and-run). Use a physical Apple silicon Mac with a graphical session for the complete suite.

## What runs where

[GitHub Actions](../.github/workflows/ci.yml) uses an arm64 macOS 26 hosted runner with a read-only token. It verifies offline terrain reconstruction, compiles native libraries and test targets, runs CTest excluding the GPU label, audits the measurement fixtures and checks the source ZIP. It also compiles the macOS app and unsigned iPhone build when the Metal Toolchain is available on the image. The workflow cannot establish physical GPU performance. No self-hosted runner or private credentials are needed.

Use `./tools/check_metal.sh out/local-check` on a trusted checkout to build the app, run all tests, create packages and repeat the build from the source ZIP. The final exact comparison requires the same GPU and toolchain as the reference images. For other environments follow the packaging instructions below without `--exact`.

The [iPhone checks](iphone.md#graphics-and-measurement) include a CPU test for tilt, touch and safe areas (`input.phone`) and an offscreen Mac GPU test for the mobile HUD, timing and replay (`metal4.phone`). Physical iPhone tests are separate.

## 0.7 checks

Use the `compat` preset on a Mac running macOS 15. Use `release` on macOS 26 for Metal 4. Test names prefixed `metal4.` are retained for both render backends. Check the device log for the actual API.

```sh
cmake --preset compat
cmake --build --preset compat
ctest --preset compat -LE gpu --output-on-failure
ctest --preset compat -L gpu --output-on-failure
build/compat/targets_tests assets --all
cmake --build --preset compat --target stint_sweep
build/compat/stint_sweep assets > build/stints.csv
python3 tools/fps.py --out build/budget --paced --adaptive
```

Use the six scenes in [the frame-budget check](../tools/fps.py). The short run starts one Spa session in the rain and a second at 95 s, when sunlight returns over a film of water. A longer test with `--frames 4500` covers 75 s in each scene. For presentation times repeat with `--display` instead of `--paced` on a 1920 × 1080 panel. The optional `--latency 1` or `--latency 2` controls the display request. Compare the actual rate, longest run of late frames, resolution changes, and the callback-to-presentation times. A forced queue preference does not change the 16.67 ms pass threshold.

The [season check](../tests/season_tests.cpp) opens a new temporary record book, takes three licence tests and completes both calendars using actual throttle, brake and steering inputs. It reopens the profile before each event, buys the Bruma and a power kit, changes the paint, signs contracts, verifies payments and checks that the next objective is the weekly event. The [workshop suite](../tests/workshop_tests.cpp) separately exercises old schemas, repeated writes, countback, purchases and season history.

The [stint sweep](../tools/Stints.cpp) drives six cars through three- and five-lap races. The full matrix covers 96 cases across four cars, three tracks and four weather schedules. `--quick` checks the twelve moving-front cases with the longer race. Run [league checks](league.md#operator-notes) with a temporary loopback host. The [telemetry guide](telemetry-reference.md) describes independent physical measurements and limitations. Use [performance.md](performance.md) to distinguish offscreen completion, GPU service and display timestamps.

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
| dynamics.drive, contact, suspension, maneuvers | Longitudinal and lateral slip, load sensitivity, steering response, spinning through 90°, power oversteer and recovery on all four cars |
| dynamics.fleet | Relative acceleration, braking, car-specific audio and laps with all four cars at Bahía Clara and Mount Panorama |
| dynamics.spa, world.spa_samples | Reconstruction, projected elevations, 19 turns, gate timing, version 1 database upgrade and independent Spa records for all four models |
| dynamics.race | Count-in, forward progress, per-vehicle contacts, AI overtakes, measured gaps, physical and official finishes, penalties, pauses and recovery |
| dynamics.competition | Line curvature, braking envelopes, passing and defending decisions, slipstream and races against an independent controller on each circuit |
| world.rival_geometry | Shared vertices, reduced index counts, rigid-part and material constraints |
| metal4.race | Opponent reflections and removal, rear visibility, starting lights, LOD comparison, tyre marks, mixed field and result screens |
| dynamics.records | Multi-driver history, ghost position and times across restarts, slower and faster challengers, legacy import, rollback, isolation and recovery |
| dynamics.career | Exactly-once payments, locked database, concurrent writes, driver isolation, history paging, promotion and rollback |
| dynamics.conditions, vehicle_features | Weather, puddles, interventions, power, energy balance, suspension damage, punctures and post-crash recovery |
| world.guidance | Display-only speed profiles, brake fade, low battery, punctures and restoring a healthy car |
| metal4.filter | Linear-light sRGB averaging, single-channel signs, odd rows, premultiplied coverage and the solid angle of all six cube faces |
| metal4.conditions | Light and rain, wipers, spray, guide, attached shadows, heat, dents, inspection, provisional results and saved payments |
| input.garage | Profiles, naming, selection, history, input navigation and safe-area hit tests |
| metal4.garage | Car selection and rotation, desktop and mobile garage pages with API and shader validation |
| app.garage_events, app.session_events | 48 steps with AppKit key and mouse events, handbook navigation, 21 gamepad actions, private Metal targets and disposable records |
| dynamics.panorama, trial | Track geometry, projection, grade, interpolated crossings, sectors, corner timing, seeking, record integrity and save failures |
| dynamics.keyboard, worker | Interleaved arrow and WASD presses, sub-tick steering taps, reversal, throttle modulation, stick range, scripted laps, automatic replays, pause and resume |
| audio.synthesis | Count-in cues, surrounding engines, surface response, stereo motion, Doppler and continuity across 137-sample blocks |
| world.assets, integrity, terrain, foliage | All four car meshes, maps, materials, ambient visibility, hashes, terrain support and canopy clearance |
| world.specular, irradiance | Independent numerical integration and analytic lighting distributions |
| world.cameras, driver | Camera placement, rear-window projection, folded mirror optics, tyre contact, plan scale and driver articulation |
| metal4.device, render, validation | Device capabilities, Bahía Clara rendering, MetalFX when available, API and shader validation with the [MSL fallback](architecture.md) |
| metal4.fence | Spatial and temporal fence error over 60 frames against triple resolution on each axis |
| metal4.mount, ghost-validation | Ghost on and off, rear view, timing inset, 23 corner cameras, braking signs and validation |
| diagnostics.telemetry | Sector rounding, interval statistics, pacing, largest differences and CSV output |
| input.extended, session | Controller mapping, virtual input, garage transitions, persistent profile selection, focus loss, scale and session changes using real simulation and a private Metal target |

Run `build/release/competition_tests assets` to check the line and speed plan for each car, the aerodynamic wake, traffic decisions and three one-lap races against an independent controller.

Run `build/release/race_tests assets all` for the extended traffic matrix. It checks every combination of three circuits, four player cars, three difficulty levels and both field compositions with a stationary player. The test checks that the other five drivers finish without a recovery and that the fastest finisher's time decreases with each step in difficulty. It also runs five-lap mixed races with a scripted player.

For the 216 dry configurations, run `build/release/race_tests assets matrix`. Each run uses the real simulation with scripted player inputs, from the grid to the player’s finish. It also varies race length across 1, 3 and 5 laps. It checks lap progression, the running order, interval signs, overtakes, classification, time-trial isolation and the absence of automatic recoveries. The regular suite separately tests a player victory with the time-trial steering controller on Bahía Clara. See [race measurement commands](racing.md#repeatable-measurements).

### Steering and recovery in 0.6

Use the [current recovery comparison](dynamics.md#recovery-regression) for countersteering tests and [the keyboard protocol](dynamics.md#digital-controls-and-the-test-driver) for the timed-lap driver. The [weather matrix](racing.md#reproduce-the-current-tests) runs all three circuits, four cars, three levels, two grid types and three weather settings for each race length. Run each command after the Release build.

```sh
build/release/vehicle_features_tests assets --matrix
build/release/conditions_tests assets matrix
build/release/conditions_tests assets 3
build/release/conditions_tests assets 5
build/release/keyboard_tests assets --fleet
build/release/keyboard_tests assets --sweep
```

The first command compares 288 time trials, including identical input with and without the projected guide. The next three commands cover 648 races. The final two commands run 36 fleet laps and 250 paired steering comparisons. The optional `--fleet-stress` diagnostic includes a known loss of control by the automated driver. See [additional stress case](dynamics.md#additional-stress-case).

### Race and time-trial telemetry

Use the [five-lap weekend](performance.md#measure-a-complete-race) for a session with a moving front, qualifying and a stop. The lap summary in `tools/medir.py --race` lists tyres, maximum water film, peak wheel wear and remaining fuel or battery. A local yellow or pit service is marked if the player experienced it during that lap.

Use the [two end-to-end commands](performance.md#full-race-and-personal-ghost) to collect a full classification and a ghost comparison. With `--race`, the analyzer verifies the complete grid, race and finish sequence. It takes position, crossing, penalties and official time from the final classification. It measures driving performance over the active racing frames, excluding time spent waiting for a decision after the line. A recovery or a track cut can leave the last lap quicker than the best eligible lap or leave the driver without any eligible lap.

Use `--svg` to plot every submission. The horizontal axis follows the original frame numbers. For a 0.6 recording, the heading identifies the circuit, car and weather. The signed body sideslip plot has a separate lane for each enabled mechanical aid. A colored segment indicates active intervention. Its tooltip gives the first and last submission. Short pulses occupy at least one drawing unit for visibility. Two overlapping interventions keep separate lanes. The visual guide has no actuator. For an Arco E recording the battery plot preserves negative power during regeneration and shows the change in charge over the measured range. The charts retain the game's Spanish labels.

### Head movement in the cockpit

Run `build/release/camera_tests assets --motion` for one timed lap including the approach to the line in all 36 configurations. At 60 Hz the test projects the steering wheel centre at 1920 × 1080 and compares it with a fixed eye in the same chassis pose. It isolates the added movement from driver input, chassis tilt and the camera's existing pitch correction. In the 0.6 run the extra displacement peaked at 9.85 pixels, with a maximum change of 0.78 pixels between samples. This checks the camera math without an active display.

### Trackside replay framing

Run `build/release/camera_tests assets --replays` to drive two laps in each of the 36 car, circuit and weather combinations. It projects the corners of a bounding box around the player at 41 instants per turn, including the start and end of the recording. The 512 × 256 inset should preserve a margin at all edges and keep the shorter dimension above 30 pixels. The check covers 24,600 camera poses with the current 50 turns. It checks framing only. The separate Metal test on Mount Panorama also counts visible red body pixels at three instants in every corner to detect obstructions and glare.

### Steering comparison in 0.5.0

The 0.5.0 build used `build/release/maneuver_tests`. The test accelerates from the outside of the Bahía Clara straight to 120 km/h. After 163 ticks of full throttle and right lock it compares two copies of the same vehicle. Both drivers lift. One centres the steering immediately. The other requests 85% opposite lock for 55 ticks before centring. The final readings are 144 ticks (0.6 s) after the lift.

| Car | Initial sideslip | Centred | Countersteered |
| --- | ---: | ---: | ---: |
| Cala R4 | 6.80° | 10.44° | 0.46° |
| Bruma S6 | 6.26° | 10.42° | −0.06° |
| Filo V8 | 6.07° | 6.12° | −0.95° |

Sideslip is the signed angle between vehicle heading and travel direction. All three comparisons stay on asphalt. A separate test uses the actual keyboard ramp from 100 km/h. A third checks that a car passing through 90° of yaw under the handbrake retains momentum and cannot shift straight into reverse. These are controlled comparisons of game behaviour. The values are specific to these manoeuvres and the 0.5.0 tuning.

### Mac keyboard recovery

The following measurements used `build/release/maneuver_tests` in 0.5.2. The Filo V8 enters from 3.6 m off centre on the Bahía Clara straight. Hold the accelerator and the key toward the opposite side for 168 steps (0.7 s). Release both and measure another 144 steps (0.6 s). Repeat in both directions. The reference uses the original steering ramp, an unmetered accelerator and a straight wheel request on release. Both runs use the same vehicle model. The test checks that all four wheels stay on asphalt, that steering travel is preserved and that peak lateral acceleration still exceeds 1.15 g.

| Entry speed | Peak sideslip, reference → new | Sideslip 0.6 s after release, reference → new |
| ---: | ---: | ---: |
| 65 km/h | 12.72° → 5.33° | 12.72° → 0.20° |
| 80 km/h | 7.59° → 5.06° | 7.11° → 0.32° |
| 100 km/h | 6.49° → 5.28° | 4.15° → 0.79° |
| 120 km/h | 4.66° → 4.29° | 1.14° → 0.44° |

In 0.5.2, all eight Filo V8 runs reached 99% of the return travel in 23 steps (95.8 ms) and exact centre in 24 steps (100 ms). The test checks that the rack moves monotonically to zero, both front wheels remain straight and the chassis still has yaw velocity when the rack centres. A short tap receives a minimum four-step impulse before the return starts. A new input can interrupt either phase.

The current executable checks 960 steering releases across four cars. It combines five entry speeds (35, 65, 80, 100 and 120 km/h), two directions, eight hold durations (4 to 192 steps) and three pedal choices (coast, keep accelerating or brake). It checks every step for a quarter of a second after release. The rack must centre within 100 ms without crossing zero or turning again.

`input.extended` exercises a virtual GameController button on a separate queue, including duplicate releases and callbacks that outlive their session. `input.session` drives a Filo V8 through Metal submissions. The test withholds the AppKit release, schedules the independent release 20 ms into a 220 ms gap between submissions and checks for neutral steering on the next frame. It repeats with both arrows. These tests use synthetic events and leave the physical keyboard untouched.

A separate run starts each car at 100 km/h. An unmetered accelerator and a held direction bring it to 6° of sideslip. At that point the test releases the accelerator and compares a straight wheel request, releasing the key and pressing the opposite key for 55 steps. With the opposite key in 0.5.2, the rack crossed centre in 10 steps on the three cars then available. This measures simulated steering travel after the command, excluding hardware and display latency.

Run `build/release/keyboard_tests assets --fleet` for 36 laps covering every car and circuit with three input schedules. The test uses a fixed 200 ms interval, then two irregular schedules with higher speed targets. Run `build/release/keyboard_tests assets --sweep` for 250 paired direct and assisted Bruma S6 laps on Mount Panorama. The 0.5.2 Release build completed all 27 fleet laps and all 250 assisted laps without a wall impact or the car centre leaving the road. These are deterministic control tests. The [simulation limits](architecture.md#039--tyre-grip-and-control-near-the-limit) still apply.

### Glass, water and lights

The mesh tests compare projected and modeled window edges and check the space occupied by a moving bead throughout its life. The conditions test renders a clean windshield and two successive strikes. In a fixed crop it requires more than 30 highlights from the first hit and fewer than 5% lost after the second. A separate 1600 × 900 inspection checks the Cala projector and Filo running light. At least 481 pixels must exceed 209 in every color channel and fewer than 70 may exceed 247. These checks catch clipping and disappearing detail in the reference views. They do not measure real headlamp output.

For a daylight lens test, `metal4.conditions` runs the mixed grid at Spa for 8.8 s, starting in the Arco E. It measures the width and brightness of the light bar at 1600 × 900 and 960 × 540. Bright samples have all three channels above 219, and clipped samples reach at least 253 in every channel. Both views must show contiguous coverage across most of the nose and fewer than 5% clipped bright samples. In the 0.6 development run this gave 1,443 and 680 bright pixels with no clipped samples. The test reads the display image, not calibrated lamp intensity.

### Filtering and motion

`metal4.filter` compares every level of three synthetic materials to a CPU area integral. The last line of the sign is bright to catch a dropped odd row. The reflection test varies each face independently, including subpixel alternating light, a bright boundary and sparse alpha. It checks radiance against the exact solid angle of every source texel. Run the additional motion comparison outside CTest with a Release build.

```sh
build/release/filter_gpu_tests build/release/generated --motion
build/release/filter_gpu_tests build/release/generated --steering
```

[FilterMotion.hpp](../tests/FilterMotion.hpp) takes 16 consecutive poses spaced four simulation ticks apart for three scenes on each circuit. It compares each 960 × 540 render with the average of the corresponding 4 × 4 display samples at 3840 × 2160. Daylight and 4× MSAA remain on. The HUD, bloom and motion blur are off. The output includes the mean absolute error and RMS error of the displayed luma codes. The temporal RMS describes changes in that error between consecutive frames. The last column is the fraction of adjacent samples whose error changes by more than 16 codes. Lower values suggest less aliasing. Moving occluders and geometry LOD changes also affect this measure. The fixed upper and lower crops can include traffic.

`metal4.mount` and `metal4.ghost-validation` also test each of the 30 distance boards from the chase camera and the driver's seat, at 35 and 48 m. All 216 projected samples must be in frame. The test checks contrast of both the white panel and the printed numerals.

The separate `--steering` sequence uses the Filo V8 in the afternoon at Spa. It takes 24 frames per scene, four simulation ticks apart. The first starts 10 s into a mixed race in a storm. Three dry runs start at 55, 64 and 109 s in a solo drive. The main crop spans the wheel and portions of both hands. The two smaller regions cover the upper rim and the usual grip positions. The driver can reach outside those fixed rectangles. The [comparison](performance.md#steering-wheel-and-glove-contact) uses the same 4K reference method.

### Water on the windscreen

`dynamics.conditions` checks motor timing at 99 positions in both weather presets, integrates constant and interrupted spray and tests a staggered pass at Spa. The Arco E enters the left side of the plume first. A stationary car and a car five metres above the source collect no spray. `metal4.conditions` holds the view at 12.6 seconds, toggles only the deposited water, then checks that restoring the history reproduces the same image. The same control from behind the car checks that tyre particles and the rear glass remain unchanged.

### Terrain occlusion

The normal GPU tests render twelve matched pairs per elevated circuit with identical steering, camera and weather. Set `AUTODROMO_TERRAIN_SWEEP=1` for 480 pairs per circuit. The extended run samples four cameras, three weather settings and five lateral positions. It reports exact frame matches and fails if any channel changes by more than two 8-bit steps. The reference skips only terrain occlusion. Frustum tests, object detail and shading remain enabled.

```sh
(cd build/release && AUTODROMO_TERRAIN_SWEEP=1 ./mountain_gpu_tests generated)
(cd build/release && AUTODROMO_TERRAIN_SWEEP=1 ./conditions_gpu_tests generated)
```

For a manual comparison, repeat an offscreen command with `--frustum-only` and a separate output file. Compare `triangles_all`, `triangles_main`, `visible_batches` and `mirror_batches` at matching simulation times. Omit the telemetry overlay when comparing pixels.

## Sanitizers and concurrency

The sanitize preset combines AddressSanitizer and UndefinedBehaviorSanitizer. The [vendor exception](../cmake/metal-cpp.supp) only suppresses null checks for metal-cpp's Foundation NSObject header. Run ThreadSanitizer separately to exercise background saves, parallel record loading, failure handling and shutdown.

```sh
cmake -S . -B build/thread-check -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_CXX_FLAGS='-fsanitize=thread -fno-omit-frame-pointer' \
  -DCMAKE_OBJCXX_FLAGS='-fsanitize=thread -fno-omit-frame-pointer'
cmake --build build/thread-check -j3 --target trial_tests worker_tests records_tests race_tests competition_tests gamepad_tests keyboard_tests career_tests audio_tests
TSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/thread-check --output-on-failure -R 'dynamics\.(worker|trial|records|race|competition|keyboard|career)$|input\.extended$|audio\.synthesis$'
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

CTest runs the garage and session sequences with `--no-present`. This requires a logged-in Mac session and a Metal device. A timer drives private render targets even while the display sleeps. Key and mouse events go directly to the AppKit view. The virtual gamepad uses its normal GameController callbacks. These checks do not exercise window focus, audio hardware, display timing or key delivery by the operating system. Omit the flag to test the window as above.

The garage window check sends AppKit key and mouse events within its own window. It creates a temporary local profile, switches cars and circuits, starts a mixed race at Spa with the Arco E in a storm and checks all four switches. It opens the inspection and awards pages, verifies both drivers' settings and stages changes for the next race. Resuming the current race must restore the original weather and aids. The temporary database is separate from Application Support. These checks are separate from the headless Metal tests. They do not replace a physical controller, listening on speakers and headphones, real vehicle calibration, a road survey or long foreground sessions across the [target devices](../ROADMAP.md).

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
./build/release/make_preview build/release/Autodromo.app/Contents/Resources build/Conditions.mp4 --conditions
./build/release/make_preview build/release/Autodromo.app/Contents/Resources build/Recovery.mp4 --recovery
./build/release/make_preview build/release/Autodromo.app/Contents/Resources build/Weekend.mp4 --weekend
./build/release/make_preview build/release/Autodromo.app/Contents/Resources build/Impact.mp4 --impact
```

The [weekend edit](../tools/Weekend.hpp) combines race, pit lane, wet conditions, garage and podium shots. Use `--weekend-stills` or `--impact-stills` with an output directory to inspect the cuts. The impact edit follows a severe lateral collision through free rotation and inspection.

The [recovery clip](../tools/Recovery.hpp) compares two Filo V8 runs on the wet Bahía Clara straight. Both start 65 m before the line and 4.5 m left of center. The left wheels cross the wet kerb as the driver steers right at 120 km/h. After 152 steps (633 ms) both drivers release the throttle and right arrow. The second presses left 100 ms later for 350 ms. All four assistance switches are off. The first cut is real time. The second shows one 240 Hz sample per video frame at 60 fps and holds the comparison at 600 ms. The line plot shows absolute chassis sideslip, computed from longitudinal and lateral velocity. The steering keys are the actual digital inputs. Each stereo channel carries the corresponding car with pitch preserved at the sampled RPM. The renderer supplies both views. The capture tool adds the explanatory graphics offline.

The tool checks that both paths coincide up to the first correction, both vehicles reached the wet kerb, and the correction keeps all wheels on asphalt from the lift through the following 1.5 s. At 600 ms the corrected car must be below 2° of sideslip and 0.24 rad/s of yaw rate. This is one deliberately selected example. See [the complete sweep](dynamics.md#recovery-regression) for other cases.

`--car cala|bruma|filo|arco` sets the vehicle. Automated runs default to the Bruma S6. The garage GPU test creates a disposable profile and renders the four cars, driver settings, awards and full history from a simulated five-lap session. `--at` advances seconds from the grid or selected lap. `--follow` varies that lap's line and braking, or varies lap two from the grid. `--ghost best|previous|hidden` chooses a reference. The default is `best`. Automated runs never use personal records. The optional exports write new 1080p H.264 files at 60 frames per second with 48 kHz AAC stereo. The Mount Panorama edit is 45 seconds long. The 30-second Spa edit operates the garage with a disposable profile, then follows the same Filo V8 through the start, La Source, Eau Rouge and classification of a one-lap mixed race. All race cuts come from one continuous simulation. A synthesized idle under the menu and a coasting engine fade under the results are part of the edit. The 30-second `--conditions` edit uses real simulation snapshots and the in-game synthesizer. It includes the Arco E, wet running, a guided approach to a turn and inspection after a collision. The exporter renders offline without capturing the desktop. The encoding rate is independent of live display performance. See [social video tools](../tools/spot/README.md) for other cuts.

## Packaging

```sh
cmake --preset release
cmake --build --preset release
./tools/empaquetar.sh out/local
python3 tools/verificar_entrega.py out/local
```

Use a fresh destination. To package an existing compatibility build run `AUTODROMO_PRESET=compat ./tools/empaquetar.sh out/local`. The packager installs the bundle, checks arm64, verifies the ad hoc signature and checks the asset digests and notices. It produces `Autodromo-arm64.zip`, `Autodromo-fuentes.zip`, the standalone `Autodromo-Liga.zip` and a local `SHA256SUMS` that also covers unpacked resources. The public download manifest covers downloadable archives only. The local app has no Developer ID notarization.

In a Git checkout the source packager reads the working contents of tracked files. Review and stage intended additions first. It includes community files and licenses. Build products and full measurement records stay out. An offline extraction can reconstruct the archive using a restricted source file list.

The verification script checks the three ZIPs, installs into a temporary path with spaces, rebuilds the app and both optional video exporters with CMake, runs CTest and report tests, checks the corner times used by the short edit and verifies eight captures from each app. On the same reference machine add `--exact` to compare all sixteen images with the checked-in PNGs. The rebuilt Metal tests then render six more references with the packaged assets. They cover the garage, circuit selection, race setup, weather and aids, rewards and impact inspection. The test driver's receipt times are fixed in local time for these screenshots. The verifier also compares generated assets, license files and the repacked source ZIP byte for byte. Signed executables and app ZIP metadata can differ between builds.

## Historical evidence

The [measurement archive](https://github.com/ipozow/autodromo/releases/tag/v0.2.0) includes `docs/mediciones/panorama/pruebas.log` from December 13, 2026 on macOS 26.6.2 and M1 Pro. That earlier 0.2 checkpoint passed 25 cases each in Release (28.21 s), Debug (87.49 s), Xcode Debug (92.04 s) and ASan/UBSan (44.32 s). The two ThreadSanitizer cases took 19.33 s. These are historical test durations. Check the Actions run and release notes for the exact public revision.
