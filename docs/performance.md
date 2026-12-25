# Measuring Mount Panorama · 0.2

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
