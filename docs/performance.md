# Performance on Apple silicon

## 0.7.0 · Mac build 9

A fixed 240 Hz simulation is independent of display refresh. On a 100 Hz screen, selecting a fixed 60 Hz cadence can produce 50 Hz. The Mac asks for a whole-number subdivision at or above 60 Hz, capped by the screen. At 90 Hz or above the automatic preset requests two presentation intervals of latency. At lower rates it starts with one and can ask for two when a series of real GPU completions approaches the presentation deadline. The second interval allows rendering to overlap presentation. It also increases the time between a new input and its visible result. The requested value is not an end-to-end latency measurement.

### Measure the slow frames

Use an Apple silicon Mac, an unobstructed window and distinct output directories. The commands below use `compat`. For a Metal 4 build pass `--app build/release/Autodromo.app/Contents/MacOS/Autodromo`. Each scene has 120 warmup frames and 900 measured frames by default. A failed budget check returns 1 and preserves the CSV, text log and JSON breakdown.

```sh
python3 tools/fps.py --out build/visible --display --svg
python3 tools/fps.py --out build/paced-native --paced
python3 tools/fps.py --out build/paced-auto --paced --adaptive
python3 tools/fps.py --out build/endurance-auto --paced --adaptive --frames 4500
python3 tools/fps.py --out build/endurance-native --paced --frames 4500
python3 tools/medir.py build/endurance-auto/front.csv --warmup 120 --match build/endurance-native/front.csv
python3 tools/medir.py build/endurance-auto/front.csv --warmup 120 --svg build/front.svg
```

The [Mac launcher](../tools/Medir-FPS.command) runs the first command against an installed app. With Python 3.9 or newer, double-click it next to `Autodromo.app` or use `tools/Medir-FPS.command /Applications/Autodromo.app` in the source tree. Each run creates a new `FPS-` directory under `build` in the source tree or next to the launcher in a standalone copy. The text summary and SVG files use only intervals between confirmed images inside the measured range. Inspect local file paths in `report.json` before sharing it.

- **Display** uses confirmed drawable presentation times for FPS, interval percentiles and the slowest span of 60 intervals. A dropped drawable fails the run. Keep the display awake and the window in the foreground.
- **Paced** schedules one offscreen frame every 16.67 ms. The deadline is measured from the intended release time to Metal GPU completion. The budget includes the wake delay, simulation, encoding and queue wait. CPU and GPU work can overlap. A long frame is counted even if a deeper display queue could hide it. No display FPS is inferred from this mode.
- **Serial** waits for GPU completion before the next submission. Use it to identify work in the renderer. Hardware clock rates and dispatch delays can differ from the paced test.
- **In game** press **T**. Orange marks identify intervals over budget. The count and peak are for the same rolling window as p95 and p99. The internal size is shown separately from the presentation size. Use **0** to return to adaptive scale and **3** to lock native resolution.

The SVG's first plot uses confirmed presentation intervals for a window and scheduled release to GPU completion for a paced offscreen run. Hover over an orange dot on a paced trace to see the original frame number and its completion time. The second plot separates GPU and CPU encoding costs. The text report shows the worst submission and longest consecutive streak over budget. In the CSV, `wake_ms` measures host wake delay, `queued_ms` compares GPU start with command submission and `ready_ms` measures GPU completion from the scheduled release. The CPU commit call may overlap work on the GPU. Do not add these timings together.

Under load an adaptive wet race uses an 896 × 144 angular cloud grid if scale is at most 82% and the internal target is no larger than 1600 × 900. The 1344 × 208 grid returns on a dry surface and in fixed, TV or full-grid views. Both integrate the same number of steps along each ray. The resolution of the solar disc, shadow fields and three mirrors remains independent. The [weather test](../tests/conditions_gpu_tests.cpp) switches the grid at a fixed time and checks restored reflections in all three frame slots.

The six scenes cover the night grid in a Bahía storm, dry sunset at Mount Panorama, the Spa cockpit in a night storm, a moving front and its clearing phase at Spa, and a pit visit at Bahía. The controller keeps measurement windows for each render size separate. It samples groups of 24 completed frames, considers submission time as well as GPU work during a desktop race and waits for a sustained recovery before raising detail. A traffic or mirror spike can cost almost as much at half resolution as it costs at 82% scale.

### Measure a complete race

The following run includes qualifying, the start, five laps, the stop and the official result. It takes about 7 minutes and 18 seconds on the 60 Hz clock. The first analysis uses all submissions after warmup. The second requires a complete race, excludes qualifying and countdown from the rendering sample and prints resources by lap. It shows peak water film, maximum wear across all tyres on that lap, compounds used and the fuel or battery level at the last sampled point of each lap. The speed and energy figures describe this scripted drive.

```sh
build/compat/Autodromo.app/Contents/MacOS/Autodromo \
    --benchmark 26130 --warmup 120 --paced --adaptive --size 1920x1080 \
    --mute --no-hints --race --track bahia --camera cabin --guide --abs \
    --light cycle --weather dry --dynamic --weekend --laps 5 --difficulty 2 \
    --car cala --csv build/cala.csv
python3 tools/medir.py build/cala.csv --warmup 120
python3 tools/medir.py build/cala.csv --warmup 120 --race --svg build/five-laps.svg
```

