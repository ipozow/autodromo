# Racing against the computer

A race puts you fourth on a grid of six. The three red lights come on at one-second intervals. You can hold the throttle while the grid is locked. The green signal starts the clock and releases the cars. The first lap includes the standing start. Further laps use line-to-line times.

## Choose the field

1. In **Garaje**, select the driver and a car. Open **Circuito** to compare Mount Panorama, Bahía Clara and [Spa-Francorchamps](spa.md). Tap a map or select it with the arrows and Enter.
2. Open **Sesión** and pick **Carrera** in the **Modalidad** menu. The first race defaults to three laps, Sport and a one-make field.
3. Pick 1, 3 or 5 laps. Select **Inicial**, **Sport** or **Experto**. Change **Parrilla** to **Mixta** to compete against two of each car, including your own. **Monomarca** gives all six drivers the selected model.
4. Press **Aceptar**, then **A parrilla** to start a new race. If you paused a session, **Continuar** returns to that session with its original settings.

![Race options in the Metal garage](race-menu.png)

| In the garage | Keyboard | Gamepad |
| --- | --- | --- |
| Change car | Left or right | D-pad left or right |
| Cycle track | Tab | LB |
| Open session setup | L | Y |
| Choose discipline in setup | Left or right | D-pad left or right |
| Race length / AI pace in setup | Up / down | LB / RB |
| Grid type in setup | G | X |
| Accept, then start | Enter twice | A twice |

