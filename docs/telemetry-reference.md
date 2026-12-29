# Checking the car and driver against lap data

The `lap_trace` tool drives an isolated qualifying lap using the expert opponent controller, a selected setup and the normal 240 Hz simulation. It reports speeds, inputs, gears, engine speed, wear, remaining fuel and four tire pressures at 30 Hz. The logger also exports acceleration in g, steering angle, yaw rate, lateral offset and four tread temperatures. No poses are injected. The controls and speeds are samples at the physics ticks immediately after the two line crossings. Crossing times are interpolated.

## Steering response against measured motion

Tobias Schulz and Fadi Snobar, [Multi-Surface Driving Maneuvers: A Dataset from Standstill to Vehicle Dynamics Limits](https://doi.org/10.35097/44a91t97pmnha1k9), Karlsruhe Institute of Technology, 2026, v1. The [KIT data and metadata](https://radar.kit.edu/radar/en/dataset/44a91t97pmnha1k9) and the adapted numerical comparison below are available under [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). Changes include channel selection, resampling, geometry scaling and the computation of errors against the game. No source files from the measurements are in the game or its source archive.

Download the uncompressed TAR archive from KIT. The v1 archive used for this comparison had SHA-256 `26b243242d51ac5bf1dc9a9a520690434692ffc333f8a41cdae80e1e5a8e752e`. A single `dynamic_driving_asphalt_a_3.mat` also works. Python reads a limited subset of little-endian MAT v5 data in memory. It checks the clocks and object layout, never runs MATLAB code and needs no external library.

```sh
cmake --build --preset compat --target rack_trace
python3 tools/kit_telemetry.py ~/Downloads/measurements.tar --run 3
python3 tools/kit_telemetry.py ~/Downloads/measurements.tar
python3 tests/test_kit.py build/compat/rack_trace
```

Only two quantities from the test car command the simulation. The rack receives the nearest 1 kHz nominal steering sample at each 240 Hz tick. The pedal controller tracks a centered 101-sample mean of the optical longitudinal speed. The 183-second record has the largest measured clock drift, 2.61 ms. The steering sign is positive to the left in the CSV. The rack target is `atan(2.68 / 3.00 × tan(delta_stm_rad))` limited to ±0.552 rad, preserving the low-speed geometric curvature for the Arco's shorter wheelbase. A9 includes 4.73 seconds in reverse and uses the normal gearbox interlock. Only measured speed enters the speed controller, including its centered target derivative. Yaw rate, lateral acceleration and coordinates are reserved for scoring. The virtual car starts from rest on a level dry pad and uses production dynamics, wheel input filtering and ABS.

For other inputs use `build/compat/rack_trace arco --touring < inputs.csv > response.csv`. The input header is `tick,speed_mps,rack_rad`. Supply between one second and fifteen minutes of zero-based consecutive samples at 240 Hz. Omit `--touring` for Mixto. The response at tick n is measured before integrating command n. The FFB column is a normalized command at a fixed gain, independent of the measured steering-link forces. Steering wheel torque would need separate instrumented verification.

The new **Turismo** compound was tuned on A3 only. After an exploratory sweep the fine grid had 448 dry combinations. The chosen friction multiplier of 0.74 and front/rear initial force slopes of 17 and 24 per radian minimize the sum of yaw and lateral errors normalized to the standard compound within that grid. The wear and wet curves are gameplay assumptions. The original Mixto remains the default. A3 is listed separately from all eight other dry dynamic asphalt A drives. Each scored observation is a 20 Hz sample with measured forward speed at least 4 m/s and absolute measured steering below 0.45 rad. Reported errors are root mean squares. The pooled result uses individual samples, giving longer recordings more weight.

| Drive | Samples | Yaw Mixto (rad/s) | Yaw Turismo | Lateral Mixto (m/s²) | Lateral Turismo | Speed Mixto (m/s) | Speed Turismo |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| A3 calibration | 1,578 | .05014 | .03209 | .45653 | .30254 | .01588 | .01625 |
| A1 | 3,381 | .05405 | .02279 | .76403 | .57492 | .03056 | .03110 |
| A2 | 180 | .03610 | .02288 | 1.85661 | 1.72849 | .04698 | .04819 |
| A4 | 833 | .04474 | .03634 | .55177 | .63272 | .34481 | .36819 |
| A5 | 1,450 | .05329 | .03199 | .51862 | .29802 | .01612 | .01648 |
| A6 | 989 | .03427 | .03514 | .29377 | .36005 | .01873 | .01920 |
| A7 | 1,747 | .06185 | .03852 | .77120 | .40789 | .02184 | .02230 |
| A8 | 984 | .04778 | .03658 | .47670 | .38613 | .02441 | .02465 |
| A9 | 483 | .03353 | .02786 | .52548 | .59198 | .03383 | .03425 |
| All except A3 | 10,047 | .05139 | .03145 | .68535 | .53283 | .10237 | .10902 |

The pooled errors drop 38.8% in yaw rate and 22.3% in lateral acceleration. A6 gets worse on both, A4 and A9 on lateral acceleration, and speed error increases slightly overall. See the sensor comparison below for the A2 acceleration residual and the A4 speed residual. The speed residual measures controller tracking, not an independent prediction of power or acceleration.

The final two output columns check sensor selection against a local metric approximation of displacement over 400 ms from rear-axle GNSS. The comparison uses mean optical longitudinal speed (`v_x_cor_mps`) and, where available, the supplied `v_cog_mps`. On A3 the errors are 0.084 and 1.268 m/s respectively. On A8 the latter is closer (0.064 vs 0.082 m/s). Keep the optical channel for every drive to avoid switching instruments based on the result. The GNSS chord, the speed magnitude and the longitudinal component diverge during turning and slip.

The measured rear-wheel-drive Hyundai IONIQ 5 weighs 2,254 kg with 2,193 kg·m² yaw inertia in the dataset. The fictional Arco E weighs 1,670 kg with 2,370 kg·m² yaw inertia. Equal lateral acceleration requires different tire forces, and equal yaw moment produces different angular acceleration. Sensor locations differ too. The comparison uses `w_z_cor_radps` and a centered 101-sample mean of rear-axle `a_y_ra_mps2` against the simulated body response. The tests establish the magnitude of the errors under these inputs. They cannot certify a particular real tire, vehicle, steering rack or a wet setup.

### Rear-axle sensor and rolling starts

Run `python3 tools/kit_telemetry.py ~/Downloads/measurements.tar --sensors` for a second comparison. This is a diagnostic prompted by the A2 and A4 residuals above. Both protocols use the same nine runs and the same tire parameters. The second check is exploratory and has no new holdout set.

**Initial speed.** A4 begins at 4.183 m/s. A simulated start at rest explains most of its initial speed error. With `--sensors`, a first target of at least 0.5 m/s in magnitude triggers a straight approach at constant target speed using the normal pedals for `3 + 0.33 × |speed|` seconds. This applies to A4 and A1 (2.872 m/s). The approach runs before tick zero. No measurement is dropped. The production car supplies the wheel speeds, temperature and other state at entry.

**Sensor position.** The original lateral G signal is filtered for the cockpit. To compare with a sensor at the rear axle, the diagnostic computes the simulated velocity at a point 1.39 m behind the centre of mass. It subtracts the product of yaw rate and rear axle distance from the rightward component, then rotates the velocity into world coordinates. The change in velocity over a tick projected on the midpoint left axis gives the acceleration after division by tick length. With `--sensors`, `rack_trace` appends this interval quantity as `rear_ay_mps2`. For scoring, the script averages 12 intervals on each side of a sample, corresponding to the 100 ms reference window. Both averages use only available readings at the file ends.

| Selection | Lateral Mixto (m/s²) | Lateral Turismo (m/s²) | Speed Mixto (m/s) | Speed Turismo (m/s) |
| --- | ---: | ---: | ---: | ---: |
| A2 | .89014 | .84003 | .04698 | .04819 |
| A4 | .86894 | .97009 | .04354 | .04486 |
| A6 | .33734 | .39766 | .01873 | .01920 |
| A9 | .99824 | 1.06219 | .03383 | .03425 |
| All except A3 | .66738 | .53316 | .02791 | .02848 |

The change in measurement reduces the A2 Turismo lateral RMSE from 1.72849 to .84003 m/s². It increases that residual on A4, A6 and A9. The pooled yaw-rate RMSE stays at .05139 and .03145 rad/s to five decimal places. In this second protocol the pooled lateral residual is 20.1% lower on Turismo than on Mixto. The comparison still uses a flat handling pad, estimated steering geometry and different vehicles.

## Flat-course checks against instrumented road tests

```sh
cmake --build --preset compat --target handling
build/compat/handling > build/handling.csv
```

The benchmark uses the normal tires, suspension, drivetrain, 240 Hz controls and ABS in both directions on a 300 ft diameter circle, plus a separate 6.2 km level straight. Use the figures below as external checks at several performance levels. The fictional Cala is a light four-cylinder coupe. The Filo is a 1,280 kg V8 track prototype. The measurements from *Car and Driver* are from road cars of different mass, geometry, driven-axle loads, tires, gearing and aero balance. The 911 uses a different weight distribution and gearbox. Direct parameter identification would also need synchronized wheel speed, torque, pressures and steering data.

| Car | 60 mph (s) | 100 mph (s) | Quarter mile (s) | 70–0 (ft) | 100–0 (ft) | Skidpad (g) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| [2022 Toyota GR86 Premium](https://www.caranddriver.com/reviews/a37322814/2022-toyota-gr86-drive/) | 5.4 | 13.8 | 14.0 | 156 | 325 | 0.98 |
| Cala R4 | 5.561 | 14.043 | 14.053 | 167.39 | 329.01 | 0.962 |
| Bruma S6 | 3.932 | 8.231 | 11.956 | 153.32 | 297.45 | 1.058 |
| Arco E | 3.876 | 7.756 | 11.763 | 143.20 | 280.62 | 1.153 |
| Filo V8 | 3.194 | 5.901 | 10.601 | 132.75 | 251.87 | 1.232 |
| [2023 Porsche 911 GT3 RS](https://www.caranddriver.com/reviews/a44903120/2023-porsche-911-gt3-rs-test/) | 2.7 | 6.6 | 10.9 | 133 | 251 | 1.16 |

Follow the [published VBOX procedure](https://www.caranddriver.com/features/a32018270/how-we-test-cars/) for the comparison conventions. Above, acceleration omits the first measured foot of rollout. The CSV also includes rollout duration and 0–100 km/h from actual rest. The trap column is the instantaneous speed at 402.336 m. Brake at the first physics step past the entry speed, including control lag. Correct distance by the squared speed ratio, keep five consecutive runs, drive one rolling mile for cooling before the sixth stop and report the second shortest. Apply this rule to both entry speeds. On the skidpad the controller takes a run-up, times a complete lap between interpolated azimuth crossings and rejects laps that fail to straddle the circle with both axles. Nine speed refinements per direction estimate sustained lateral acceleration. Results depend on the controller's ability to stay on line.

Originally a small increase past the slip threshold released ten percent of caliper pressure in one tick. Progressive release reduced the Cala's 70 mph stop from 177.40 to 167.39 ft, still 11.39 ft longer than the GR86. The Filo's 70 mph stop dropped from 141.75 to 132.75 ft. Peak venting remains available before the asphalt slip peak. The Filo's stronger high-speed acceleration and 0.072 g higher sustained lateral result show where these different vehicles diverge. The simulations use no wind, a static surface, an automatic gearbox and all three electronic aids. The magazine figures are aggregate measurements. They cannot resolve transient response or the accuracy of any single virtual sensor.

### Live tests in the garage

Open **Carrera → Tienda** or **Taller** and select **Pruebas** with J, the X button or touch. C cycles the surface. On a pad press X again to change the surface and B to return. The graph shows the first ten seconds at full throttle. The four readouts show 0–100 km/h from rest, one cold 100–0 km/h stop, a clockwise skidpad run and front-left rotor temperature after three consecutive 100–0 km/h stops. These shorter runs are independent of the benchmark's six-stop convention.

The table compares the current build to stock. Select an upgrade in the store to isolate the effect of that part with all other settings held constant. The test uses a fresh car with the requested fuel load, forced automatic shifting and all three driving assists. The exercise never awards points, equips an unpurchased part, changes session weather or consumes the driver's fuel. A worker keeps up to 24 recent results and checks the exact setup and surface before drawing them.

## Spa-Francorchamps · LMGT3

Use the [FIA WEC Spa briefing](https://fiawec.alkamelsystems.com/Results_NoticeBoard/13_2025/03_6%20Hours%20of%20Spa/007_Doc%207%20-%20BRIEFING%20NOTES.pdf) distances of 2,243.5 and 5,112.7 m. These are also the timing gates in `Track::sectors`. Interpolate the clock at each crossing on the unshifted distance axis. The grid start offset does not apply to a flying lap. The reference laps below come from the [LMGT3 qualifying sector report of 9 May 2025](https://fiawec.alkamelsystems.com/Results/14_2025/03_SPA%20FRANCORCHAMPS/597_FIA%20WEC/202505091440_Qualifying%20LMGT3/23_Analysis_Qualifying%20LMGT3.PDF). Each row is a single lap. All times are seconds.

| Entry | S1 | S2 | S3 | Lap |
| --- | ---: | ---: | ---: | ---: |
| Ford 88, lap 3 | 39.852 | 63.821 | 35.717 | 139.390 |
| Ford 77, lap 6 | 39.707 | 64.340 | 35.710 | 139.757 |
| Filo V8, standard | 44.524 | 73.674 | 39.456 | 157.654 |
| Filo V8, soft | 43.448 | 70.685 | 38.060 | 152.194 |
| Filo V8, qualifying build | 42.193 | 68.185 | 36.847 | 147.225 |

The fictional stock car and expert controller together lost 9.33 to 9.85 seconds in sector two, over half the full-lap gap. The qualifying build reduced the sector deficit to 3.84–4.36 seconds. The stock car reached 273.98 km/h in the exported samples. That maximum can occur anywhere around the lap, so the analysis keeps it separate from the speed trap.

## Mount Panorama · GT3

The [Bathurst 12 Hour practice 7 report of 1 February 2025, page 7](https://www.intercontinentalgtchallenge.com/documents/notice/3692/MOUN_01-02-2025_1025_Practice_P7_12H_STD_P_1.pdf#page=7) provides an independent check at a second circuit. The game uses gates at 2,414 and 3,939 m and an [approximate control line](mount-panorama.md). The full-lap difference is more reliable than the individual sector differences.

| Entry | S1 | S2 | S3 | Lap |
| --- | ---: | ---: | ---: | ---: |
| Mercedes-AMG 222, lap 23 | 50.297 | 31.528 | 40.875 | 122.700 |
| Mercedes-AMG 77, lap 25 | 50.617 | 31.791 | 41.116 | 123.524 |
| Filo V8, standard | 55.008 | 39.480 | 42.615 | 137.103 |
| Filo V8, soft | 53.337 | 37.896 | 41.481 | 132.713 |
| Filo V8, qualifying build | 51.907 | 36.609 | 40.694 | 129.209 |

The qualifying build was 5.69–6.51 s slower over the whole lap. It lost 4.82–5.08 s in the middle sector and gained 0.18–0.42 s in the last one. Increasing power across the board would also accelerate the part of the lap where the simulation was already faster. The next useful measurements are speed, line, steering and braking traces across the mountain in comparable GT machinery.

Hardware, weather, setup, grip, driver choices, line geometry and the short approach to the flying lap all influence these differences. The qualifying build is available to the player. It uses all three upgrades, soft tires at 195 kPa, 7 L of fuel, springs at +1, wing at +2 and the fine adjustments in [the trace tool](../tools/Trace.cpp). No extra forces or speed corrections are applied.

```sh
cmake --build --preset compat --target lap_trace
for trial in stock soft qualifying
do
    build/compat/lap_trace assets filo "$trial" > "build/spa-$trial.csv"
    python3 tools/compare_lap.py --lmgt3 "build/spa-$trial.csv"
    build/compat/lap_trace assets filo "$trial" --bathurst > "build/bathurst-$trial.csv"
    python3 tools/compare_lap.py --bathurst "build/bathurst-$trial.csv"
done
python3 tests/test_telemetry.py -v
```

The sector test rejects partial laps, missing surveyed distances, non-monotonic station samples and timing gaps. Its reference data are public timing measurements. They do not measure tire loads, hydraulic pressure or the forces at the steering column.

## Tire, setup and control sensitivity

At Spa, on the same dry track with the same approach and driver, soft tires cut 5.460 s from the lap and 2.989 s from sector two. The remaining sector-two gap to the GT laps was 6.34–6.86 s. The medium skill setting added 7.439 s on the standard tire. These trials change the driver's target speeds through the available grip and braking model. They cannot isolate the physical tire from the controller response.

| Filo trial | Lap (s) | S2 (s) | Peak (km/h) | Use (L) | Most worn tire |
| --- | ---: | ---: | ---: | ---: | ---: |
| Expert, stock | 157.654 | 73.674 | 274.00 | 3.831 | 11.6% |
| Sport, stock | 165.093 | 78.126 | 274.18 | 3.828 | 11.0% |
| Beginner, stock | 203.007 | 98.559 | 230.58 | 3.111 | 5.8% |
| Endurance | 155.742 | 72.581 | 274.50 | 3.848 | 7.8% |
| Soft slick | 152.194 | 70.685 | 275.48 | 3.885 | 29.3% |
| Rain tire on dry asphalt | 162.634 | 76.421 | 272.57 | 3.830 | 46.8% |
| Maximum wing | 156.336 | 72.858 | 271.61 | 3.878 | 11.2% |
| Minimum wing | 158.735 | 74.510 | 276.19 | 3.809 | 11.9% |
| 7 L at the start | 157.186 | 73.445 | 275.36 | 3.807 | 11.5% |
| Qualifying build | 147.225 | 68.185 | 281.92 | 4.057 | 30.0% |

The matrix takes its peaks at 240 Hz. The exported trace samples at 30 Hz. Fuel covers only the flying lap. Wear includes the 230 m run-up. The race tire kit, cold pressures and tuned build have separate rows in the output.

```sh
build/compat/lap_trace assets filo --matrix > build/stints.csv
build/compat/lap_trace assets filo soft > build/sim-spa-soft.csv
python3 tools/compare_lap.py --lmgt3 build/sim-spa-soft.csv
cmake --build --preset compat --target stint_sweep
build/compat/stint_sweep assets > build/strategy.csv
```

The optional sweep drives six vehicles in each of 96 races. Three-lap runs take an early stop with standard tires. Five-lap runs deliberately start the test driver on the wrong compound for a changing or fixed surface and use a late stop. Append `--quick` for the twelve long runs with a moving front. The process returns failure on a retirement, missed stop, recovery, pit contact, speed violation or inaccurate parking. Two contacts between the same cars less than a second apart count as one incident. The impulse solver continues to process every contact.

The race CSV includes `mu_fl` through `mu_rr`, available tire force divided by normal load after surface, temperature, damage, wear, water, slip and load sensitivity. An unloaded patch reports zero. `compound` and `pit_compound` use 0 for mixed, 1 for endurance, 2 for soft and 3 for rain. `range_m` estimates distance left, `goal_m` is distance to the planned service lap or finish, and `energy_per_lap` is in litres or kWh. The first estimate blends 1.5 km of expected consumption with the actual stint. `forecast_film` covers 35 seconds ahead. `incidents` counts the driver's vehicle contacts and `depleted` marks fuel or charge exhaustion while coasting remains possible.

## Reproduce the OpenF1 check

From a built tree, replace `compat` with the chosen preset. These commands fetch public measurements only when explicitly run. No recordings leave the computer.

```sh
build/compat/lap_trace assets filo > build/sim-spa.csv
curl --fail 'https://api.openf1.org/v1/laps?session_key=9574&driver_number=44' -o build/spa-laps.json
curl --fail 'https://api.openf1.org/v1/car_data?session_key=9574&driver_number=44&date%3E=2024-07-28T14:02:25.000Z&date%3C=2024-07-28T14:04:14.000Z' -o build/spa-44.json
python3 tools/compare_lap.py build/spa-44.json build/sim-spa.csv --openf1-laps build/spa-laps.json --align-source
```

The [OpenF1 car data and laps endpoints](https://openf1.org/docs/) supply observations for the [2024 Belgian GP, lap 33 of car 44](https://api.openf1.org/v1/laps?session_key=9574&driver_number=44&lap_number=33). The example is an F1 car and a fictional production-based GT. Use this as a geography and speed-profile check. The fictional GT has different power, drag, cornering load, tires and braking capability. These data cannot validate its absolute dynamic response.

## Measurement

On 2026-12-29 the reference contained 401 samples including the interpolated endpoints, with a longest interval of 1.041 s. Trapezoidal integration of speed gives 6,936 m for the lap. The comparison normalizes this to the 7,004 m surveyed centreline. The optional `--align-source` uses the first hairpin minimum as a single datum at 232 m, a shift of 151.2 m. No per-turn alignment is performed. Omit it to see the unaligned errors. Coincidence at La Source is excluded from independent checks. The remaining four local speed minima were within 17 m of the measured reference after that single alignment.

| Corner | Speed minimum location error in m | Brake onset error in m | Reference minimum in km/h | Filo minimum in km/h |
| --- | ---: | ---: | ---: | ---: |
| La Source (datum) | -5.5 | -9.7 | 80 | 50.9 |
| Les Combes | -16.5 | -78.7 | 154 | 69.9 |
| Bruxelles | +2.6 | -19.9 | 109 | 77.9 |
| Fagnes | +5.2 | -31.9 | 161 | 106.8 |
| Bus Stop | +7.7 | +3.9 | 75 | 50.8 |

Negative distance means earlier on the course. Braking starts at the first sample over 15% brake in the preceding 280 m, with the measured switch encoded as zero or one. The speed minimum search uses a 115 m window either side of the corner. Multi-apex turns, line choice and the sampling interval all introduce uncertainty. The alignment raises speed correlation from 0.483 to 0.861 at 5 m intervals. Mean absolute speed error is still 76.84 km/h. Measured lap time is 106.653 s and the Filo takes 157.654 s. The earlier braking at Les Combes remains particularly visible.

## Other vehicles

To use an actual comparable GT logger, export one complete lap to CSV with columns `time_s,speed_kmh,brake,distance_m`. Time starts at zero, brake is normalized between zero and one, and distance is optional. Run `python3 tools/compare_lap.py measured.csv build/sim-spa.csv`. Use the same start line, compound, weather and vehicle specification when calibrating. Collect repeated runs and a separate holdout lap before changing tire, aerodynamic or brake coefficients.