### Mac mini M4 · paced test

This sample used macOS 15.8.3, the arm64 compatibility build, Metal 3 and adaptive rendering at 1920 × 1080. Each run discarded 120 warmup frames, then checked 4,500 deadlines. Of 27,000 frames, 537 finished after 16.67 ms. The run failed the strict 60 Hz readiness check. The display was locked during these tests. The numbers cover offscreen GPU completion only.

| Scene | Most frequent internal size | Mean GPU ms | p95 ready ms | p99 ready ms | Worst ms | Late | Longest streak |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `bahia` | 1286×724 | 9.89 | 15.57 | 17.14 | 25.55 | 106 | 2 |
| `panorama` | 1920×1080 | 7.56 | 13.38 | 15.78 | 21.31 | 7 | 1 |
| `spa` | 1286×724 | 9.80 | 15.38 | 16.88 | 20.41 | 60 | 1 |
| `front` | 960×540 | 10.12 | 16.24 | 17.79 | 19.79 | 171 | 3 |
| `boxes` | 1920×1080 | 6.96 | 12.63 | 14.08 | 17.01 | 1 | 1 |
| `clearing` | 960×540 | 10.05 | 15.95 | 18.18 | 20.33 | 192 | 2 |

An earlier development build in a 100 Hz window at 1920 × 1080 used the same mixed Spa grid and weather as `front`. With one, two and one requested latency intervals in that order, 893, 900 and 894 of 900 submissions were confirmed. The respective average presentation rates were 98.12, 99.99 and 97.80 FPS. There were 15, zero and 20 intervals over 16.67 ms. These short tests informed the latency preference. They predate the final scene and cannot establish a minimum for the shipped build.

### Native comparison on the same Mac

With both render and output size fixed at 1920 × 1080, 1,730 of 27,000 frames missed the same deadline. These are separate runs. A change in GPU work does not predict every queue delay or operating system interruption.

| Scene | Mean GPU ms | p95 ready ms | p99 ready ms | Worst ms | Late | Longest streak |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `bahia` | 12.64 | 17.59 | 20.03 | 21.82 | 433 | 3 |
| `panorama` | 8.12 | 14.15 | 15.47 | 39.04 | 11 | 3 |
| `spa` | 11.87 | 16.91 | 19.71 | 78.67 | 296 | 17 |
| `front` | 12.34 | 18.42 | 20.16 | 23.27 | 577 | 3 |
| `boxes` | 8.26 | 15.47 | 16.37 | 17.58 | 22 | 1 |
| `clearing` | 12.51 | 17.20 | 20.42 | 27.82 | 391 | 3 |

The shorter tests on this build finished 5,400 of 5,400 native frames and 5,398 of 5,400 adaptive frames within the deadline. In the five-lap adaptive run, the Cala R4 started and finished sixth with one service on lap three. It finished in 363.414 seconds. Including qualifying and the countdown, 189 of 26,130 post-warmup images took more than 16.67 ms. The worst took 54.39 ms. A short drive and the average cadence both hide some of the delays seen over a full race.

## 0.6.0 · Mac build 8

These tests used a 16-inch M1 Pro MacBook Pro with 16 GB of unified memory, macOS 26.6.2, Xcode 27.3 and a native arm64 Release build. Run the same scene with the display awake, the app in the foreground and no other GPU tests in progress.

```sh
app=build/release/Autodromo.app/Contents/MacOS/Autodromo
"$app" --window-benchmark 1800 --warmup 60 --panel --mute --no-hints \\
    --track spa --car arco --camera cabin --guide --abs --weather storm \\
    --race --mixed-grid --at 7 --csv build/storm-panel.csv
python3 tools/medir.py build/storm-panel.csv --screen --warmup 60 \\
    --frames 1800 --output 3456x2234 --svg build/storm-panel.svg
```

The installed build confirmed 1,799 of 1,800 submissions after warmup, with one discarded and none pending. The panel averaged **59.90 FPS** at native 3456 × 2234 with 4× MSAA, bloom and motion blur. The 95th percentile display interval was **25.00 ms**. Of the 136 intervals over 20 ms, 134 lasted 25 ms and two lasted 33.33 ms. There were also 132 short intervals of 8.33 ms. The game reported nominal thermal pressure and no discarded simulation time. This short sample still shows uneven frame pacing. The test did not control power source or other applications.

| Installed build, ms | Mean | p50 | p95 | p99 | Peak |
| --- | ---: | ---: | ---: | ---: | ---: |
| Panel interval | 16.694 | 16.667 | 25.000 | 25.000 | 33.333 |
| CPU encoding | 0.838 | 0.445 | 2.535 | 3.923 | 8.354 |
| Physics per submission | 0.369 | 0.135 | 2.088 | 4.157 | 6.628 |
| GPU duration | 13.492 | 13.179 | 15.494 | 15.744 | 17.717 |
| Callback to panel | 33.867 | 33.269 | 41.548 | 41.601 | 49.885 |

