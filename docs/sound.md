# Vehicle sound on macOS

The game synthesizes vehicle, road, rain, wind, impact and start signals at 48 kHz. The same C++ signal path runs in the Core Audio output callback and in offline tests. It uses no recorded engines, music or third-party audio assets.

## Pit radio and broadcast

[The spotter](../src/app/PitRadio.hpp) uses measured positions and vertical separation, the flag sector, stint estimate and a 35-second weather forecast. A nearby car must occupy a flank before the directional warning sounds. A serial number lets the synthesis callback trigger each new cue once. The left and right warnings use different channel gains and a short filtered noise envelope. Braking reminders can precede a reference point in a coached time trial. Press **N** or disable **Radio de boxes** in settings to mute these alerts independently of sound. The launch option is `--no-radio`.

The podium has a separate stereo crowd and applause envelope. TV playback follows the selected driver and trackside listener. The Mac video editor can include the engine, environment and other cars in the exported AAC track or render a silent clip. Photo capture and seeking do not start a second live engine.

## From the car to the speakers

[DriveSound](../src/app/DriveSound.hpp) converts the displayed vehicle state into audio controls. This step handles tire load and surface, relative velocity, distance, listener orientation, camera view, collision direction and weather. Replays use the stored pose, including wheel speed, motor power, damage and the [format 5 recording](career.md) of tire deflation. Ghosts stay silent.

[AudioControls](../src/audio/Synth.hpp) transfers a complete snapshot through three preallocated slots. The display thread owns the write slot. The audio callback owns the read slot. A lock-free atomic exchange publishes the latest slot and returns a free one. A slow consumer can skip intermediate updates without combining a previous car's RPM with a new car's transmission or traffic. This requires exactly one producer and one consumer.

[Output](../src/audio/Output.cpp) supplies two noninterleaved float channels. [Synth](../src/audio/Synth.cpp) smooths controls per sample, keeps phase and delay history across callbacks, and softly limits the output before master gain. Model changes fade across 128 samples. Muting fades to silence, then skips synthesis while the garage is idle. The callback has no file access, logging, database work, heap allocation, waiting or dependence on the simulation thread.

A pause, a provisional finish and the final classification fade the current mix. A silent garage snapshot cannot introduce an idling engine during the fade. Pausing on a start light lets its tone decay and resuming on that same light keeps it silent. The next light still sounds normally.

## Powertrains

| Car | Source and character |
| --- | --- |
| Cala R4 | Four pulses per two crank revolutions. Short intake, stronger high-frequency valve and intake texture. |
| Bruma S6 | Six pulses with alternating collectors and a smoother midrange. |
| Filo V8 | Eight pulses with uneven intervals in each bank. Greater coupling from differential header pressure to the chassis. |
| Arco E | Shaft-synchronous rotor, electrical and gear-mesh orders. Regenerative power changes the harmonic balance. A stationary motor emits no idle tone. |

For a four-stroke engine the nominal firing frequency in hertz equals RPM × cylinder count ÷ 120. Each pulse travels through a cylinder-specific delay before reaching its collector. A weaker negative-pressure tail follows it. Charge history and the engine torque curve influence pulse strength and width. Each collector has a slightly different pressure variation. The V8 has the greatest variation and the six the least. Intake resonances respond to the current pressure envelope, throttle and RPM. Ignition cuts, shifts, rapid lift-off and mechanical damage have separate effects.

During a shift the crank keeps turning at the simulated RPM. Exhaust pressure decays over about 63 ms when the ignition cuts. In the longer Cala and Bruma upshifts the open throttle keeps air moving through the collectors. The strength of this sound depends on throttle, gear-change duration and the engine torque curve. Closing the throttle suppresses the second casing knock as torque returns. Reverse blends into a different gear-mesh tone without a forward-gear selector hit.

The electric drive uses a four-pole-pair sound model. Shaft frequency is RPM ÷ 60. The fourth order follows positive motor load and the eighth becomes more prominent under regeneration. The gearbox contributes a quieter high order. Two damped air and bearing sounds rise with shaft speed. A lower vibration reaches the driver through the chassis under both drive and regenerative torque. These are tuning choices for fictional vehicles. No individual model has been calibrated against a specific production car.

