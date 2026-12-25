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

![A Filo V8 approaches Eau Rouge in second place](spa.png)

## How opponents drive

The [line planner](../src/sim/RacingLine.cpp) uses the width of the road to open up a bend and join successive apexes. Every model has its own braking points for an open track and for traffic. On **Inicial**, drivers leave a larger margin for braking and use less throttle. **Sport** uses the full throttle range. **Experto** takes more corner speed, brakes later, reacts sooner to the lights and needs less closing speed to try a pass.

Every 1/30 s [each driver](../src/sim/Racecraft.cpp) checks the available space on both sides, the direction of the next bend and where nearby cars are heading. A driver can take the inside before a braking zone, hold one side through a pass, defend against an approaching car or leave room for a car already alongside. The planner can also back out when two rivals occupy a hairpin. Cars exchange impulses and can leave the road. Contact uses oriented boxes on the road plane. The game has no body damage or stewarding.

Drivers and players share the [240 Hz vehicle model](../src/sim/Vehicle.cpp). There is no catch-up bonus. At speed, following another car reduces drag and costs some aerodynamic grip. Pull out of the slipstream before committing to the corner. Abrupt steering and throttle compete for the same rear tyre grip. To catch a slide, ease the throttle, steer in the direction the rear is moving and unwind as the car straightens.

The renderer shares model geometry across cars. Paint, lighting, wheel transforms and animation remain independent. Secondary views use their own visibility and detail decisions. Tyre slip and loose surfaces generate two seconds of physical contact history per car. The audio mixer uses firing frequency, distance, relative velocity and direction for nearby engines.

## Race pace in 0.5

The [stationary grid test](../tests/race_tests.cpp) keeps the player on the brakes in fourth. The other five drivers have to get around that car and complete a one-lap race. The table gives the winner's time in seconds from lights out, including the standing start. All six cars are the Bruma S6. The two builds use their own driver and tyre models. These numbers measure the combined change, including traffic.

| Circuit | Inicial 0.4 → 0.5 | Sport 0.4 → 0.5 | Experto 0.4 → 0.5 |
| --- | ---: | ---: | ---: |
| Bahía Clara | 85.95 → 79.14 | 75.87 → 62.20 | 70.38 → 59.02 |
| Mount Panorama | 226.46 → 203.12 | 201.28 → 166.80 | 188.00 → 161.14 |
| Spa-Francorchamps | 254.67 → 228.24 | 225.32 → 187.25 | 210.49 → 181.39 |

Run `build/release/race_tests assets all` from the repository root in the [release build](testing.md#development-builds) and compare the `Bruma S6 | one-make` lines. The earlier build is revision `1e968fe`. The test also covers all other models and mixed grids.

[The independent controller test](../tests/competition_tests.cpp) uses a moving player. Run `build/release/competition_tests assets`. The player uses the time-trial controller with its speed targets increased by 10%. The opponents use Experto. Both drivers starting behind the player passed it on all three circuits. In these three runs the player finished sixth with zero contacts and zero automatic recoveries. This controller cannot react to traffic and does not represent human skill.

The separate `build/release/race_tests assets matrix` run uses the race controller for the player as well. All 162 combinations of car, circuit, grid, difficulty and length reached classification without an automatic recovery or a contact in this build. These are deterministic scenarios. A driver who ignores traffic, brakes unexpectedly or spins across the racing line can still cause contact.

## Repeatable measurements

Build the [release target](testing.md). The first command takes a screenshot. The second compares two levels of geometry processing in the same executable. The third records a real-time drive in a borderless window covering the main display.

```sh
APP=build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --track spa --car filo --race --laps 3 --difficulty 1 \
  --size 1920x1080 --at 13.5 --no-hints --light afternoon --capture build/hairpin.png
python3 tools/grid_benchmark.py build/rival-comparison
"$APP" --window-benchmark 12960 --warmup 90 --panel --track spa --race \
  --car filo --laps 1 --mixed-grid --at 0 --no-hints --mute --csv build/spa-panel.csv
python3 tools/medir.py build/spa-panel.csv --warmup 90 --screen --race
```

`--at` counts from the start of the three-second countdown. `--difficulty` takes 0, 1 or 2. Omit `--mixed-grid` for one-make. The benchmark uses a scripted driver at the controls and temporary state. It cannot establish controller or touch latency. The report tool’s `--race` flag validates all three phases and measures only the frames between lights out and the finish. The number of real-time frames required to reach the finish depends on the Mac and the display.

Use `--full-grid` only in an offscreen race to disable opponent geometry reduction in the main, shadow and rear passes. Both paths keep reduced geometry in the reflection probe. The [paired benchmark](../tools/grid_benchmark.py) alternates order and checks input, motion and timing-state parity before reporting medians. Its results measure offscreen GPU work. Use the displayed timestamps in a window run for screen cadence.

### One-make Experto race in 0.5

Run the following after installing the Release app on a Mac. This is a separate test from the stationary and independent controller runs. Here all six drivers use the racing line and traffic planner.

```sh
APP=/Applications/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --size 1920x1080 --benchmark 11460 --warmup 60 --track spa --race \
  --car bruma --laps 1 --difficulty 2 --no-hints --mute --csv build/spa-expert.csv
python3 tools/medir.py build/spa-expert.csv --warmup 60 --frames 11460 \
  --race --lap --output 1920x1080
```

The 0.5.0 arm64 build on an M1 Pro with macOS 26.6.2 and Xcode 27.3 finished second in 183.188 s. The test recorded 10,992 racing frames with 4× MSAA, native scale, motion blur, bloom and the exterior camera. Each frame advances all six cars by four simulation steps. The process peaked at 900.9 MiB and Metal reported 456.0 MiB. Thermal state stayed nominal.

| Offscreen duration in ms | Median | p95 | p99 | Maximum |
| --- | ---: | ---: | ---: | ---: |
| Simulation | 0.042 | 0.176 | 0.628 | 55.865 |
| CPU encoding | 0.354 | 1.441 | 3.578 | 49.495 |
| GPU | 6.284 | 8.145 | 8.994 | 54.747 |

These are single-run wall-clock measurements. The timings alone do not identify the cause of an outlier. The largest interval between submissions reached 184.223 ms. GPU work overlaps across submissions. This test checks the render loop and classification without measuring display FPS or input latency.

### Field geometry on the M1 Pro in 0.4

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

The 0.4 lap check used the same mixed field at 3456 × 2234, 4× MSAA and native scale with the grandstands enabled. The renderer consumed four physics steps per frame. The scripted driver finished second in 212.601 s. The race-only sample contained 12,757 frames and the thermal state stayed nominal. Metal feedback reported 13.868 ms median, 19.867 ms p95 and 23.263 ms p99 per submission. The p95 CPU encoding time was 0.768 ms. Advancing all six vehicles by four physics steps took 0.076 ms at p95. The process peaked at 1,220.3 MiB, including 702.6 MiB reported by Metal. GPU submissions overlap. These durations are not directly comparable to the foreground test or to an interval between displayed frames.

```sh
APP=build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --benchmark 12960 --warmup 90 --size 3456x2234 --track spa --car filo \
  --race --laps 1 --mixed-grid --no-hints --mute --csv build/spa-race.csv
python3 tools/medir.py build/spa-race.csv --warmup 90 --race --lap --output 3456x2234 --frames 12960
```

To inspect the menu, field, sector approaches and results in motion, generate the [30-second race preview](testing.md#captures-and-preview).