Mouse and [touch](iphone.md) controls operate on the same layout. After a restart, the selected profile retains its last committed car and track. **Contrarreloj** remains the default discipline. Only valid time-trial laps update the [saved times and personal ghost](garage.md#reading-saved-results). Races and practice runs do not create time-trial records.

## Read the race

- The board sorts cars by laps and distance. Negative values indicate the car ahead on the desktop display. The phone shows the driver immediately ahead, or the closest pursuer when leading.
- Intervals use elapsed seconds at the last common ten-metre timing point. Until a shared gate exists, after a change in order, while reversing or within twelve metres, the board uses distance. **V** indicates whole laps of separation. **META** indicates a finisher.
- The map and standings use the same driver colours. A side arrow indicates a nearby vehicle alongside. The exterior rear view slides away when clear. Hold **V** or **LB** to look behind. Use **C** or **RB** to change camera.
- **R** recovers the car in an available gap at or behind its current position. Recovery cannot advance the driver. **P** or **Esc** pauses the race, including the countdown. Entering the garage with **B** lets you choose a different car, circuit, mode or field.
- At the finish the results freeze as you cross the line. Finished drivers show their actual time. Drivers still running show metres remaining. The dot marks the fastest completed lap. Use **Enter** or **A** to race again, or **P** or gamepad **B** to return to the garage.

![Side by side on the climb to Raidillon](spa.png)

## How opponents drive

The [planner](../src/sim/Race.cpp) computes a braking envelope for each model from curvature, vertical profile and available grip. It samples lanes and nearby motion at 30 Hz. Reaction delay and pace vary by driver. Steering, throttle and braking feed the same [240 Hz dynamics](../src/sim/Vehicle.cpp) as the player's. There is no speed bonus for trailing cars. Cars exchange impulses and can leave the road. The contact model uses oriented boxes on the road plane. It does not simulate body damage or stewarding.

The renderer shares model geometry across cars. Paint, lighting, wheel transforms and animation remain independent. Secondary views use their own visibility and detail decisions. Tyre slip and loose surfaces generate two seconds of physical contact history per car. The audio mixer uses firing frequency, distance, relative velocity and direction for nearby engines.

## Repeatable measurements

Build the [release target](testing.md). The first command takes a screenshot. The second compares two levels of geometry processing in the same executable. The third records a real-time drive in a borderless window covering the main display.

```sh
APP=build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --track spa --car filo --race --mixed-grid --laps 1 --difficulty 1 \
  --size 1920x1080 --at 17.65 --no-hints --light afternoon --capture build/hairpin.png
python3 tools/grid_benchmark.py build/rival-comparison
"$APP" --window-benchmark 12960 --warmup 90 --panel --track spa --race \
  --car filo --laps 1 --mixed-grid --at 0 --no-hints --mute --csv build/spa-panel.csv
python3 tools/medir.py build/spa-panel.csv --warmup 90 --screen --race
```

`--at` counts from the start of the three-second countdown. `--difficulty` takes 0, 1 or 2. Omit `--mixed-grid` for one-make. The benchmark uses a scripted driver at the controls and temporary state. It cannot establish controller or touch latency. The report tool’s `--race` flag validates all three phases and measures only the frames between lights out and the finish. The number of real-time frames required to reach the finish depends on the Mac and the display.

Use `--full-grid` only in an offscreen race to disable opponent geometry reduction in the main, shadow and rear passes. Both paths keep reduced geometry in the reflection probe. The [paired benchmark](../tools/grid_benchmark.py) alternates order and checks input, motion and timing-state parity before reporting medians. Its results measure offscreen GPU work. Use the displayed timestamps in a window run for screen cadence.

### Field geometry on the M1 Pro

The following runs used the arm64 Release build, a 16-inch M1 Pro MacBook Pro, macOS 26.6.2 and Xcode 27.2. Each offscreen process rendered 60 warmup and 300 measured frames at 1920 × 1080 with 4× MSAA, the exterior camera, daylight and the stands occupied. The scripted Filo V8 drove against Sport opponents. The two sample windows start four and 32 seconds from the grid. The table shows medians across three runs of each setting. The timing columns give the median and 95th percentile of each run in milliseconds. Triangle counts include all passes that submitted rival geometry.

| Field and section | Rival triangles, full → adaptive | GPU median, full → adaptive | GPU p95, full → adaptive |
| --- | ---: | ---: | ---: |
| One-make, start | 2,076,166 → 463,891 | 7.223 → 6.251 | 7.945 → 6.796 |
| One-make, Raidillon | 2,037,842 → 386,490 | 6.420 → 5.671 | 7.148 → 6.479 |
| Mixed, start | 1,856,545 → 450,671 | 7.160 → 6.408 | 7.809 → 7.014 |
| Mixed, Raidillon | 1,132,650 → 139,819 | 5.952 → 5.495 | 6.494 → 5.975 |

Run the comparison again with `python3 tools/grid_benchmark.py build/mixed-comparison --mixed` to reproduce the last two rows. All 12 pairs agreed on 60 recorded state fields for all 360 submissions per pair. Thermal state was nominal. Adaptive geometry reduced median GPU duration by 7.7–13.5% across these segments. This comparison only changes opponent geometry. It does not isolate the cost of the stands or estimate display FPS.

The CPU generates 9,017 seat records across 53 Spa blocks and 4,774 across ten Mount Panorama blocks. Bahía Clara has no grandstand audience. The `spectators_main` counter includes all instances in the blocks submitted to the main camera before depth testing. The `spectator_triangles` counter also includes the rear view. At the start the grandstand behind the player contributed a median 41,256 triangles to the mirror with none in the forward view. The Raidillon run submitted 1,098 seats in the main view.

### Display run before the crowd pass

An earlier 0.4 build ran the mixed one-lap command above at 3456 × 2234, native scale, 4× MSAA, motion blur and bloom. This run already used the five AI drivers, adaptive geometry, reflections, contact shadows, tyre effects and race HUD. The seats were still empty. The simulation finished in 212.601 s with the test driver second. The display link requested 60 Hz with automatic latency. The preferred latency changed from one interval to two at submission 3,049. Status samples after startup reported a visible, unoccluded window with varying focus. Audio output was muted.

The race-only interval contained 12,737 submitted frames, 12,731 confirmed presentations and six dropped frames. The mean presentation rate was 59.880 FPS. There were 198 intervals above 20 ms and seven above 33.34 ms. Median and p95 GPU times were 10.265 and 14.431 ms. CPU encoding p95 was 1.658 ms and simulation p95 was 0.539 ms per submission. Peak footprint was 1,244.5 MiB with 732.6 MiB reported by Metal. Thermal state was nominal. The longest display interval was 58.33 ms. The callback-to-presentation median was 49.84 ms. This excludes input sampling and the physical display response.

These measurements do not establish sustained 60 FPS across all circuits, cameras, lighting conditions or devices. Different display scheduling, background load and thermal state affect the results. The iPhone has a separate resolution and sample-count policy.

### Full offscreen lap with the stands occupied

The final lap check used the same mixed field at 3456 × 2234, 4× MSAA and native scale with the grandstands enabled. The renderer consumed four physics steps per frame. The scripted driver finished second in 212.601 s. The race-only sample contained 12,757 frames and the thermal state stayed nominal. Metal feedback reported 13.868 ms median, 19.867 ms p95 and 23.263 ms p99 per submission. The p95 CPU encoding time was 0.768 ms. Advancing all six vehicles by four physics steps took 0.076 ms at p95. The process peaked at 1,220.3 MiB, including 702.6 MiB reported by Metal. GPU submissions overlap. These durations are not directly comparable to the foreground test or to an interval between displayed frames.

```sh
APP=build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --benchmark 12960 --warmup 90 --size 3456x2234 --track spa --car filo \
  --race --laps 1 --mixed-grid --no-hints --mute --csv build/spa-race.csv
python3 tools/medir.py build/spa-race.csv --warmup 90 --race --lap --output 3456x2234 --frames 12960
```

To inspect the menu, field, sector approaches and results in motion, generate the [30-second race preview](testing.md#captures-and-preview).