## Braking

On the Arco E, lift off the throttle and then increase pedal pressure. Negative battery power changes the electrical sound. The lower chassis and bearing sounds also follow an estimate of generator torque from shaft speed and recovered power, using the [vehicle model's](../src/sim/Vehicle.cpp) 80% recovery efficiency. The estimate uses a speed floor of 760 RPM, below which the motor fades to silence at rest.

On a wet kerb, the wheels on one side can need ABS while the other two keep their grip. The mixer reads the pressure reduction at each caliper from [Vehicle](../src/sim/Vehicle.cpp). Only the side reporting a reduction contributes to the hydraulic pulse. Load, speed and pedal input affect its strength. The pulse rate approximates actuator motion. Individual valve cycles are synthesized. A locked tire can still slide audibly with ABS off.

The quiet pad sound follows friction torque after grip limits, ABS, thermal fade and regenerative braking. The Arco E records that torque after solving both rear wheels, using the same common generator torque as the [thermal model](../src/sim/Tire.hpp). A lift can charge the battery with silent pads. Additional pedal pressure can engage the front pads while the rear axle still brakes through the motor alone.

A loaded disc above the 620 °C fade threshold can also produce a metallic rasp. Friction noise excites two damped resonances. The dominant hot disc on each side modulates their strength at its rotation rate, including in reverse. Pulling the handbrake can briefly excite the rear discs. A stopped disc contributes nothing even if the tire is sliding.

The live pose carries pressure reductions in steps of 1/254 and pad torque in 25 N·m steps. These observations never feed the solver. The ABS state stays aligned with wheel speed between samples. Continuous pad effort blends between adjacent poses. The audio sample clock drives the pulses and rotation. A held simulation or replay time cannot trigger a second pulse, and disc excitation fades after 125 ms without an updated time.

[Format 5 recordings](career.md#storage-and-compatibility) carry coarser caliper measurements at 120 Hz. Brief events between samples can be missed. Older recordings with only a vehicle-wide ABS flag use normal load and the difference between tread and road speed to estimate the active side. Earlier format 5 recordings estimate the Arco E's share of regenerative braking from battery power and carrier speed. Formats 3 and 4 use cold discs.

## Road, impacts and other cars

Rolling noise follows loaded wheel contacts. Kerbs add a speed-dependent vibration. Speed, slip, surface and wetness affect squeal. A punctured tire strikes once per revolution, so a locked wheel stops producing repeated thumps. Each thump grows with the loss of rolling radius and normal load. The sidewall damps the leading edge. When both tires on one side are punctured, the larger product of load and deflation drives that side.

Each loaded tire on pavement has its own lateral scrub. The display thread resolves the wheel's velocity from chassis motion, yaw rate, axle position and steering angle as in [Vehicle](../src/sim/Vehicle.cpp). The sound builds from 0.04 radians of slip angle to the onset of the [tire model's](../src/sim/Tire.hpp) sliding regime at 0.105 radians in front and 0.098 behind. Straight-line wheelspin can still produce the shared squeal without exciting either lateral band.

Listen for a brighter rub at the front and a lower, rougher sound while the rear is sliding. The loaded side is louder. During a catch the front can go quiet while the rear is still moving sideways. Wet roads soften both bands. They replace part of the shared squeal as lateral slip increases, with about 16 ms of smoothing. These cues describe current contact and cannot predict a spin. Stereo represents left and right load. The difference between the axles comes from timbre.

Rain strikes a stationary roof. Tire spray requires motion and load on asphalt, kerbs or paved runoff. The display thread samples the same [water coverage map](../src/sim/RoadFilm.h) as the tires and road shader at each wheel. Deeper patches add a lower wash to that side's spray. This follows the displayed pose, including in replays. It does not infer grip from the sound. Gravel instead excites the wheel arch through separate, damped stone impulses.

After crossing gravel or grass, listen for a few lighter taps on the wheel arch liner as the car rejoins pavement. The rate on each side follows the [material remaining on each tire](../src/sim/Vehicle.hpp), wheel load, speed and rotation. A locked or airborne tire, a stopped car and a clean tread produce no new taps. A short, higher resonance separates this sound from gravel striking the wheel and hub. [Format 5 replays](career.md#storage-and-compatibility) use the recorded tread state. Individual impacts are synthesized during playback.

Live impacts use the simulated change in normal velocity to excite the body panels. A fast glancing contact adds a short rasp based on tangential motion. The contact direction changes the pitch of the panel and metal resonances between the nose and tail. Hits stronger than 10.5 m/s of normal velocity change add a brief low knock through the cabin structure. These are perceptual tuning choices. The live contact data lasts longer than the attack, so only the rising impact envelope excites the sound. Holding a frame lets it decay.

Light contacts and replay frames without a live impact vector use the recorded panning, impact envelope and damage. The camera facing the driver reverses the car's stereo image after synthesis, so changing camera cannot trigger a new hit. Traffic and wall echoes already follow the listener. Terminal damage cuts the powertrain while road and wind noise continue during the two seconds of coasting. At retirement the ordinary gain fade reaches silence with Core Audio still running.

Inside a wet cockpit, the blades use the same [sweep phase](../src/sim/Wipers.h) as the windscreen geometry. Friction follows blade speed. The linkage produces a short sound at reversal and at the parked position. A frozen frame lets the friction fade and cannot retrigger a reversal.

In wet races the driver can hear [spray from cars ahead](architecture.md#065--water-left-in-the-air) striking the left or right half of the windscreen. The simulation integrates arriving water at 40 Hz, once every six physics steps. The mixer follows the interpolated mean of the last three samples (75 ms) on each side. Water left on the glass after the plume passes can remain visible without triggering more sounds.

At 48 kHz, larger drops excite a brief glass resonance over the softer hiss of fine spray. A separate noise sequence keeps the engine, tires and background rain in phase as the plume comes and goes. If simulation time stops advancing, the spray fades to silence within 125 ms.

Each of five nearby opponents has a persistent voice identified by its grid entry. Relative velocity shifts the apparent pitch. Equal-power panning, a short fractional delay to the farther ear, high-frequency attenuation, and distance falloff provide stereo direction. The cabin filters exterior sound and preserves transmission and intake noise. The fixed [trackside microphone](../src/sim/Trackside.hpp) uses the recorded emission time and radial velocity to shift the complete sound of the passing car.

An opponent's ABS and hot discs share that car's spatial voice. The body attenuates the brakes on the far side. These details fade between 8 and 22 metres. The player still hears the opponent's engine and road noise farther away.

## Cabin and roadside reflections

Each ear receives three short, filtered reflections of the player's motor from the glass, doors and bulkhead. The delays range from 94 to 331 samples, roughly 2 to 7 ms. Unequal path lengths model the driver's off-centre seat. The taps reuse the roadside delay buffer and fade with the cabin mix. These fixed paths approximate a small enclosed space without tracing the interior geometry.

On-car cameras reflect the player's motor from the two track boundaries and, near the pits, the garage frontage. The display thread computes the path lengths from the road station and lateral offset. Practice uses a track projection because it has no lap clock. The garage face is to the left at Mount Panorama and to the right at Bahía Clara and both Spa pit lanes. The strength fades through the ends of the buildings.

The approximation places emitter and listener at the car. A wall at distance `d` returns sound after `2d / 343` seconds. Three fractional read positions share an 8,192-sample buffer. Stereo gains follow the listener's orientation. Range and material affect attenuation and filtering. Ordinary movement slides the read position smoothly. Large discontinuities fade the reflection before moving it. This models first reflections within 29 metres. It omits multiple bounces, diffraction, obstruction by other vehicles and reflections at the fixed trackside microphone.

## Verification

Run these checks in a Release build on Apple Silicon. Substitute the local build directory if needed.

```sh
cmake --build build/release --target audio_tests fleet_tests vehicle_features_tests trial_tests career_tests records_tests
ctest --test-dir build/release --output-on-failure -R '^(audio\.synthesis|dynamics\.(fleet|vehicle_features|trial|career|records))$'
build/release/audio_tests assets
```

[Audio tests](../tests/audio_tests.cpp) check control consistency across threads, cabin harmonics, engine orders and load cuts, electric drive and regeneration, shift transients, rain, blade reversals, partial deflation, wheel lock, interaural delay, Doppler, count-in tones and model changes. They compare front and rear impact spectra, the brief cabin response, gravel transients and stereo placement through a camera change. A simulated crash at Mount Panorama exercises engine cutoff, coasting and the final fade. Tests also inspect the water coverage and wall and garage directions on all three circuits, fractional delays and abrupt path changes. The same controls rendered in differently sized blocks must produce identical samples.

The windscreen test isolates a spray intensity of 0.30 on the left, then moves it to the right. It checks the response at lighter and heavier intensities, identical output with steady input at 30 and 120 updates per second, silence when the clock stalls and a sample-for-sample return to the original wet-grid mix when the plume ends.

The six-car wet-grid test combines windscreen spray with all five nearby brake voices and reports peak amplitude, RMS, DC offset and the median and 99th-percentile time for 2,048 blocks of 256 stereo frames. Each block represents 5.33 ms of audio. Timing covers snapshot acquisition and synthesis only. Hardware buffer size, output conversion, device latency and system scheduling need separate measurement with a live output device. Use a normal Release build for timing. Sanitizers change the cost of the callback.

The shift test drives the Cala and Bruma from 43 metres before the Mount Panorama timing line. It repeats the first upshift at full and partial throttle with the same 240 Hz physics and 60 Hz sound updates. It compares the quietest 16.7 ms of the torque cut with the preceding 100 ms, then checks that the falling firing frequency is stronger than the previous one in the last 33 ms of the cut. A separate test selects and leaves reverse at the 0.35 m/s threshold and checks for a spurious impact.

The lateral scrub test compares the 1,200–1,900 Hz and 450–820 Hz bands on the same loaded side with the rest of the signal subtracted. It then repeats the [120 km/h power turn and catch](../tests/maneuver_tests.cpp) in the Filo V8. It checks the outside front during entry, the rear under countersteer, a fade to exact silence while paused, resumption and the disappearance of both cues after recovery.

The wheel arch test holds the Arco E at 90 km/h in chase and cabin views. It subtracts the same clean-road mix to isolate the taps from the left tires. Even at full pickup the taps must be quieter than direct gravel strikes. The test then advances the dry-road cleaning model at 60 Hz and checks that the sound returns to the clean-road signal.

The brake tests compare stereo placement, the opposite view, a locked wheel and a frozen frame. Fixed inputs with advancing timestamps must produce identical samples at 30 and 120 updates per second. A separate test brakes the Bruma S6 and Arco E from 104 km/h in a storm. It subtracts a second cockpit mix with only the ABS intervention flag cleared. The test reports the residual relative to engine and road noise, both across the full band and at 100–900 Hz, along with the peak sample level.

For split grip, the Filo V8 and Arco E accelerate to 55 km/h along each wet kerb at Bahía Clara. Only the side with a measured intervention should produce a pulse. Additional tests preheat the Arco E's rear rotors and check lift-off, light and heavy braking, handbrake lock and reverse. The opponent test isolates a car three metres away, then checks the far side, distance cutoff, retirement and frozen playback.

The race transition test switches cameras in a tight six-car field and compares the first sample at each cut with uninterrupted playback. It checks the fade to silence at both provisional and classified finishes. A stationary Arco E isolates the garage transition and a pause near the peak of each start tone.

For a listening check, switch between chase and cabin under acceleration, lift after an upshift and listen to the countdown and a side-by-side pass. Compare a sliding car on asphalt and gravel, then replay a fast corner at the trackside microphone. Check both headphones and speakers for intelligibility, stereo direction and abrupt transitions.