Callback to panel excludes device transport, input sampling and physical pixel response. Peak process footprint was 1,447 MiB. Metal allocation peaked at 765.5 MiB and overlaps the process footprint in unified memory. Peak counts were 93 draw calls, 1,127,160 triangles for the main view and 2,474,869 across all passes.

### Render scale in four scenes

Each scene ran with native resolution (**3**), the built-in spatial filter at 80% per axis (**4**) and MetalFX spatial at 80% (**2**). The second pass reversed the order of the three settings. The output and HUD stayed at 3456 × 2234. The scaled scenes used 2765 × 1787 internally. Both passes used the same installed app. Thermal pressure remained nominal. Each row gives the median offscreen submission interval in ms, pooling 299 intervals from each pass.

| Scene | Native | MSL 80% | MetalFX 80% |
| --- | ---: | ---: | ---: |
| Spa, Filo V8, dry, cockpit | 13.050 | 10.077 | 11.568 |
| Spa, Filo V8, storm race, chase | 13.799 | 10.812 | 12.477 |
| Spa, Arco E, storm race, cockpit | 15.900 | 12.655 | 14.030 |
| Mount Panorama, Bruma S6, dry, chase | 6.997 | 5.511 | 6.873 |

Use `--size 3456x2234 --benchmark 300 --warmup 60 --profile-gpu --mute --no-hints` with a separate `--csv` file for each combination. The four scene argument sets in table order are below. Append `--scale 0.8 --no-fx` for the built-in filter or `--scale 0.8` for MetalFX. Check the `metal4fx` column for fallback on other devices.

```text
--track spa --camera cabin --car filo --at 55
--track spa --weather storm --race --mixed-grid --car filo --at 7.2
--track spa --weather storm --race --mixed-grid --car arco --at 7 --camera cabin --guide --abs
--car bruma --track panorama --at 45
```

Each run matched the first native run for that scene over all 360 rows, including warmup. Use `tools/medir.py` with `--warmup 60 --frames 300 --match` and the reference CSV. It compares 90 simulation fields in solo runs and 99 in a race. For the table discard the first interval after warmup in each file. The built-in filter reduced the median by 18.1–23.3% in the eight separate comparisons. Lower internal resolution trades away some detail. Native remains the default. GPU submissions can overlap and profiling can alter their timing. Only the panel run measures displayed FPS.

### Full race and personal ghost

```sh
app=build/release/Autodromo.app/Contents/MacOS/Autodromo
"$app" --size 3456x2234 --scale 0.8 --no-fx --track spa --car arco --weather storm \
    --race --mixed-grid --difficulty 2 --laps 1 --camera cabin --guide --traction \
    --stability --abs --no-hints --mute --warmup 60 --benchmark 14400 --csv build/spa-race.csv
python3 tools/medir.py build/spa-race.csv --warmup 60 --frames 14400 --output 3456x2234 \
    --race --svg build/spa-race.svg
"$app" --size 1920x1080 --benchmark 24480 --warmup 60 --follow --no-hints --mute --csv build/trial.csv
python3 tools/medir.py build/trial.csv --warmup 60 --frames 24480 --output 1920x1080 \
    --all-turns --splits build/splits.csv --svg build/trial.svg
```

The scripted Arco E finished third of six at Spa in 208.990 s without penalties, contact damage or a reset. The battery went from 100% to 90.84%. Pack power ranged from −110.1 to +361.4 kW. Of 12,540 racing submissions, 6,516 sampled traction intervention and 231 sampled ABS intervention. Stability control remained idle. These are samples of controller state. A single intervention can span many submissions.

