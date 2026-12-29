# Racing against the computer on macOS

With qualifying disabled you start fourth in a field of six. For a flying lap, field by performance, local flags, mandatory service and podium coverage see [a race weekend](weekend.md). Three red lights come on at one-second intervals. You can hold the throttle while the grid is locked. Green releases the cars and starts the clock. The first lap includes the standing start. Subsequent laps run from line to line.

## Choose the field

1. In **Garaje**, select a driver and car. Open **Circuito** to compare Mount Panorama, Bahía Clara and [Spa-Francorchamps](spa.md). Select a map with the mouse or use the arrows and Enter.
2. Open **Sesión** and select **Carrera**. A fresh profile starts in **Contrarreloj**. The first race defaults to three laps, **Sport** and **Monomarca**.
3. Choose 1, 3 or 5 laps and **Inicial**, **Sport** or **Experto**. **Monomarca** gives all six drivers your car model. **Mixta** includes all four models at their own power levels. You and one rival drive your model. Two drivers use the next model in the rotation and one drives each remaining model. The rotation runs Cala R4 → Bruma S6 → Filo V8 → Arco E → Cala R4. **Por clase** chooses entrants by their installed power per tonne.
4. Press **Aceptar**, then open **Ajustes** to choose **Seco**, **Lluvia** or **Tormenta**. **Trazada y velocidad** draws a guide. **Control de tracción**, **Control de estabilidad** and **Frenos ABS** can intervene in the car. All four switches start off. New drivers start in dry weather.
5. Return to the garage and choose **A parrilla**. The selected profile remembers its committed car, circuit, weather and aids. If you visit the garage during a race, **Continuar** returns the original driver to the original session. Previewing another setup does not change the race in progress.

![Race options in the garage](race-menu.png)

| In the garage | Keyboard | Gamepad |
| --- | --- | --- |
| Open drivers | U or Up | D-pad up |
| Change car | Left or right | D-pad left or right |
| Cycle track | Tab | LB |
| Change sunlight | K | RB |
| Open session setup | L | Y |
| Choose discipline in setup | Left or right | D-pad left or right |
| Race length / AI pace in setup | Up / down | LB / RB |
| Grid type in setup | G | X |
| Accept, then start | Enter twice | A twice |
| Open settings from the car screen | O | Menu |
| Select and toggle an option | Arrows, Enter | D-pad, A |

## Read the race

- During the race the board sorts active cars by laps and distance. Negative gaps indicate cars ahead. Intervals use the last common ten-metre timing point. Until a shared point exists, on a reversal, after an unconfirmed change of order or within twelve metres, the board uses distance. **V** indicates whole laps, **META** a finisher and **RET.** a retirement.
- Map and standings use the same driver colours. A side arrow indicates a nearby car alongside. Hold **V** or **LB** to look behind. Press **C** or **RB** to change camera.
- Press **R** or D-pad left for recovery. The simulation checks for traffic at your current progress and up to 120 metres behind, in eight-metre steps. If a car could close the gap within two seconds and lacks stopping distance on the current surface, you return to the side of the asphalt opposite its expected path. Hold that side and check behind you before merging. Contact and damage remain active.
- Recovery never advances your score, repairs damage, restores tire pressure, cools the wheels or recharges a battery. If there is no clear gap, the car stays where it is.
- **P**, **Esc** or the controller's Menu button pauses the race, including the countdown. **B** opens the garage. On a gamepad, pause first and press D-pad up. Press **J** or D-pad down while paused to inspect the car.
- A terminally damaged opponent retires and brakes. The car remains a physical obstacle and ranks behind active drivers. If your own car suffers terminal damage, scoring stops and the car coasts for two seconds before retirement. A retirement pays nothing regardless of how many other cars retired.

![A Filo V8 approaches Eau Rouge in second place in an earlier build](spa.png)

## Track limits and classification

The same shortcut rule applies to all six drivers. Each continuous excursion must satisfy both conditions.

- All four tires are beyond the local track and kerbs for at least **0.50 s**, allowing 18 cm of overlap beyond the kerb.
- The car saves at least **0.75 m** against the legal inside arc after accounting for its actual three-dimensional path. The estimate uses local curvature, width and wheel reach as the car rotates. Distance lost during the same excursion offsets any gain.

At re-entry, recovery or a lap crossing, each confirmed shortcut adds at least **1.0 s**. For a longer gain, divide the saved distance by the average speed during that excursion, with a 4 m/s speed floor, and round up to the next tenth of a second. The assessed time counts toward the lap where the excursion started and the official race time. Separate short excursions do not combine to reach the threshold. Repeated confirmed shortcuts each add time. The rule does not change steering, throttle or braking.

