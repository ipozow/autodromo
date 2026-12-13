# Bahía Clara · 0.1 archive

![Bahía Clara test track](bahia-clara.png)

The December 11, 2026 measurements below describe a previous build. The current app defaults to [Mount Panorama](performance.md). The commands explicitly request Bahía Clara practice. Use the [measurement archive](https://github.com/ipozow/autodromo/releases/tag/v0.2.0) to analyze the recorded runs.

## Original display run

A 16-inch MacBook Pro with M1 Pro, 16 GPU cores and 16 GiB unified memory ran macOS 26.6.2 (25G83), Xcode 27.2 (27B52), macOS SDK 27.2, Apple Clang 21 and CMake 4.0.3. The arm64 Release executable UUID was `C3248FE1-B2CF-3798-A03A-E38654EA3420`. No Instruments or Metal validation was active.

The 1728 × 1117 point built-in panel used a 3456 × 2234 borderless window, native resolution, 4× MSAA, chase view, motion blur, 2048² shadows, 256² probes and HUD without hints. The reference driver started 43 m before the line. Requested rate was 60 Hz with one preferred frame of latency. Audio ran muted.

After 120 warmup submissions the system confirmed 5,039 of 5,040 presentations, averaging 59.96 FPS over about 84 s. There were 43 intervals over 20 ms. The window was visible and unoccluded but lacked focus. Thermal pressure was moderate throughout. Peak process footprint was 630.4 MiB and Metal allocation 502.7 MiB. Maximum counts were 376 draw calls, 333,140 main-view triangles and 648,311 across passes.

| Time in ms | Mean | p50 | p95 | p99 | Peak |
| --- | ---: | ---: | ---: | ---: | ---: |
| Presentation interval | 16.678 | 16.667 | 16.667 | 16.674 | 41.667 |
| Submission interval | 16.675 | 16.666 | 16.780 | 17.280 | 33.223 |
| CPU encoding and submission | 0.455 | 0.303 | 0.931 | 1.269 | 4.257 |
| Slot wait and collection | 0.009 | 0.007 | 0.015 | 0.046 | 0.486 |
| Physics since last read | 0.041 | 0.019 | 0.084 | 0.308 | 6.580 |
| GPU per submission | 9.833 | 9.245 | 14.125 | 16.022 | 43.763 |
| Callback to presentation | 49.862 | 49.902 | 49.941 | 49.956 | 74.840 |

The corresponding offscreen run had a median submission interval of 8.827 ms, p95 of 11.070 ms and a peak of 46.851 ms. Its median GPU duration was 25.648 ms with overlapping work. The two clocks have different meanings. Neither run establishes sustained 60 FPS in a long foreground session.

```sh
APP=./build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --track bahia --practice --window-benchmark 5040 --warmup 120 --panel --mute --msaa 4 \
  --camera chase --no-hints --blur --latency 1 --csv build/panel.csv > build/panel.log
python3 tools/medir.py build/panel.csv --warmup 120 --frames 5040 --lap --output 3456x2234 --screen --svg build/panel.svg

"$APP" --track bahia --practice --benchmark 5040 --warmup 120 --size 3456x2234 --msaa 4 \
  --camera chase --no-hints --blur --csv build/lote.csv > build/lote.log
python3 tools/medir.py build/lote.csv --warmup 120 --frames 5040 --lap --output 3456x2234
```

Inspect archived records without opening the game.

```sh
python3 tools/medir.py docs/mediciones/panel-entrega.csv.gz --warmup 120 --frames 5040 --lap --output 3456x2234 --screen
python3 tools/medir.py docs/mediciones/lote-entrega.csv.gz --warmup 120 --frames 5040 --lap --output 3456x2234
```

## Historical scale study

Each of eight combinations ran four times with nominal and moderate thermal states represented. MSL at 80% reduced batch time per image by 24% against native in chase view. Native cockpit added 2.645 ms per image. The renderer and content have since changed.

| View | Internal | Path | ms per image | Range | p99 ms | Metal MiB | Max draws |
|---|---|---|---:|---:|---:|---:|---:|
| Chase | 3456 × 2234 | Native | 7.516 | 7.387–7.802 | 8.732 | 472.7 | 361 |
| Chase | 2765 × 1787 | MetalFX | 7.217 | 7.203–7.572 | 8.230 | 632.8 | 362 |
| Chase | 2765 × 1787 | MSL | 5.694 | 5.691–5.695 | 6.587 | 394.1 | 361 |
| Chase | 2316 × 1497 | MetalFX | 6.027 | 5.988–6.150 | 7.530 | 575.2 | 362 |
| Cockpit | 3456 × 2234 | Native | 10.161 | 10.122–10.426 | 11.368 | 472.7 | 677 |
| Cockpit | 2765 × 1787 | MetalFX | 9.244 | 9.220–9.288 | 10.351 | 632.8 | 678 |
| Cockpit | 2765 × 1787 | MSL | 7.718 | 7.706–7.900 | 8.661 | 394.1 | 677 |
| Cockpit | 2316 × 1497 | MetalFX | 7.843 | 7.787–7.956 | 8.744 | 575.2 | 678 |

Six poses per camera were compared without the HUD. Errors use sRGB8 values as in the [newer study](render-scales.md).

| View | Scale | Path | MAE | RMS | Worst p99 |
|---|---:|---|---:|---:|---:|
| Chase | 80 % | MetalFX | 1.539 | 3.361 | 20 |
| Chase | 80 % | MSL | 0.779 | 2.656 | 15 |
| Chase | 67 % | MetalFX | 1.628 | 3.754 | 22 |
| Cockpit | 80 % | MetalFX | 1.438 | 3.616 | 22 |
| Cockpit | 80 % | MSL | 0.751 | 3.247 | 17 |
| Cockpit | 67 % | MetalFX | 1.548 | 4.130 | 24 |

```sh
python3 tools/escalas.py docs/mediciones/escalas.csv.gz --quality docs/mediciones/calidad.csv
```

```sh
cmake --preset release
cmake --build --preset release --target Autodromo compare_scale
python3 tools/escalas.py --run build/comparacion
./build/release/compare_scale build/release/generated build/comparacion/calidad.csv
python3 tools/escalas.py build/comparacion/escalas.csv.gz --quality build/comparacion/calidad.csv
```

## Instruments

Keep the matching build for symbolication. Choose a new trace path and confirm the executable UUID. The independent six-second profile captures CPU stacks. For display stalls, collect a separate foreground trace with presentation and GPU scheduling.

```sh
APP=./build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --track bahia --practice --benchmark 2600 --warmup 90 --size 3456x2234 --no-hints --mute > build/perfil-run.txt &
app_pid=$!
xcrun xctrace record --template 'Time Profiler' --time-limit 6s --output build/perfil.trace --attach "$app_pid"
wait "$app_pid"
xcrun xctrace export --input build/perfil.trace \
  --xpath '/trace-toc/run[@number="1"]/data/table[@schema="time-profile"]' --output build/perfil.xml
python3 tools/perfil.py build/perfil.xml --uuid "$(xcrun dwarfdump --uuid "$APP" | awk '{print $2}')"
```
