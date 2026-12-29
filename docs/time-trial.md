# Time trials and corner analysis

Choose Mount Panorama, Bahía Clara or Spa-Francorchamps from the [garage](garage.md). Time trial is on by default. The [control table](../README.md#drive-your-first-two-timed-laps) covers driving and cameras. The game displays Spanish labels.

## Three clocks

1. **Lap time.** Cross the line to start recording. The cyan ghost follows your fastest valid recording at equal elapsed time, including a record from an earlier session. It can be ahead, behind or outside the view. Orange marks your position on the map. The cyan marker follows the reference. Use the cockpit mirror, the automatic exterior rear view or hold **V**. The ghost fades near your silhouette and has no physical contact or sound.
2. **Distance delta.** The main clock compares the first time both cars reached the same position. Green negative values mean time gained. Orange positive values mean time lost. A ghost can finish and disappear while its timing data remains available.
3. **Corner time.** The right panel compares just the last completed corner. Each recording starts at its own crossing of the corner entry. The live inset plays up to 3.25 seconds around the apex at normal speed. Driving continues. **I** toggles the inset. Rear view, telemetry and pause hide it.

![Cockpit at The Esses with the replay above the windshield](cabina-contrarreloj.png)

In this example the driver took 3.629 s through turn 12. The personal best took 3.691 s through the same gates. The driver gained 62 ms in that corner and was still 818 ms behind for the lap.

**G** cycles **Mejor personal** (default), **Vuelta anterior** and **Oculto**. The first mode looks up the saved record for the selected local profile, car, circuit, weather and [assist class](career.md#comparing-lap-times). Its ghost and split times are available on lap one after a restart. With no saved record, finish a valid lap to set one. A faster finish becomes the next reference. The other two modes compare against the last valid lap in this session, with the car hidden in **Oculto**.

**H** hides the HUD. The cockpit timer still shows lap, sector, time and delta. The stick is analog. Reverse brakes the car if it is still moving forward.

At speed the first 125 ms of keyboard steering are gentle, then the available angle grows to full input at 625 ms. When two keys overlap, the newest direction takes priority. Release the last direction to straighten the front wheels over 100 ms. If the rear is sliding, press the opposite key briefly to catch it. A new press interrupts the return immediately. These intervals refer to the [240 Hz simulation](testing.md#mac-keyboard-recovery).

## Review a braking zone

- **E** opens the last timed corner, including the last one from the previous lap before you have completed another. **F** opens the timing sheet. **Tab** switches between the current lap and the most recent complete result. The latter retains the references available at that finish.
- **W / S** or **↑ / ↓** select a corner. **A / D** or **← / →** jump to the largest gain or loss among corners completed in both runs. Ties at millisecond precision select the first. If no candidate qualifies, the selection stays where it is. The white point in the elevation profile marks the selected apex.
- The green and orange bars scale to the largest absolute difference. The active sector is cyan. Closed sectors show their final times and deltas.
- **Space** plays, freezes or continues a looping replay. Hold **A / D** to seek. **C** cycles trackside, chase, cockpit, quarter, hood and front views. **G** changes reference while preserving your replay position. The stationary trackside microphone produces a delayed pitch shift as the car passes. Seeking while paused is silent.
- **T** opens graphs for speed, brake, throttle and lateral offset at 65 evenly spaced stations. White is your lap and cyan is the reference. Rightward displacement is positive. The plan view labeled **TRAZADAS** uses equal horizontal and vertical scales. The orange bar marks the apex. Each dot follows its recording's time from entry. The table compares entry, apex and exit speeds.
- **F** returns to the sheet. **P** or **Esc** resumes driving. The simulation and lap clock stop during analysis. Replay has its own clock.

## Repeating one corner

Press **F** in a timed session, choose a completed turn and press **Enter**. **D** selects the largest comparable loss. Practice uses a complete local snapshot from the approach, including wheel motion, tyre heat, energy, suspension and speed. The original lap stays suspended. The coach can compare against your own passage, a local record, the previous lap, an instructor or a compatible downloaded rival. Another driver's recording is a reference path. It never supplies a vehicle state to the physics integrator.

Match the indicated braking distance and offset. The first sustained brake input over the threshold marks your braking point. The result separates entry and exit deltas, compares apex and exit speed, and suggests one change. The suggestion is a testable adjustment based on the selected reference. It does not establish a unique cause for the loss.

The Mac report aligns 65 first-passage samples at equal distances. White follows the practice attempt, cyan the target. The orange apex marker stays at the same station on the map and speed plot. The highlighted interval spans one quarter of the measured corner. Its number is the change in the time gap within that interval, which can differ from the whole-corner deficit. When every quarter is within 25 ms, the report shows **Ritmo estable**. The compact touch report gives the start and end distances.

Press **R** to repeat the same approach, **G** to hide or show the reference, or **P** to return to the sheet. A crash, prolonged excursion, reversal or timeout ends the attempt. A practice attempt does not replace the original lap or earn credits. The [school](career.md#driving-school) supplies nine independent practice scenarios for a new profile.

## Example at The Dipper

![Second lap timing sheet identifying the largest loss in turn 14](tiempos-sector.png)

The [scripted drive](testing.md#captures-and-preview) took 3:17.992 and 3:18.983. The timing sheet shows a loss of 991 ms, including 903 ms in sector one. It subtracts the rounded readings so the splits add up to the displayed total. Full-precision crossing times decide which lap to store as the record. The largest isolated corner loss was turn 14. Choose **D** in the timing sheet, then **Space** and **T**.

![Track plan and speed comparison for turn 14](analisis-dipper.png)

The red car entered at 61 km/h against 62 km/h for the ghost. It lost 87 ms to the apex and another 60 ms by the exit. These add to 147 ms. The 97 ms at the cursor refers to the specific replay instant shown. The graph compares speeds at equal track distance. To keep displayed totals consistent the second split is the difference between the rounded readings.

## Extended gamepad

On track, **X** opens timing, **D-pad up** replays the last corner, **right** toggles the inset and **Y** changes the ghost. In pause, **up** opens the garage, **left / right** switch track, **LB** switches mode, **RB** changes lighting and **A** starts a new session.

In the sheet use **up / down** to select, **left / right** for the largest gain or loss, **X** to change lap and **A** to play. During replay **A** pauses or continues, **left / right** seek, **X** toggles graphs, **RB** cycles cameras and **B** returns. **Menu** resumes driving.

## Lap validity and records

The timer interpolates crossings within 1/240 s steps on the 3D centerline. A corner spans 65 m before to 55 m after its selected apex. Overlapping windows split at the midpoint. Straights can remain outside those windows. The three sectors cover the complete lap.

Reversing consumes time. First crossings remain on the graph and crossing direction prevents repeated credits at the line. Recovery with **R**, a jump over 2 m in one tick, or a lap exceeding 20 minutes invalidates the recording. Timing starts over on the next forward crossing.

During a timed lap, leaving the course with all four tires for **250 ms** invalidates the lap. The local road width includes the widened sections of the start straight. Kerbs count as part of the course. The check allows an extra 18 cm beyond each kerb for tire overlap. All four tire centres must stay beyond that margin for 60 consecutive simulation steps. Bringing one tire back in bounds resets the count. Braking, wheel lift and pausing do not advance the count on their own.

An invalid lap earns no reward and cannot replace a saved ghost. The next forward crossing starts a fresh lap even if the limit was reached on the crossing itself. The last valid lap remains available for comparison without showing another save notification. The rule applies to live time trials from the start of the clock. Approach runs, practice, races, replays, and earlier saved records are unaffected.

Recordings contain poses at 120 Hz plus interpolated line crossings. Wheel, steering, suspension, input and contact data allow replay and audio to follow seeks. Preallocated slots retain current, previous and comparison data while a separate slot protects pending saves.

Every completed valid timed lap saves in the background. **Tiempos** in the [garage](garage.md) shows all laps for the active driver, car, track, weather and [assist class](career.md#comparing-lap-times). Open any row for sector and corner times. The fastest lap keeps its 120 Hz trajectory as a personal ghost. Practice, captures and benchmarks are isolated from personal records.

If a second session sets a faster time while you drive, the next successful lap save checks that result and updates **Mejor personal**. An exact tie keeps the recording saved first. **Vuelta anterior** still follows your own last valid lap.

Interactive sessions write to the system SQLite database in the app's Records directory. Each transaction commits the timing data and any new best recording together. The game validates old ADGH0003 ghosts before a one-time import to the first driver's Bruma S6. The [storage guide](garage.md#local-storage-and-migration) explains the paths, save messages and backup procedure.

## Offline lap review

Close the game after saving a valid personal best. Run [Telemetria.command](../tools/Telemetria.command) on the same Mac. It reads the selected profile in read-only mode. Choose a lap by number and open `Telemetria.html` in the new `Vuelta-` folder. Python 3.9+ and a browser with JavaScript are sufficient. The review works offline. The launcher keeps results under `build` in a source tree or alongside a standalone copy.

- Drag on the graphs, click the car's recorded path or use the distance slider with the keyboard. The three traces show ground speed, brake and throttle. The first two are overlaid with a dashed trace when comparing two laps. The vertical dashed lines mark recorded sector crossings.
- Select a braking zone to see the entry and release speeds. A zone starts at 15% brake. Applications separated by at most 6 m merge into one. Ignore zones shorter than 5 m. The comparison finds the nearest reference onset within 75 m. For the change in time it starts 10 m before the earlier onset and ends 45 m beyond the later release, clamped to the lap. The result can include another turn. Treat it as a place to investigate.
- Save one review before trying to beat it. In the next report select **Comparar con CSV** and the earlier `vuelta.csv`. The signed gap uses time in the open report minus reference time at equal station. Positive means slower. Reversing does not erase a first crossing.
- External references need an unquoted comma-separated header with `time_s,distance_m,speed_kmh,brake`, decimal points and a 0–1 brake signal. Use the same direction and course stationing. The viewer accepts up to 400,000 rows, 48 MiB, one second between samples and 0.25% length mismatch. It removes the reference time origin and scales station to the finish. Similar total distance alone does not guarantee alignment.

The [exporter](../tools/telemetria.py) checks the recorded checksum, tape layout and time axis. The CSV preserves the 120 Hz samples and the interpolated finish. Local x and z are the ground plane. Rack angle and yaw rate use radians and radians per second. The chart resamples by station. These files include driving data. Neither contains the driver's name, credentials, wallet or file paths. They cannot be submitted as verified league results.

```sh
python3 tools/telemetria.py --list
python3 tools/telemetria.py --lap 1 --out build/Vuelta-1
python3 tests/test_telemetria.py build/compat/exchange_tests -v
```

Use `--database /path/to/Autodromo.sqlite3` for an offline copy of a version 11 record book. Only personal bests of the selected profile are listed. A new output directory is required to keep previous reports intact.