If you recover before re-entry, any distance returned by moving back into a safe gap offsets your gain before the 0.75 m check. A recovery at the same station preserves a confirmed shortcut. Returning eight metres after saving one metre incurs no time penalty. Repeated recovery commands cannot charge the same excursion twice.

**Last lap** includes time assessed on that lap. A lap with a successful recovery or a shortcut penalty cannot set **best lap**, including a shortcut still open at the final crossing. Earlier penalties stay in the race total without disqualifying a later lap. A driver with no eligible lap has no best time.

If you cross between laps with all four tires still outside, the clock splits the 240 Hz step at the timing line. The lap can set a best time once you return without a confirmed gain. A shortcut confirmed just after the line still counts against the lap where it began. Staying outside counts as one continuous excursion. A greater saving can increase the penalty but cannot trigger a second minimum. Rejoining shortly after crossing leaves the next lap eligible. A further gain of at least 0.75 m over at least 0.50 s outside on that lap also rules it out for fastest lap.

The final **crossing** records the instant the car reaches the line. The official **finish** is the crossing plus all penalties. With outstanding penalty time and open results, your controls end at the line and the order stays provisional. Your car no longer obstructs other drivers. They continue racing until your corrected time or until all results are known. The simulation uses actual crossings and cuts off scoring at the exact fraction of the last physics step. A rival can cross after you yet finish ahead on corrected time. Equal corrected times resolve by grid order.

The results list finishers by corrected time, followed by cars still running and then retirees. The board shows metres remaining for drivers still racing and marks the fastest eligible lap. Press **Enter** or **A** to start another race. Press **P**, **Esc** or **B** on the keyboard, or **B** on the gamepad, to return to the garage.

## Credit and reputation

A classified finish earns [credits and reputation](career.md) for the final position, race length and difficulty. A clean finish adds three reputation points per lap. Car contact, a significant barrier impact, recovery or a confirmed shortcut costs that bonus. A wrong-way warning after more than 12 m is only a warning. More than 30 m of controlled, powered travel against the race direction also costs the bonus, whether driving forward into oncoming traffic or using reverse. Forward progress offsets that distance. A spin or a short manoeuvre to get pointing the right way does not by itself cost the bonus.

Only the original driver can receive the award. Pausing freezes a provisional classification. Leaving before the line pays nothing. Closing or restarting after crossing lets the worker run up to 120 additional seconds of **simulated** racing to settle the result. An unresolved position at that limit pays nothing. The game never pays a projected place. **Premios** in the garage shows committed receipts. Only valid [time-trial laps](time-trial.md) update personal ghosts and time-trial records.

## How opponents drive

The [line planner](../src/sim/RacingLine.cpp) uses road width to open up a bend and link successive apexes. Braking points and turn speeds depend on model, weather and traffic. **Inicial** leaves extra braking margin and limits throttle. **Sport** uses the full throttle range. **Experto** takes more corner speed, brakes later, reacts sooner to the lights and needs less closing speed to try a pass.

[Each driver](../src/sim/Racecraft.cpp) checks available space, the next bend and nearby trajectories 30 times a second. Decisions are staggered across the field. A driver can take the inside before a braking zone, hold a passing line, defend, leave room alongside or back out of a crowded hairpin. Stuck drivers can attempt a safe recovery after five seconds. Retired drivers cannot recover.

All six cars share the [240 Hz vehicle model](../src/sim/Vehicle.cpp) and the same weather. There is no catch-up boost. Opponents use traction control and ABS in rain and storms, and run without those aids in the dry. Standing water affects loaded tires on paved surfaces and kerbs. Slipstreaming at speed saves drag and costs some aerodynamic grip. Pull out before committing to a bend. To catch a slide, ease the throttle, steer in the direction the rear is moving and unwind as the car straightens.

Car contact uses oriented boxes on the road plane and transfers impulses. Damage can affect aero, drive and grip. The renderer shares model geometry while keeping paint, lighting and wheel animation independent. Secondary views make their own visibility and detail decisions. Tyres leave two seconds of contact history per car. The [audio mixer](sound.md) uses engine characteristics, distance, relative velocity and direction for nearby rivals.

## Reproduce the current tests

