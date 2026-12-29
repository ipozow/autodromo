# Vehicle dynamics

Every vehicle runs the same 240 Hz solver. The driver, a recorded input stream
or an AI driver supplies steering and pedals. The simulation owns wheel angular
momentum, contact loads, body motion, battery charge and damage. The renderer
interpolates the last two poses.

The four cars are original game designs. The tests establish repeatability
and qualitative behaviour. The [steering reference](telemetry-reference.md)
uses measured data from another vehicle and separates the calibration run
from the comparison runs. There is no manufacturer calibration for these
cars or validated crash reconstruction. Historical comparisons below
describe the configurations and software builds used at the time.

## Tyre life, setup and fuel

[Setup.hpp](../src/sim/Setup.hpp) defines per-car equipment, the initial fill,
cold gauge pressures, tyre compounds, brake distribution, damping rates,
anti-roll distribution, differential locking, final drive, springs and
aerodynamic load. See the [workshop guide](weekend.md#set-up-the-car)
for units, ranges and controls. A timed session selects the stock chassis
and powertrain with the driver's choice of shift controls.

Each tyre has separate tread and carcass temperatures. The slower carcass
temperature governs pressure, using absolute temperature and a nominal
constant volume at 22 °C. Punctures vent towards zero gauge pressure.
Sliding and a fraction of rolling work drive the wear estimate. Hot tread,
underinflation, water film and compound alter its rate. The initial 22%
of life has no wear-related grip reduction. After that the loss grows
quadratically to 26% at full wear. The pressure penalty is bounded
separately. These are game tuning parameters. A pit visit replaces the
tyres. Recovery preserves the used set.

Combustion cars integrate a rate in litres per hour from delivered work,
throttle and engine speed. The changing mass feeds suspension load,
inertia and impact response. The electric model keeps its separate
energy and regenerative braking path. Fuel depletion cuts drive. The
manual clutch decouples torque continuously, including during a gear
change. The interlocks and the feedback model are tested independently
of hardware.

## Chassis contact and rollovers

[Collision.hpp](../src/sim/Collision.hpp) constructs an oriented box
from the road slope, body attitude and heave. Pair separation uses six
face axes and up to nine edge cross-products. Height separation can
reject a pair whose footprints overlap. When both suspensions support
the cars, the resolution favours a lateral separation. The impulse at
the point of contact couples translation and angular response through
[ContactDynamics.hpp](../src/sim/ContactDynamics.hpp).

A terminal lateral impact exceeding a lateral velocity change of
19.5 m/s can trip a car into free motion. The transition carries over
the centre of mass, orientation and velocity. [Collision.cpp](../src/sim/Collision.cpp)
advances a unit quaternion, gravity, drag and angular damping at 240 Hz.
Body corners support the chassis against the road and barriers, even on
its roof. Other vehicles still collide with it. The ordinary tyre
integrator is suspended during the tumble. A terminal impact still ends
the run. The trip rule, hull and dissipation are approximations. A
moderate crest continues to use the road-relative suspension.

## Contact over slopes and banking

The road renderer and suspension use the same pair of transverse sections
on Mount Panorama and Spa. The nearest centerline chord can switch abruptly
on a bend. [RideSurface.hpp](../src/sim/RideSurface.hpp) instead locates the
sample between the two cross sections and interpolates height with a cubic
Hermite curve. Each section has one slope shared by its two neighbors.
The slope accounts for changes in bank and the shorter path on the inside
of a bend. The chassis reference plane uses the same sections and also
changes continuously in value and first derivative.

Each wheel receives the elevation relative to that plane plus the original
kerb profile. A reset initializes the four hubs against the same surface.
Wheel lift can still reduce normal load to zero. The tire then carries no
longitudinal or lateral force. Lap timing, wall geometry, surface labels and
track limits keep their existing projections.

This is a smooth ride model of a triangulated road. In a separate geometry
check, five positions along each strip and seven across it gave 143,360
samples per surveyed circuit. The absolute difference from the rendered
asphalt at the 95th percentile was 0.56 mm at Mount Panorama and 0.48 mm
at Spa. Local maxima on the diagonals of banked strips were 10.78 and
7.17 mm respectively. The renderer still fits the tire to the actual
asphalt triangles.

### Contact regression

Run `build/release/vehicle_features_tests assets`. The `surveyedRide`
test checks height and slope across all section joins at the centerline
and both edges. It drives The Dipper and the Bus Stop with fixed steering
and pedal inputs at 240 Hz. The 144 runs cover four cars, dry and rainy
weather, three starting offsets and three pedal sequences. Entry speeds
are 33 and 31 km/h respectively. A run lasts 1.8 seconds after entry and
stays entirely on asphalt.

| Maneuver | Wheel contact losses before / after | Largest load change per tire per tick | Largest lateral force change per tick, divided by weight |
| --- | ---: | ---: | ---: |
| The Dipper | 445 / 0 | 7,682 → 54 N | 0.1591 → 0.0085 |
| Bus Stop | 730 / 0 | 6,483 → 66 N | 0.5657 → 0.0126 |

A contact loss counts a transition from positive load to zero on one wheel.
The lateral measurement sums tire forces in the chassis frame before any
instrument smoothing. The comparison uses the earlier nearest-chord height
and the shared section model with identical inputs. A separate
`kerbUnload` test takes the Filo V8 over each side of Conrod Straight at
55 km/h. The driver brakes while countersteering. At least one tire must
stay unloaded for 100 ms, and all four must return to loaded asphalt.

## Catching a slide

Lift the accelerator enough to stop spinning the rear tires. Steer toward the
direction the rear has stepped out and unwind as the rotation slows. Holding
the correction too long can still start a slide the other way.

Each tire has a load-sensitive force budget. The wheel solver shares it between
longitudinal force and cornering. When the driven wheels spin, less of that
budget remains for cornering. Contact forces also fall past peak slip. At
high speed, a driver who requests opposite lock gets extra steering travel.
As yaw settles, the same control has finer resolution near the catch point.
When the driver releases a sampled key, its steering demand stops at the
next physics step. A tap that starts and ends between two samples still
produces a brief, interruptible impulse of up to four ticks. The rack returns
to center within 24 physics ticks of the release sample, including that
impulse. Chassis rotation can continue after the front wheels straighten.

### Recovery regression

The `catchWindow` test in [maneuver_tests.cpp](../tests/maneuver_tests.cpp)
uses a dry Bahía Clara straight, both turn directions, keyboard and analog
inputs and all assists disabled. Entry speeds are 75, 95 and 115 km/h.
Holding full power induces slides of 4°, 6°, 7° or 8°. The test omits an
entry if it cannot reach that angle on asphalt within 320 ticks.

From every reached entry it lifts the throttle, waits 0, 50, 100, 150 or
200 ms and then requests opposite lock for 30 to 86 ticks in eight-tick
increments. Analog input is 85% of available travel. A recovery requires all
wheels to stay on asphalt, no contact, less than 2° of sideslip and less than
0.24 rad/s of yaw rate at 600 ms.

| Model | Recovered at revision `3729293` | Recovered with this change | Attempts |
| --- | ---: | ---: | ---: |
| Cala R4 | 752 | 1,320 | 1,760 |
| Bruma S6 | 576 | 1,230 | 1,920 |
| Filo V8 | 745 | 1,286 | 1,840 |
| Arco E | New car | 1,306 | 1,920 |

The comparison uses the same scripted sweeps against the original three-car
solver and the updated solver. These counts describe the chosen maneuver,
including corrections that are deliberately too brief or late. They do not
estimate player success rates.

#### Room to recover the Filo V8

Repeat the dry `catchWindow` keyboard case from station −54 m at Bahía
Clara. Start 4.9 m off center, opposite the turn. Accelerate to 115 km/h,
then hold full power with the same unmetered pedal as the test. Hold the
turn arrow for 219 or 279 ticks. Lift, immediately press the opposite arrow
for 54 ticks and release it. Leave the pedals released. Inspect both
directions 144 ticks after the lift.

At 219 ticks the car had 5.8° of sideslip. All four tires stayed on the
asphalt through the check. Waiting another 250 ms raised sideslip to 7°.
By then the car was traveling across the road at 11.0–11.7 m/s. A tire
reached the kerb 321–371 ms after the lift. In all four runs sideslip was
below 0.5° and yaw rate below 0.04 rad/s in magnitude at 600 ms. Arresting
the rotation still left the car moving toward the edge.

### Keyboard recovery in a storm

Run the regular [maneuver test](../tests/maneuver_tests.cpp) after building
the Release target.

```sh
cmake --build build/release --target maneuver_tests
ctest --test-dir build/release -R '^dynamics\.maneuvers$' --output-on-failure -V
```

The `stormCatch` check sends arrow presses and releases through
`DrivingKeyboard` and `SteeringInput`. The Filo V8 and Arco E start 66 m
before the Bahía Clara timing line with ABS as the only active aid. Hold
Up to 80 km/h, then add a left or right turn while still on the gas. Start
on the side opposite the turn. At the end of the turn, release both keys
and hold Down. Wait 75, 100 or 125 ms before pressing the opposite arrow
for 250, 300 or 350 ms. Keep braking after releasing the steering key.

The test checks for contact throughout the 1.5 seconds after the lift and
measures stability at the end of that interval. A stable run requires
less than 2° of sideslip, a yaw rate below 0.24 rad/s in magnitude and no
contact. Staying on asphalt requires all four wheels on asphalt throughout
the same interval. Each row covers both cars, both directions and nine
timing combinations.

| Starting offset from center | Turn under power | Stable runs | All wheels on asphalt |
| --- | --- | --- | --- |
| 1.20 m | 600 ms | 36 of 36 | 0 of 36 |
| 3.25 m | 500 ms | 36 of 36 | 36 of 36 |

With the longer turn, braking without countersteer failed the stability
check in both directions on both cars. Keeping the accelerator down while
countersteering for 300 ms after a 100 ms delay also failed. Holding the
opposite key until the end of the observation left the car rotating in
the other direction. These results describe a specific skid. A driver may
still need to adjust the line after the chassis settles, especially near a
barrier.


### Digital controls and the test driver

[The keyboard tests](../tests/keyboard_tests.cpp) check short presses, opposite
directions and resuming from pause in all three weather conditions. The
short-release cases simulate the Filo V8 at 95 km/h through a batch of
30 steps without a render callback. The worker test also checks that the
physics clock excludes time spent paused. It measures the elapsed time
after resuming with a monotonic clock, allowing one fractional step.

For automated laps, the **test driver** projects the car's current outward
drift relative to the road for 1.5 seconds. If the projected body edge
would cross the asphalt boundary it lifts the accelerator at its next
scheduled decision. All keys remain binary. This rule lives in the test
executable only. Human controls, opponents and application benchmarks
never use it.

The regular `--fleet` check runs 36 dry laps across four models, three
circuits and three schedules. It requires a time between 0 and 272 seconds,
no barrier contact and a car center within the asphalt width at every
step. The Filo must also exceed 240 km/h on each surveyed circuit. This
geometric constraint is separate from the game's timed-lap rules.
The `--sweep` report pairs direct and progressive steering for 250
Bruma S6 schedules on Mount Panorama.

#### Additional stress case

```sh
build/release/keyboard_tests assets --fleet-stress > build/keyboard-stress.csv
```

This optional diagnostic runs the fastest fleet schedule (steering
threshold 0.16, pace multiplier 1.10) with 24 further seeds, 2101 through
2124. Each input lasts 18 to 57 ticks. With the shared road sections, a
Release run completed 284 of 288 dry combinations inside the regular
limits. The four exceptions occurred near Blanchimont at Spa.

| Car | Seed | Result |
| --- | ---: | --- |
| Cala R4 | 2110 | Track limits invalidated the lap. The car reached the line without an impact. |
| Cala R4 | 2112 | Barrier contact at 6,018.7 m after exceeding track limits. |
| Cala R4 | 2123 | Barrier contact at 5,986.0 m after exceeding track limits. |
| Arco E | 2102 | 840 steps with the car center beyond the asphalt edge. The lap remained valid at 211.821 s. |

In a separate input replay the four cars reached 5,676 m at 167.5–169.2
km/h. None lost wheel contact between 5,600 m and the first tire touching
the kerb. In three runs the driver held right and throttle for 46–51 ticks
at the entrance to the left bend. Replacing the direction with left for
42, 48 or 54 ticks starting at 5,675, 5,676 or 5,677 m, either keeping the
scheduled throttle or lifting it, produced 72 valid laps without a barrier
impact or a centerline offset beyond the asphalt width. This comparison
only changed the held inputs for the indicated interval. The stress
diagnostic keeps its original commands.

These stress results describe a scripted driver's limits and carry no
estimate of player lap times or steering latency.

## Weather and aids

Rain lowers peak adhesion per contact patch. The multiplier depends on speed
and on whether the tire is on asphalt, a painted kerb, runoff, gravel or grass.
Rain and storms also increase rolling resistance. The simplified film curve
follows the qualitative relationship between wet pavement, speed and grip
described by the [FHWA](https://highways.fhwa.dot.gov/safety/speed-management/guidelines-use-variable-speed-limit-systems-wet-weather/chapter-2-driver).

Each loaded tire on asphalt, kerbs or paved runoff also samples the
[shared road field](../src/sim/RoadFilm.h) at its own world coordinates.
Tire film has time constants of about 17 ms for buildup and 25 ms for
drainage. The effect depends on the squared ground speed of
the contact center, including the effect of yaw. A locked wheel still
encounters water. Spinning a wheel while stationary cannot create lift.

At maximum coverage, the additional loss of available tire force rises
smoothly from zero at 28.8 km/h to 1.15% at 80, 5.54% at 120, 12.33% at
160 and 14% from 180 km/h. The brake controller uses the average weather
curve and measured slip. It cannot look ahead for a puddle. The field
represents relative coverage. There is no measured depth in millimeters,
surface drainage network, tread wear or fluid simulation.

The `standingWater` regression measures the resulting force at the rear
wheels of the Filo V8 on three lines down the Bahía Clara straight. It
compares the wheel force norm against a uniformly wet surface at the same
load, slip and speed. It requires a measurable difference between left
and right tires over patches of standing water, both under full throttle
and with the handbrake applied.

The optional driving aids never raise the contact force limit.

* The visual line has no influence on vehicle controls.
* Traction control monitors individual driven wheel slip and trims up to 60%
  of requested axle torque. The existing axle-speed limiter remains common
  to all drivers.
* Stability control compares steering demand to yaw and rear slip. It can
  trim power and apply the outside front brake. It cannot steer or add a
  direct yaw impulse. The handbrake disables this intervention.
  The indicator requires an actual axle torque cut or extra front brake
  pressure after tire and ABS limits. A request already covered by the
  driver's brake pedal cannot light it by itself.
* ABS releases and reapplies pressure per wheel using the previous measured
  slip. The handbrake can still lock the rear wheels. With ABS off, the
  simplified dry-road brake bias still caps pressure. Wet tires can lock.

The [Bosch stability control](https://www.bosch-mobility.com/en/solutions/braking-systems/electronic-stability-program/)
and [ABS](https://www.bosch-mobility.com/en/solutions/braking-systems/antilock-braking-system/)
descriptions explain the general mechanisms. The gains, delays and thresholds
here are specific to the game.

The Filo V8 full-pedal stop test starts from 80 km/h on the same straight
and includes pedal response time. Aids can improve control on a wet road
and also give up some straight-line performance.

| Conditions | ABS off | ABS on |
| --- | ---: | ---: |
| Dry | 21.34 m | 22.70 m |
| Rain | 26.53 m | 26.68 m |
| Storm | 31.01 m | 29.35 m |

### Loose material on the tires

Each wheel starts clean. Rolling on gravel or grass increases its
`pickup`, the fraction of tread carrying loose material. Gravel fills a
dry tread faster than grass. Wet ground increases retention, especially
on grass. The loose surfaces already have their own friction limits.
Only a return to asphalt, a kerb or paved runoff brings the retained
material into the contact force limit. It reduces the available force
in both directions and cannot increase grip.

The [tire model](../src/sim/Tire.hpp) measures the new tread passing
through a loaded contact. It uses mean angular speed over the step,
actual rolling radius, road speed, sliding speed and normal load.
A spinning wheel can scrub material off, even at low road speed.
A locked wheel rubs the same patch. Parking, lifting a wheel and
recovering with R preserve its deposit. A new event clears it.

At nominal load and with no slip, the remaining fraction on pavement
decays exponentially with distance. The following distances leave 5%
of the original deposit. Values below 0.001 clear to zero. The guide
uses this same estimate for the road ahead. The wheel solver uses
actual tread travel. These are tuning choices for the fictional tires.

| Conditions | Largest grip loss on pavement | Distance to shed 95% |
| --- | ---: | ---: |
| Dry | 3.00% | 9.0 m |
| Rain | 3.84% | 12.0 m |
| Storm | 4.50% | 14.4 m |

The `looseTread` regression puts two wheels of the Filo V8 or Arco E on
gravel at Bahía Clara or grass at Spa. It checks a driven return across
the kerb, then repeats from the same state with recovery to the road.
It verifies the actual peak force on a locked rear wheel and progressive
cleaning on a straight. In a Release run, after 5 m on gravel the Filo's
right front tire carried 0.567 in dry conditions and 0.700 in a storm.
After recovery and 10 m of acceleration on asphalt these fell to 0.032
and 0.108, reducing available grip by 0.10% and 0.49% respectively.

### Steering under braking

A stopped tread slides opposite the velocity of its contact with the road.
The service brake and the handbrake both use this rule. The solver projects
the tire's existing friction budget onto that direction and solves the
wheel's angular momentum again. If the caliper cannot supply enough torque
in the new direction, the wheel rolls. Near rest, this blends into the
existing parking response between 0.16 and 0.60 m/s at the contact.

The rack still turns under full braking. Once both front wheels lock,
turning the steering wheel alone produces almost no change of direction
on a straight. Lifting the brake lets them roll again. ABS can maintain
steering by relieving pressure before the tires stop rotating.

The `lockedSteering` regression accelerates each car to 80 km/h on Bahía
Clara, brakes fully and then requests full steering to either side for
0.4 seconds. In rain the steering command starts after one second of
braking. The dry and storm cases use half a second. The test checks the
force direction and energy dissipation at each locked wheel and compares
holding the pedal, lifting it and enabling ABS. In this setup on wet roads,
the two front wheels regained rotation after the lift and all four models
responded to the requested turn.

### Comparing assistance on a timed lap

Run the optional matrix from the repository root after building the tests. It
writes one CSV row per timed lap and stores ghosts in memory without opening a
profile database. Run the ordinary test separately for abrupt steering,
braking and slide recovery.

```sh
build/release/vehicle_features_tests assets --matrix > build/aid-matrix.csv
```

Each car starts 43 m before the line on every circuit in each weather preset.
The eight masks cover every combination of traction control (2), stability
control (4) and ABS (8). The automated driver always uses the same speed and
steering policy. Its pedal and steering inputs can diverge as each car reacts.
At every 240 Hz tick an independent copy receives the exact same inputs with
the visual line enabled. Its position, yaw, wheel forces, temperatures and
other checked states must match. Whenever an aid reports an intervention, a
further copy repeats that tick with just that aid disabled. The test fails if
the indicator has no observable mechanical effect or the aid steers the car.

`lap_s` and the three sectors use the interpolated line crossings. Positive
`delta_manual_s` means slower than the matching lap with all aids off. The CSV
separates launch and timed intervention ticks. The counters include the first
complete tick after the starting line through the tick that crosses the
finish. A slide requires at least 5° of body sideslip above 8 m/s. The wheel
counters require at least 300 N of normal load and a forward speed above 8
m/s. The spin counter advances once per tick if either driven wheel exceeds
15% positive slip. The lock counter advances once if any wheel exceeds 20%
braking slip. Divide ticks by 240 for seconds.

All 288 measured laps completed without damage. Each row below compares the
twelve car and circuit pairs for that weather, using masks 0 and 14. Wheel
spin time is the sum across the twelve timed laps per mask.

| Weather | Median lap difference | Wheel spin without aids | Wheel spin with all aids |
| --- | ---: | ---: | ---: |
| Dry | +0.325 s | 109.88 s | 14.44 s |
| Rain | +0.327 s | 176.71 s | 28.88 s |
| Storm | +0.345 s | 272.90 s | 46.48 s |

The full set of aids added 0.004 to 0.837 s across the 36 pairs. This driver
brakes early and its maximum sideslip was 4.27°. Only traction control
reported interventions during these timed laps. The separate abrupt maneuvers
exercise ABS and stability control. Human drivers can gain time by avoiding a
spin or a locked wheel.

#### Abrupt keyboard inputs

```sh
build/release/keyboard_tests assets --aid-stress > build/keyboard-aids.csv
```

This reruns the 24 schedules from the [stress case](#additional-stress-case)
in each weather preset, first with no aids, then with traction control,
stability control and ABS. Each pair shares a decision rule and hold
durations. The next key can change in response to the car. There are 288
pairs per preset, or 1,728 runs in total.

For this diagnostic a clean run finishes in under 272 seconds with no
impact and the car center always within the asphalt edges. This is stricter
than time trial validation. Only pairs with two clean runs contribute to
the last three columns. The difference is the assisted time minus the
unassisted time.

| Weather | Clean without aids | Clean with aids | Comparable pairs | Faster with aids | Median difference |
| --- | ---: | ---: | ---: | ---: | ---: |
| Dry | 284 | 286 | 282 | 27 | +0.395 s |
| Rain | 286 | 288 | 286 | 104 | +0.124 s |
| Storm | 286 | 288 | 286 | 148 | −0.021 s |

The unassisted driver hit a barrier twice in the dry and once in the
storm. The assisted driver avoided all three impacts. Both configurations
won individual comparisons in all three conditions. These results describe
this scripted driver and do not predict a player's advantage.

## Per-wheel temperatures

At 240 Hz each corner integrates three thermal masses. The tread absorbs a
share of the work from longitudinal and lateral sliding. The slower tire
carcass absorbs energy from rolling resistance and exchanges heat with the
tread and hub. The rotor absorbs mechanical brake work after subtracting
the torque recovered by the electric motor. Once a wheel locks, the rotor
stops turning and the sliding tread continues to heat up.

The model includes air cooling with speed, heat exchange with the road under
load, rotor radiation and faster cooling in water. All three temperatures
start at 22 °C. Recovery preserves the thermal state. A new event resets it.
Tread and rotor readings are in °C. Deflation is the fraction of the
available radius loss, from zero to one.

The [tire heat model](https://www.mdpi.com/2076-3417/9/24/5328) and
[brake heat analysis](https://www.mathworks.com/help/pde/ug/thermal-analysis-of-disc-brake.html)
describe the physical mechanisms. The game uses original, simplified
parameters. Its iron rotor model has useful cold braking, consistent with
[Brembo's description of LMGT3 discs](https://www.brembo.com/en/motorsport/wec).
Peak grip falls gradually above 128 °C of tread temperature, by up to 18%.
Friction braking loses up to 39% of its torque as rotor temperature rises
from 620 to 780 °C. The model excludes chemical degradation, boiling brake
fluid and rotor cracking.

The repeated-stop test accelerates the Filo V8 from rest at station 4,030 m
on Mount Panorama. It brakes from 220 km/h, returns to that station and
repeats without a cooling break. Stop one took 129.09 m. The first five
distances stayed within 1 cm of each other. Stop twelve took 143.03 m and
the front left rotor reached 728.5 °C. After 120 seconds at rest the next
stop took 129.09 m. These are simulation measurements on a graded road.

## Reverse speed control

On all four cars, reverse torque tapers smoothly from 12 to 13 m/s
(43.2 to 46.8 km/h). The governor reduces drive torque only. A downhill
slope can still accelerate the car past the limit. Selecting the opposite
direction at speed requests braking until the car slows to 0.35 m/s,
including any sideways motion.

The regression holds reverse on the Bahía Clara straight in all three
weather settings, on asphalt and on the gravel shoulder. It checks the
last two seconds for abrupt engine cuts, speed changes and power spikes.
On dry asphalt the Arco E settled at 46.47 km/h and 4.54 kW. Previously
its speed varied by just 0.10 km/h while power repeatedly jumped between
0.35 and 185.29 kW. These figures come from the simulation.

## Arco E

One rear motor drives a fixed 8.50 to 1 reduction. The motor starts at zero
rpm and reverses electrically. Its torque curve starts at 520 N·m, falls at
high speed and tapers to zero at 16,900 rpm. Available torque also falls in
the last 5.5% of charge.

The 82 kWh usable pack integrates power at every physics tick. Wheel work uses
the mean carrier speed over the step. The energy model includes conversion
losses and a 350 W auxiliary load above 0.35 m/s. Positive kW draws from the pack.
Negative kW recovers energy. Stored energy stays within the usable capacity.

Lifting the accelerator requests mild regenerative braking. The available
amount fades near a stop, near a full charge and during a slide. During pedal
braking the motor can supply the braking torque shared by both rear tires.
A stopped driven wheel, the handbrake or rearward motion suppresses recovery.
The torque request uses a 138 kW limit at the initial carrier speed. If the
wheels spin back up during the step, the battery still accepts no more than
80% of 138 kW before auxiliary consumption. The calipers supply the balance.
Compare the
general [regenerative and friction braking model](https://www.mathworks.com/help/sdl/ug/regenerative-friction-braking-control.html).
There is no battery temperature or cell degradation model.

### Brake fade and regeneration

The single motor can replace only the braking torque both rear contacts
accept. During rotor fade, overestimating this share gives the friction
pads too much braking force. If regeneration is available and either rear
rotor exceeds 620 °C, one preliminary solve of the two rear contacts
finds a common torque. It uses copies of the wheel, water film and ABS
pressure. A predicted lock suppresses regeneration for that tick. The
simulation advances temperature, battery charge and motion only once.

A stress test accelerates the Arco E to 100 km/h at Bahía Clara, then
sets both rear rotors to 800 °C. It compares full braking with mirrored
steering for half a second, with and without ABS. Processing the left
wheel first previously produced up to 0.425 km/h difference between the
two directions. The test requires less than 0.001 km/h. The preheating
is artificial. In a separate simulation of 25 consecutive stops from
220 km/h on the Mount Panorama straight, the rear left rotor reached
300 °C while the front left reached 739 °C.

## Impact and recovery

Body contacts resolve a normal impulse and a bounded tangential impulse at
the contact point. Both translation and yaw contribute to closing speed.
Normal impulse per unit mass drives damage, so a fast glancing scrape can
do less harm than a slower head-on strike.

Near a barrier the solver tests the car's oriented footprint against the
finite wall segments joining the same offsets used by the scenery. This
matters where a runoff lane narrows and for the shorter segments on the
inside of hairpins. A second position check at a bend can clear an adjacent
segment without counting another impact. Wall friction is limited if its
turning effect would push the same contact back into the barrier. In a
side-by-side squeeze, a wall can block one car's share of the separation.
The other car then takes the remaining displacement.

The six-car solver visits each pair up to four times per tick. A pass
without overlap ends the search early. The first overlap can transfer
momentum and cause damage. Revisits only correct positions, including at
a barrier. A third car can slow the leader down, leaving the following
car on course for a second collision on the next 240 Hz tick. The fixed
pass limit can leave some residual overlap in a tightly packed group.

* Front, rear and side crush raise drag. The front and rear each lose
  downforce separately, changing pitch and axle load.
* Each wheel accumulates damage according to contact position. At 70%
  impairment the tire deflates progressively. A flat loses up to 51 mm of
  rolling radius, drops the hub, increases resistance and reduces grip.
* A severe side strike can bend a front steering link. The affected wheel
  gains up to 0.65° of toe-out as local tire damage rises from 35% to 90%
  and side crush rises from 24% to 50%. Both thresholds must be exceeded.
  The offset belongs to that wheel. The steering rack can still center.
* Drivetrain impairment compounds across impacts. A wreck cuts propulsion,
  keeps its remaining momentum and can still be slowed by the brakes.
* Recovery returns a surviving vehicle to the circuit with the same damage
  and charge. Restarting an event repairs it and restores the battery.

This model estimates impairment from chassis impulses. It does not simulate
individual metal panels buckling, detached parts or occupant injury.

### Steering link regression

The vehicle test takes the Filo V8 and Arco E to 70 km/h at Bahía Clara,
then steers into each barrier separately in all three weather conditions.
It compares the wheel angle at impact with the expected Ackermann angle,
checks that two recoveries preserve the bend and verifies that a parked
vehicle stays still. A centered impact can puncture both tires without
bending either link.

On a 40 m straight, a short opposite steering input must reduce the drift
and let the rack center. In the dry Filo V8 test, the right front wheel
retained 0.525° of toe-out. At 68% throttle the car drifted 0.486 m to the
right. A 33 ms left input after 0.16 m of drift reduced this to 0.290 m.
These are simulated results for one hit. The bend model has no calibration
against a real steering assembly.

An independent check used an analog test driver after a front corner
impact and recovery, across four cars, three circuits, three conditions
and both impact sides. At a pace multiplier of 0.72 with throttle capped
at 72%, all 72 runs kept the car center on the asphalt for a full lap.
At 0.90 with no cap, 71 did so. The exception was the dry Cala at Spa
with a flat right front.
The same exception occurred before adding steering link damage.

That driver ignores damage when choosing a speed. It reached 5,600 m
at 145.6 km/h, used over 95% of the available front axle grip for a
total of 927 steps between 5,500 and 5,900 m, and ran wide. Repeating
the section from 5,000 m with a test driver targeting the displayed
60 km/h puncture advisory kept lateral offset within 1.32 m through
6,300 m. The advisory only informs the player. It does not actuate the
pedals. This test is separate from the undamaged keyboard sweep above.

### Barrier regression

The ordinary vehicle test steers from the centerline into three narrowing
runoff lanes at Spa. Two approaches use the Cala R4, including one in rain.
The third takes the Arco E to the opposite side. An independent separating
axis test checks for more than 1 mm of overlap between the car and any
nearby wall segment, including after contact. The test also checks that
recovering the car retains its damage, peak impact, temperatures and charge.

Other checks turn into both barriers in forward and reverse at the timing
line and two tight bends. The driver brakes, then moves away without using
recovery. A separate eight-second steering test holds the Filo V8 close to
the barrier along the Kemmel Straight. It requires at least four seconds
within 4 cm of the wall without severe drivetrain damage.

The race test drives one car into a stationary pair. It checks that
position corrections preserve linear and angular velocities and damage,
then verifies the second collision on the next tick. A separate test
drives each model into a stationary car of the same mass four times at
48 km/h. The front tires puncture on the fourth impact. Recovery after
each hit retains the accumulated damage. With a single flat, a driver
can still countersteer against the pull in all three weather presets.

## Vehicle telemetry

Every recorded frame samples the displayed car pose. Temperatures, deflation
and peak impact follow `retired`. The four pickup fields follow
`classification_pending`, ahead of any optional `--profile-gpu` counters.
The suffixes `fl`, `fr`, `rl` and `rr` mean front left, front right, rear
left and rear right from the driver's seat, in that order.

| CSV columns | Units | Reading |
| --- | --- | --- |
| `tire_fl_c`, `tire_fr_c`, `tire_rl_c`, `tire_rr_c` | °C | Tread temperature, 0–300 |
| `brake_fl_c`, `brake_fr_c`, `brake_rl_c`, `brake_rr_c` | °C | Rotor temperature, 0–1,500 |
| `deflation_fl`, `deflation_fr`, `deflation_rl`, `deflation_rr` | Fraction, 0–1 | Actual loss of rolling radius, with 1 equal to 51 mm |
| `peak_delta_v_m_s` | m/s | Largest recorded change in normal velocity from a contact impulse during this event |
| `pickup_fl`, `pickup_fr`, `pickup_rl`, `pickup_rr` | Fraction, 0–1 | Loose material carried by the tread, from clean to saturated |

The normalized tire damage channels describe impairment. Deflation develops
over time after a puncture. Likewise, `impact` decays after a hit while
`peak_delta_v_m_s` retains the largest qualifying normal impulse divided by
the car's mass. Contacts at or below 0.8 m/s leave that peak unchanged.
Recovery preserves the peak. Starting a new event clears it. The `thermal`
column describes the computer's thermal state.

The [CSV audit](../tools/medir.py) reports the sampled temperature ranges,
maximum deflation and maximum pickup of each wheel after warmup. The
impact peak can include a collision before the selected frames.
Recordings from 0.5.2 and earlier remain readable. The tool omits
unavailable wheel readings. Exact comparison
with `--match` requires both files to supply the same simulation channels.

```sh
APP=./build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --track panorama --car filo --mute --benchmark 900 --warmup 60 --csv build/thermal.csv
python3 tools/medir.py build/thermal.csv --warmup 60 --frames 900
```

## Reproducing the checks

From the repository root on Apple Silicon with the project's macOS toolchain,
run the following commands.

```sh
cmake --preset release
cmake --build --preset release --target sim_tests ride_tests tire_tests maneuver_tests keyboard_tests vehicle_features_tests race_tests
ctest --preset release -R '^dynamics\.(drive|contact|suspension|maneuvers|keyboard|vehicle_features|race)$' -V
build/release/keyboard_tests assets --fleet
```

The vehicle test checks charge accounting, reverse, regen, force limits,
independent aid selection, banked-road contact, kerb unloading,
loose material, directional punctures, impact
severity and restart behavior. It also drives all 36 combinations of four
cars, three circuits and three weather presets through a complete timed
lap and verifies the ghost.