The Bruma S6 completed Mount Panorama in 3:17.997 and 3:18.998, retaining lap one as its fastest reference. The rounded sector differences were +907, +58 and +36 ms. All 23 automatic corner comparisons submitted the reference car. These two offscreen tests keep records in memory and never award credits. The [storage tests](career.md#verification) cover persistence separately.

## 0.6 · Full cloud cover and texture stability

An earlier run of the panel command above used the suspension and spray changes before the final audio mix and CPU changes. All 1,800 submissions after warmup confirmed presentation. The panel averaged 60.00 FPS. Mean CPU encoding took 0.718 ms, physics 0.189 ms and GPU execution 13.520 ms. Peak process footprint reached 1,373 MiB. There were 120 display intervals of 25 ms and 120 of 8.33 ms. The 95th percentile was 25 ms. The average callback-to-display delay was 33.75 ms. A short run cannot establish sustained 60 FPS.

### Removing residual sunlight

At full cloud cover, disabling both the residual solar energy and dynamic shadow work reduced the number of submitted triangles. The following offscreen runs kept 3456 × 2234, 4× MSAA, GPU stage counters and nominal thermal state. All four scenes ran in each pass. The order was baseline, revised, revised, baseline. These were consecutive development builds before the mip filter change. Each row pools the two sets of 299 intervals per version after 30 warmup frames and the first measured submission. The numbers are medians. The dry and moderate rain scenes serve as controls for normal timing variation.

| Scene | Frame interval (ms) | Main pass (ms) | Triangles across all passes |
| --- | ---: | ---: | ---: |
| Spa, Arco E, storm grid, cockpit | 17.727 → 15.477 | 12.161 → 10.327 | 2,592,065 → 2,236,593 |
| Spa, Filo V8, storm grid, chase | 13.699 → 11.610 | 11.373 → 9.737 | 1,522,399 → 1,146,551 |
| Spa, Filo V8, dry, cockpit | 12.598 → 12.193 | 8.159 → 8.143 | 1,679,230 → 1,679,230 |
| Mount Panorama, Bruma S6, rain grid, quarter | 12.367 → 11.950 | 10.034 → 9.723 | 1,600,361 → 1,600,361 |

All 330 submissions matched in the 90 solo or 99 race simulation fields checked by `tools/medir.py --match`. To sample the current build, use `--benchmark 300 --warmup 30 --profile-gpu --size 3456x2234 --no-hud --mute` and a distinct `--csv` path. Use the panel scene above for the first row, a Filo V8 at 7.2 seconds without aids for the second, a solo Filo in the dry at 55 seconds for the third, and a mixed race at 7 seconds for the fourth. Offscreen throughput excludes display scheduling.

### Texture stability

The [motion comparison](testing.md#filtering-and-motion) used 144 poses, each with its own 4K reference. Several tests of geometry, shadows, moving cars and wet reflections contribute to this comparison. Each version was compared against its own higher-resolution image. Temporal RMS fell in all nine sequences. The rows are arithmetic means of the nine per-sequence measurements.

| Whole frame at 960 × 540 | Previous mip generation | Area and solid-angle filters |
| --- | ---: | ---: |
| Mean absolute luma error, codes | 2.480 | 2.130 |
| RMS luma error, codes | 7.569 | 6.929 |
| RMS change in error, codes | 6.406 | 5.393 |
| Change over 16 codes | 2.65% | 2.03% |

The test uses output codes in [0,255]. The separate `metal4.filter` test checks the filter directly before tone mapping, including a 256 × 256 × 6 HDR cube with known radiance. See the [filtering decision](architecture.md#060--filter-radiance-and-material-coverage-explicitly).

### Steering wheel and shadow detail

A development comparison used the 0.6 renderer before the final suspension and exhaust changes. With the car held still in Spa, an offline harness rendered 20 steering angles per scene and averaged the results from 3840 × 2160 down to 960 × 540. The wheel advanced 0.89° per sample in daylight, 2.33° with afternoon sun across the spokes and 4.9° in a storm. We compared the luma error of the native image in pixels affected by the material change. The directional twill reduced mean absolute error from 1.101 to 1.082, 1.497 to 1.452 and 1.412 to 1.396 display codes. RMS changes in error went up by 0.006 to 0.033 codes. The earlier unfiltered weave had raised that temporal error by up to 0.47 codes.

The [camera test](../tests/camera_tests.cpp) sweeps the body heading and solar elevation at intervals of 89 m. The new sun map uses about 52% of the previous world area per texel, averaged over 2,720 projections. Both maps use a 1024 × 1024 depth attachment. The track map and the showroom lighting have separate projections.

A second comparison used moving cabin shots at Spa. For each row, render 36 successive 1600 × 900 frames with 4× MSAA, starting at the specified simulation time. Step four physics ticks per frame. Disable HUD, motion blur and bloom. Read the 800 × 400 rectangle at (400, 500). For the reference run only, set the car map to 4096 × 4096, use a fixed 2.70 m half-width on both axes, a uniform three-tap filter and one quarter of the original normal and depth offsets. The baseline used the same fixed bounds at 1024, with the original offsets. The fitted map uses the [current filter](../shaders/Race.metal). The reference tests spatial resolution and cannot establish ground truth for shadow softness.

The following counts measure changes of more than 16 codes in the error relative to the reference between consecutive frames. Luma uses (54 R + 183 G + 19 B + 128) divided by 256 with integer truncation.

| Model | Light | Start | Fixed | Fitted |
| --- | --- | ---: | ---: | ---: |
| Filo V8 | Day | 35.00 s | 16 | 6 |
| Filo V8 | Afternoon | 28.10 s | 6,937 | 7,129 |
| Cala R4 | Afternoon | 64.94 s | 1,820 | 1,698 |
| Bruma S6 | Sunset | 50.50 s | 14,084 | 8,862 |

Over all 144 frames, spatial RMS error fell from 4.054 to 2.882 codes. Temporal RMS error fell from 0.960 to 0.893 codes. The afternoon shot of the Filo remains a case where the sharper shadows move less smoothly.

The CPU now supplies both half-extents and the two bias terms for each car projection. A four-run comparison alternated per-frame and per-fragment evaluation in the order frame, fragment, fragment, frame. The offscreen runs used `--no-hud --mute --size 3456x2234 --benchmark 240 --warmup 30 --profile-gpu`. Discarding the first sample after warmup, median main-pass time over 478 submissions per scene fell by 0.024 to 0.091 ms. These small differences describe this sample only.

### Tyre spray on the windscreen

A second controlled experiment used the new suspension. Both versions evaluated the same tyre trails and wiper timing. For the baseline shader, `collectedWater` returned only the rain film and `paneFragment` omitted the extra fine beads. We ran baseline, enabled, enabled, baseline. Each run used Spa with `--camera cabin --no-hud --mute --size 3456x2234 --benchmark 210 --warmup 30 --profile-gpu`. The two races also used `--race --mixed-grid --weather storm`. The solo runs had no rivals. Medians pool 420 submissions per column.

| Scene and start time | Submission interval in ms | Main pass in ms |
| --- | ---: | ---: |
| Arco E, storm, 9.4 s | 15.792 → 15.816 | 10.882 → 10.663 |
| Filo V8, storm, 29.4 s | 13.650 → 13.859 | 10.210 → 10.381 |
| Bruma S6, rain, 44 s | 13.788 → 13.909 | 9.769 → 9.768 |
| Filo V8, dry, 55 s | 12.779 → 12.927 | 8.238 → 8.296 |

All eight pairs matched the 240 rows including warmup in the 90 or 99 fields compared by `tools/medir.py --match`. Even the dry control varied by 0.148 ms in median interval. The data cannot isolate a sub-millisecond cost from normal run-to-run variation.

### Steering wheel and glove contact

The [steering test](testing.md#filtering-and-motion) compared two versions of the Filo V8 mesh in the same executable. In the earlier mesh, small fabric details shared a 2 mm ray offset with the exterior panels, and the rim used straight cylinders for its lacing. The revised mesh uses a 0.12 mm offset on textile details, rolled edges in the wrap and cords that pass into the leather. The Filo gained 4,024 interior triangles and kept 144,230 exterior triangles.

Each 960 × 540 frame has its own 3840 × 2160 reference. We averaged the 16 display luma samples under each output pixel. Spatial error measures the difference from that average. Temporal error measures the change in that difference between adjacent frames. These root mean square values use 8-bit display codes across 96 frames and 92 pairs. Each arrow goes from the earlier mesh to the revised one.

| Fixed region | Spatial error | Temporal error | Temporal differences above 16 codes |
| --- | ---: | ---: | ---: |
| Wheel and hands | 10.550 → 10.463 | 4.737 → 4.382 | 1.281% → 1.165% |
| Upper rim | 16.655 → 16.608 | 6.507 → 6.201 | 2.236% → 2.154% |
| Grip positions | 6.307 → 6.033 | 4.949 → 4.492 | 1.678% → 1.502% |

The wheel region improved in temporal error in each of the four sequences. These measurements address sampling stability. The mesh checks independently test how the cords and pads fit their supporting surfaces.

### Local lights and tyre trails on the CPU

We compared the full scene scan with the [local range cache](architecture.md#066--keep-local-light-draws-in-order) in isolation. The path advances 0.6983 m per sample with a lateral offset of `4.6 sin(0.31 s)` metres, where `s` is distance along the road in metres. The probe is 1.09 m above the road and the shadow query is 16 m ahead. Both versions tested the original LOD and sphere bounds. The counts and order hashes of the selected ranges agreed for 21,510 positions across three circuits. The following median times use four sweeps per implementation in the order ABBA BAAB.

| Circuit | Positions | Ranges examined | Full scan, µs per position | Cached, µs per position |
| --- | ---: | ---: | ---: | ---: |
| Mount Panorama | 8,898 | 4.9% | 4.57 | 0.28 |
| Bahía Clara | 2,581 | 24.0% | 1.64 | 0.44 |
| Spa-Francorchamps | 10,031 | 4.6% | 4.21 | 0.23 |

For a separate test the Arco E started at 7.1 s into a mixed Sport race at Spa in a storm. We sampled the six cars' trails 350 times, 23 physics ticks apart. The revised phase calculation matched the old remainder for 332,028 inputs and the adjacent floats at 64,001 half-period boundaries. Encoding the final 948 segments 6,400 times per run took 11.60–11.86 µs per iteration before the change and 3.55–3.63 µs afterwards over four runs each. The [mesh](../tests/mesh_tests.cpp) and [replay](../tests/trial_tests.cpp) tests cover range selection and phase boundaries. All twelve car and circuit captures matched byte for byte. These timings isolate small CPU jobs and cannot establish a change in display FPS.

## 0.6 · Terrain visibility and mirrors

This comparison predates the final head motion, rear glazing and tyre deformation in 0.6. It used a 16-inch M1 Pro MacBook Pro, 16 GB of unified memory, macOS 26.6.2, Xcode 27.3 and Apple Clang 21.0.0. The arm64 Release build ran offscreen at 3456 × 2234 with 4× MSAA, GPU stage counters and nominal thermal state. The internal and output sizes matched. The display was asleep.

Each pass ran all three scenes. The order was frustum only, terrain enabled, terrain enabled, frustum only. Each run discarded 60 warmup frames. The table averages the two run medians for each time column. It uses the mean number of triangles submitted to all passes. Each pair reads from the frustum baseline to the terrain test.

| Scene | Frame interval (ms) | GPU duration (ms) | Mirror pass (ms) | Triangles submitted |
| --- | ---: | ---: | ---: | ---: |
| Arco E, Spa grid, storm, cockpit | 16.649 → 16.344 | 28.198 → 27.813 | 3.458 → 3.257 | 2,810,422 → 2,577,098 |
| Filo V8, Spa, dry, cockpit | 11.932 → 11.786 | 20.221 → 20.036 | 2.302 → 2.244 | 1,759,724 → 1,685,946 |
| Bruma S6, Mount Panorama, dry, chase | 6.780 → 6.727 | 12.531 → 12.461 | Inactive | 944,014 → 917,448 |

Frame intervals use the 359 intervals between 360 measured submissions. Discard the first row after warmup for all columns. GPU work can overlap across submissions. These short samples measure the renderer and do not establish sustained display FPS. The benefit depends on the sightline and is small on open stretches. In the storm scene CPU encoding went from 0.295 to 0.339 ms and physics from 0.042 to 0.044 ms. CPU encoding varied from 0.276 to 0.347 ms across the four run medians.

```sh
app=build/release/Autodromo.app/Contents/MacOS/Autodromo
mkdir -p build/visibility
for pass in base1 live1 live2 base2; do
    for scene in grid straight climb; do
        case "$scene" in
            grid) set -- --track spa --weather storm --race --mixed-grid --car arco --at 7 --camera cabin --guide --abs ;;
            straight) set -- --track spa --camera cabin --car filo --at 55 ;;
            climb) set -- --car bruma --track panorama --at 45 ;;
        esac
        case "$pass" in base*) set -- "$@" --frustum-only ;; esac
        "$app" "$@" --mute --no-hints --size 3456x2234 --benchmark 360 --warmup 60 \
            --profile-gpu --csv "build/visibility/$scene-$pass.csv"
    done
done
```

The [extended image comparison](testing.md#terrain-occlusion) found 957 exact frame matches in 960 pairs at 960 × 540. No channel differed by more than two levels on an eight-bit scale. The test exercised all three weather settings and sampled every 12.9 m at Mount Panorama and 14.6 m at Spa. It found a reduction in triangle count at 416 and 449 of the respective 480 poses.

## Mount Panorama archive · 0.2

See the [race guide](racing.md) for the 0.5 race pace comparison and the earlier 0.4 GPU measurements at Spa-Francorchamps.

**Sustained 60 FPS at 3456 × 2234 remains an open target.** One earlier 0.2 build averaged 57.70 displayed FPS on a 16-inch MacBook Pro with an M1 Pro and 16 GPU cores. Later measurements ran offscreen. Treat these series separately from one another and from the [0.1 archive](benchmarks-0.1.md).

These records come from arm64 Release builds on macOS 26.6.2 with Xcode 27.2 and Apple Clang. The test driver uses the normal controls. Benchmarks never read or update personal bests. The [roadmap](../ROADMAP.md) lists unverified targets for other devices.

## Data and method

Download `Autodromo-measurements-0.2.zip` and `SHA256SUMS` from the [technology preview](https://github.com/ipozow/autodromo/releases/tag/v0.2.0). From a checkout with an empty `docs/mediciones` location, point the first command at the folder containing both downloads. Extract only the data directory. The archive includes its own separate file manifest.

```sh
(cd ~/Downloads && grep '  Autodromo-measurements-0.2.zip$' SHA256SUMS | shasum -a 256 --check)
unzip -n ~/Downloads/Autodromo-measurements-0.2.zip 'docs/mediciones/*'
DATA=docs/mediciones/panorama
python3 tools/medir.py "$DATA/paquete-salida.csv.gz" --warmup 60 --frames 24480 --all-turns
python3 tools/medir.py "$DATA/panel-auto.csv.gz" --warmup 90 --frames 12030 --screen --trial --lap
```

The files preserve raw Spanish console output, chart labels and CSV field names. The original 0.1 runs sit one level above `panorama`. [Seven small inputs](../tests/fixtures/panorama) keep report tests offline. Recreate them with `python3 tools/measurement_fixtures.py docs/mediciones/panorama build/fixtures`. The three short traces keep the header and first 64 rows. The grid run keeps the first appearance of each lap, sector and corner combination through the lap-three crossing. The complete scale and comparison tables are needed to detect missing cases.

- A submission is one recorded unit of work. Display cadence uses positive presentation timestamps, excluding missing confirmations. CPU preparation, slot wait and physics are separate. Callback-to-presentation excludes controller sampling and physical pixel response.
- Metal 4 timestamps report GPU durations. Multiple submissions can overlap. Stage probes enabled by `--profile-gpu` may change that overlap. Measure the ordinary path separately.
- Count all submitted geometry separately from the main view. Depth, clipping and coverage decide which submitted triangles affect pixels. Process footprint and Metal allocation overlap in unified memory. Do not add them.
- Log power source, thermal pressure, window visibility and competing workloads. `--match` checks 54 simulation and trial fields including warmup. Matching them does not imply equal scheduling or frame times.

## Earlier foreground lap

The `panel-auto` series used native output, chase view, daylight, 4× MSAA, blur, bloom and automatic corner replays. It preceded changes to indirect lighting, paint, fences, digital steering and the HUD. The displayed run switched to two preferred intervals at submission 126. Thermal pressure was nominal.

| Time in ms | Mean | Median | p95 | p99 | Peak |
|---|---:|---:|---:|---:|---:|
| Presentation interval | 17.33 | 16.67 | 25.00 | 33.33 | 75.00 |
| CPU submission | 0.266 | 0.265 | 0.313 | 0.348 | 6.873 |
| Physics per submission | 0.055 | 0.041 | 0.104 | 0.203 | 8.758 |
| GPU per submission | 12.26 | 9.61 | 30.05 | 51.20 | 72.80 |
| Callback to panel | 33.68 | 32.77 | 37.45 | 61.88 | 87.43 |

After 90 warmup frames the panel confirmed 12,027 of 12,030 submissions. There were 894 intervals over 20 ms and 113 over 33.34 ms. Of the latter, 103 occurred in the first 4,800 submissions. Between 94 and 129 seconds on lap two, 2,091 presentations averaged 59.74 FPS. Peak process footprint reached 1,047.4 MiB and Metal allocation reached 692.9 MiB. Peak draw count was 115. Peaks for main and total triangles were 737,266 and 1,832,936. The inset appeared in 4,328 frames and submitted the ghost in 4,300.

A later attempt with the screen locked discarded all 42 submissions before timeout. It provides no display measurement. An unlocked foreground rerun is required.

## Offscreen package measurements

The historical executable with SHA-256 `ba2bdfa4068ebfc1abdc9c080af4aa969c064008077db5ef0517a8357f107ab3` included the later cockpit and sound adjustments. The results below refer to that binary. Durations are milliseconds.

| File stem | Samples | GPU p50 | GPU p95 | GPU p99 | GPU peak | CPU p95 | Physics p95 | GPU over 16.67 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `paquete-salida` · 1080p from grid | 24,480 | 4.148 | 5.377 | 5.893 | 11.608 | 0.878 | 0.100 | 0 |
| `paquete-externa` · 3456 × 2234 lap two | 12,030 | 11.026 | 22.936 | 40.430 | 68.095 | 0.285 | 0.039 | 3,706 |

The grid run included 97,920 physical steps, all 23 automatic corner comparisons, 4,485 inset frames and 4,456 inset ghost submissions. Peak footprint was 936.6 MiB. The test driver clocked 3:17.903 and 3:18.917. [Sector losses](../tests/fixtures/panorama/parciales.csv) were 919, 59 and 36 ms. Turn 11 gained 80 ms. Turn 14 lost 147 ms.

The second run peaked at 1,205.7 MiB with nominal thermal state. AC power was indicated initially. During the following run the battery was observed at 2% and discharging with changes in power detection. That incomplete run was discarded. The effect on the earlier timings cannot be isolated without per-frame power data. Use the controlled [scale study](render-scales.md) to compare paths.

## Earlier repeated offscreen runs

Native 3456 × 2234, second lap, 90 warmup and 12,030 measured submissions per run, AC power and locked session. All four matched over 12,120 rows including warmup. The cockpit renders its mirror. The chase camera shows a rear view when the ghost approaches. These predate the last inset layout, performance shortcut and trackside propagation changes.

| Archive stem | Median GPU ms | GPU p95 | GPU p99 | GPU peak | CPU p95 | Physics p95 |
|---|---:|---:|---:|---:|---:|---:|
| nativo-paquete | 10.213 | 11.876 | 12.386 | 13.236 | 0.261 | 0.039 |
| nativo-cabina | 10.136 | 11.360 | 11.844 | 12.464 | 0.282 | 0.039 |
| nativo-cabina2 | 10.136 | 11.389 | 11.849 | 12.485 | 0.272 | 0.039 |
| nativo-paquete2 | 10.225 | 11.928 | 12.539 | 37.604 | 0.261 | 0.035 |

Of 48,120 measurements, 29 GPU durations exceeded 1/60 s. They clustered near 3,863–3,895 m in the final chase run. Matching the same 115 submissions in the first and last chase runs gave GPU p95 of 12.309 and 27.014 ms, respectively. The two cars, timing, triangle and draw counts matched. Neither window used a mirror or an inset.

Repeated `--benchmark 720 --warmup 90 --size 3456x2234 --lap 2 --at 128 --follow --camera chase --mute --no-hints` for Forrest’s Elbow. The Conrod Straight control starts at 150 s. Counters use `--profile-gpu`.

| Stem | Counters | Median ms | p95 | Peak | Over 1⁄60 s |
|---|---|---:|---:|---:|---:|
| codo-0 | Yes | 16.547 | 32.544 | 45.892 | 357 |
| codo-1 | No | 18.613 | 23.014 | 40.866 | 500 |
| codo-2 | Yes | 18.183 | 21.398 | 22.327 | 490 |
| control-0 | Yes | 9.764 | 10.853 | 11.781 | 0 |
| codo-3 | Yes | 13.261 | 15.177 | 15.791 | 0 |
| codo-4 | Yes | 11.491 | 12.940 | 13.386 | 0 |
| control-1 | Yes | 10.249 | 11.941 | 12.948 | 0 |

The five corner passes matched all 54 fields and reported nominal thermal pressure. Geometry alone cannot explain the variation. Correlate foreground presentation, power and concurrent activity in a fresh Instruments trace.

## Reproduction on a matching panel

Run in an unlocked session. Adjust output checks to match the actual panel when changing devices. The display run and two offscreen tests use different clocks.

```sh
APP=./build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --window-benchmark 12030 --warmup 90 --lap 2 --at 0 --follow \
  --panel --mute --no-hints --csv build/panel-auto.csv
python3 tools/medir.py build/panel-auto.csv --screen --output 3456x2234 \
  --warmup 90 --frames 12030 --trial --lap --svg build/panel-auto.svg
for camera in chase cabin; do
  "$APP" --size 3456x2234 --benchmark 12030 --warmup 90 --lap 2 --at 0 --follow \
    --mute --no-hints --camera "$camera" --csv "build/nativo-$camera.csv"
  python3 tools/medir.py "build/nativo-$camera.csv" --warmup 90 --frames 12030 \
    --output 3456x2234 --trial --lap --svg "build/nativo-$camera.svg"
done
"$APP" --size 1920x1080 --benchmark 24480 --warmup 60 --follow --no-hints --mute \
  --csv build/doble-paquete.csv
python3 tools/medir.py build/doble-paquete.csv --warmup 60 --frames 24480 \
  --output 1920x1080 --all-turns --splits build/parciales.csv --svg build/doble-paquete.svg
python3 tools/medir.py build/nativo-cabin.csv --warmup 90 --frames 12030 \
  --match build/nativo-chase.csv --trial --lap
```

## Development experiments

The following comparisons cover different builds. Each row should be interpreted within its own experiment.

**Opaque materials.** The `stages` and `opaque` series isolate the world pass before and after coverage specialization.

| Second lap path | Before | After |
|---|---:|---:|
| 0 · `--lap 2 --at 100 --follow` | 6.670 ms | 4.228 ms |
| 1 · `--lap 2 --at 150` | 8.153 ms | 4.321 ms |
| 2 · `--lap 2 --at 8 --camera cabin --follow` | 9.330 ms | 4.090 ms |

**Bloom and replays.** `bloom-0` through `bloom-3` alternate on, off, off, on. Mean offscreen intervals were 8.121, 7.970, 7.653 and 8.094 ms. The `turn-inset` series uses that order with 540 measured submissions after 60 warmup from 104 s on lap two. The earlier `panel-inset` test displayed 1,797 of 1,800 submissions at 59.90 FPS before adding the dashboard clock and three lighting options.

**Presentation.** Compare lap two between 94 and 129 s before geometry grouping. A one-interval preference in `panel-vuelta` yielded 46.31 FPS with a mean callback delay of 18.54 ms. Two in `panel-cadence2` yielded 59.89 FPS and 32.71 ms. Mean GPU durations were 10.54 and 10.56 ms. Improved cadence cost about 14 ms of extra delay in that section.

**Geometry.** The `groups` series alternated individual batches and grouped indirect draws over 420 submissions after 90 warmup. The aggregate path reduced CPU encoding at the cost of more Metal memory. Counts below are means.

| Pass | CPU ms | Main view ms | GPU ms | Draws | Metal |
|---|---:|---:|---:|---:|---:|
| 0 · batches | 0.351 ms | 4.266 ms | 11.705 ms | 2,342.28 | 675.50 MiB |
| 1 · grouped | 0.291 ms | 4.229 ms | 11.798 ms | 74.86 | 692.95 MiB |
| 2 · grouped | 0.318 ms | 4.242 ms | 11.762 ms | 74.86 | 692.95 MiB |
| 3 · batches | 0.358 ms | 4.273 ms | 11.780 ms | 2,342.28 | 675.50 MiB |

**Steering.** [Paired scripted runs](../tests/keyboard_tests.cpp) compared direct digital input with the progressive filter. 247 of 250 direct and 250 of 250 progressive runs finished within 272 seconds. These trials do not measure human preference.

| Group | Pairs | Laps with impacts | Center off track | Median lateral change in g per s |
|---|---:|---:|---:|---:|
| Baseline fixed pulses | 36 | 6 → 0 | 7 → 0 | 0.940 → 0.702 |
| Alternate line and pace | 54 | 12 → 0 | 12 → 0 | 1.056 → 0.757 |
| Variable pulses | 32 | 6 → 0 | 6 → 0 | 1.013 → 0.774 |
| Variable pulse validation | 128 | 30 → 0 | 32 → 0 | 1.018 → 0.747 |

**Materials.** Median `world_ms` for 600 samples after 90 warmup at 3456 × 2234. Each row uses A, B, B, A order.

| Change | First A | First B | Second B | Last A |
|---|---:|---:|---:|---:|
| Sky estimate → integrated irradiance | 4.261 | 4.440 | 4.445 | 4.286 |
| Common → vehicle and world variants | 4.714 | 3.886 | 3.923 | 4.516 |
| MSAA wire coverage → HDR blending | 4.564 | 4.466 | 4.575 | 4.632 |

Integrating the local environment increased the median main-pass cost in this test. Shader specialization lowered it. Evaluate wire filtering with the temporal test as well as the timer.