Run from the repository root with a configured [Release build](testing.md#development-builds). These tests drive the simulation with deterministic control inputs and isolated records.

```sh
cmake --build build/release --target race_tests competition_tests conditions_tests
build/release/race_tests assets
build/release/competition_tests assets
build/release/race_tests assets all
build/release/race_tests assets matrix
build/release/conditions_tests assets matrix
build/release/conditions_tests assets 3
build/release/conditions_tests assets 5
```

The standard [race tests](../tests/race_tests.cpp) include reversals, recovery, near ties, legal and cut lines through Les Combes, a late cut at the Bus Stop and payment after a provisional finish. Two three-lap Spa tests check the best time and a single race payment when only the middle or final lap is eligible. The [shared test driver](../tests/RaceLine.hpp) changes only steering and pedal inputs. Separate timing fixtures place cars at exact distances to test sub-step scoring, including the half-second threshold and a single excursion spanning two laps. The [competition test](../tests/competition_tests.cpp) pits a separate time-trial controller against Experto opponents.

The recovery test at Les Combes returns the Cala R4 behind traffic with a rival still braking on the left. It checks that the car starts at rest on the asphalt to the right, gains no position, stays in the same place on repeated recovery commands and finishes without contact. At the Bus Stop, the gap permits a central return and a confirmed penalty remains on the result.

The `all` run includes 72 stationary-player starts. The dry race matrix spans 216 combinations of circuit, car, grid, difficulty and race length. Each [conditions run](../tests/conditions_tests.cpp) spans 216 combinations of circuit, car, grid, difficulty and weather at a fixed length of one, three or five laps. These are coverage counts. The historical measurements below use older builds.

## Historical race pace in 0.4 and 0.5

The tables and counts below describe the three-car fleet in the 0.4 and 0.5 builds. They predate the electric model, revised physics, weather, retirement and time penalties. Use them as historical measurements only.

The [stationary grid test](../tests/race_tests.cpp) keeps the player on the brakes in fourth. The other five drivers have to get around that car and complete a one-lap race. The table gives the winner's time in seconds from lights out, including the standing start. All six cars are the Bruma S6. The two builds use their own driver and tyre models. These numbers measure the combined change, including traffic.

| Circuit | Inicial 0.4 → 0.5 | Sport 0.4 → 0.5 | Experto 0.4 → 0.5 |
| --- | ---: | ---: | ---: |
| Bahía Clara | 85.95 → 79.14 | 75.87 → 62.20 | 70.38 → 59.02 |
| Mount Panorama | 226.46 → 203.12 | 201.28 → 166.80 | 188.00 → 161.14 |
| Spa-Francorchamps | 254.67 → 228.24 | 225.32 → 187.25 | 210.49 → 181.39 |

Run `build/release/race_tests assets all` from the repository root in the [release build](testing.md#development-builds) and compare the `Bruma S6 | one-make` lines. The earlier build is revision `1e968fe`. The test also covers all other models and mixed grids.

[The independent controller test](../tests/competition_tests.cpp) uses a moving player. Run `build/release/competition_tests assets`. The player uses the time-trial controller with its speed targets increased by 10%. The opponents use Experto. Both drivers starting behind the player passed it on all three circuits. In these three runs the player finished sixth with zero contacts and zero automatic recoveries. This controller cannot react to traffic and does not represent human skill.

The separate `build/release/race_tests assets matrix` run uses the race controller for the player as well. All 162 combinations of car, circuit, grid, difficulty and length reached classification without an automatic recovery or a contact in this build. These were deterministic scenarios. A driver who ignores traffic, brakes unexpectedly or spins across the racing line can still cause contact.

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

`--at` counts from the start of the three-second countdown. `--difficulty` takes 0, 1 or 2. Omit `--mixed-grid` for one-make. Choose `--car cala|bruma|filo|arco` and `--weather dry|rain|storm`. For controlled comparisons use `--no-aids` first, then add any of `--guide`, `--traction`, `--stability` and `--abs`. Add `--profile-gpu` with `--csv` to collect Metal stage timestamps. The benchmark uses a scripted driver at the controls and temporary state. It cannot establish keyboard or controller latency. The report tool’s `--race` flag validates all three phases and measures only the frames between lights out and the finish. The number of real-time frames required to reach the finish depends on the Mac and the display.

Use `--full-grid` only in an offscreen race to disable opponent geometry reduction in the main, shadow and rear passes. Both paths keep reduced geometry in the reflection probe. The [paired benchmark](../tools/grid_benchmark.py) alternates order and checks input, motion and timing-state parity before reporting medians. Its results measure offscreen GPU work. Use the displayed timestamps in a window run for screen cadence.

### Historical one-make Experto race in 0.5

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

### Historical field geometry on the M1 Pro in 0.4

The following runs used the arm64 Release build, a 16-inch M1 Pro MacBook Pro, macOS 26.6.2 and Xcode 27.2. Each offscreen process rendered 60 warmup and 300 measured frames at 1920 × 1080 with 4× MSAA, the exterior camera, daylight and the stands occupied. The scripted Filo V8 drove against Sport opponents. The two sample windows start four and 32 seconds from the grid. The table shows medians across three runs of each setting. The timing columns give the median and 95th percentile of each run in milliseconds. Triangle counts include all passes that submitted rival geometry.

| Field and section | Rival triangles, full → adaptive | GPU median, full → adaptive | GPU p95, full → adaptive |
| --- | ---: | ---: | ---: |
| One-make, start | 2,076,166 → 463,891 | 7.223 → 6.251 | 7.945 → 6.796 |
| One-make, Raidillon | 2,037,842 → 386,490 | 6.420 → 5.671 | 7.148 → 6.479 |
| Mixed, start | 1,856,545 → 450,671 | 7.160 → 6.408 | 7.809 → 7.014 |
| Mixed, Raidillon | 1,132,650 → 139,819 | 5.952 → 5.495 | 6.494 → 5.975 |

Run the comparison again with `python3 tools/grid_benchmark.py build/mixed-comparison --mixed` to reproduce the last two rows. All 12 pairs agreed on 60 recorded state fields for all 360 submissions per pair. Thermal state was nominal. Adaptive geometry reduced median GPU duration by 7.7–13.5% across these segments. This comparison only changes opponent geometry. It does not isolate the cost of the stands or estimate display FPS.

The CPU generates 9,017 seat records across 53 Spa blocks and 4,774 across ten Mount Panorama blocks. Bahía Clara has no grandstand audience. The `spectators_main` counter includes all instances in the blocks submitted to the main camera before depth testing. The `spectator_triangles` counter also includes the rear view. At the start the grandstand behind the player contributed a median 41,256 triangles to the mirror with none in the forward view. The Raidillon run submitted 1,098 seats in the main view.

### Historical display run before the crowd pass in 0.4

An earlier 0.4 build ran the mixed one-lap command above at 3456 × 2234, native scale, 4× MSAA, motion blur and bloom. This run already used the five AI drivers, adaptive geometry, reflections, contact shadows, tyre effects and race HUD. The seats were still empty. The simulation finished in 212.601 s with the test driver second. The display link requested 60 Hz with automatic latency. The preferred latency changed from one interval to two at submission 3,049. Status samples after startup reported a visible, unoccluded window with varying focus. Audio output was muted.

The race-only interval contained 12,737 submitted frames, 12,731 confirmed presentations and six dropped frames. The mean presentation rate was 59.880 FPS. There were 198 intervals above 20 ms and seven above 33.34 ms. Median and p95 GPU times were 10.265 and 14.431 ms. CPU encoding p95 was 1.658 ms and simulation p95 was 0.539 ms per submission. Peak footprint was 1,244.5 MiB with 732.6 MiB reported by Metal. Thermal state was nominal. The longest display interval was 58.33 ms. The callback-to-presentation median was 49.84 ms. This excludes input sampling and the physical display response.

These measurements do not establish sustained 60 FPS across all circuits, cameras, lighting conditions or devices. Different display scheduling, background load and thermal state affect the results.

### Historical offscreen lap with the stands occupied in 0.4

The 0.4 lap check used the same mixed field at 3456 × 2234, 4× MSAA and native scale with the grandstands enabled. The renderer consumed four physics steps per frame. The scripted driver finished second in 212.601 s. The race-only sample contained 12,757 frames and the thermal state stayed nominal. Metal feedback reported 13.868 ms median, 19.867 ms p95 and 23.263 ms p99 per submission. The p95 CPU encoding time was 0.768 ms. Advancing all six vehicles by four physics steps took 0.076 ms at p95. The process peaked at 1,220.3 MiB, including 702.6 MiB reported by Metal. GPU submissions overlap. These durations are not directly comparable to the foreground test or to an interval between displayed frames.

```sh
APP=build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --benchmark 12960 --warmup 90 --size 3456x2234 --track spa --car filo \
  --race --laps 1 --mixed-grid --no-hints --mute --csv build/spa-race.csv
python3 tools/medir.py build/spa-race.csv --warmup 90 --race --lap --output 3456x2234 --frames 12960
```

To inspect the menu, field, sector approaches and results in motion, generate the [30-second race preview](testing.md#captures-and-preview).
