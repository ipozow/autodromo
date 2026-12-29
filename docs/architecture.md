# Architecture decision record

Entries describe the build at the time of each decision. Later entries refine or replace earlier parameters. The initial playable build established decisions 001–009. Mount Panorama, record keeping and replay work extended them through 030. Entries 031–034 cover the phone target, per-driver timing, the vehicle lineup and the garage. Decisions 035–043 cover Spa, race dynamics, field rendering, records and steering. The 0.6 Mac work starts at [044](#044--one-surface-model-for-a-whole-event). See the [dependency review](references.md), [measurement protocol](performance.md) and [tests](testing.md) for the evidence behind the choices.

## 001 · Platform boundary

Target arm64, macOS 26+, Clang, C++23, MSL 4 and CMake. [Device discovery](../src/render/Device.cpp) requires unified memory, Apple family 7 or higher and Metal 4. The highest [recognized Apple family](https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf) is a lower bound. Ray tracing, temporal upscaling, interpolation and denoising capability reports convey API availability. Rasterization remains the active path.

[Apple metal-cpp](https://developer.apple.com/metal/cpp/) keeps explicit ownership. `Device.cpp` contains its implementation definitions. `NS::TransferPtr` adopts owned results and `NS::RetainPtr` extends borrowed lifetimes. Objective-C++ is confined to native app integration, input, tests and optional media export.

## 002 · One road definition

[Track](../src/sim/Track.cpp) samples a closed Catmull–Rom curve by arc length for Bahía Clara. Its 1,127 stations carry position, tangent, curvature and distance in meters. Wheel queries, surfaces, limits, markings and map share the centerline. Up is +Y and local forward is −Z.

## 003 · Physical time and wheel contact

[Simulation](../src/sim/Simulation.cpp) owns the vehicle on a dedicated 240 Hz thread. Graphics publishes input and interpolates two poses, including orientation and wheel rotation. `FixedClock` caps catch-up at 125 ms per update and counts discarded time. Pause waits on a condition variable. The test driver is isolated from manual driving.

The implicit wheel step balances engine torque, brake, inertia and contact. Longitudinal slip uses `(Rω − Vx) / max(3 m/s, abs(Vx))`. Force rises as `2t − t²` to saturation, with grip limited by load and lateral demand. The solver checks whether braking can hold the wheel still before choosing the torque sign. See [vehicle dynamics conventions](https://www.mathworks.com/help/pdf_doc/vdynblks/vdynblks_ref.pdf#page=559).

The fictional rear-drive coupe has a torque map, rev limiter, six forward gears, reverse, limited viscous coupling, gradual traction control and approximate service-brake ABS. The handbrake can lock the rear wheels. Drag and downforce scale with squared speed. Perimeter collisions resolve penetration, restitution and dissipation in plan view. Revisit Jolt for general 3D contact after measuring stability, energy and step cost.

## 004 · Resource lifetime

Grand Central Dispatch jobs prepare meshes, scenery, skies, photography, trees, noise and the atlas. The first frame waits for required work. Resize can prepare a scaler asynchronously with one request in flight per view. Indexed geometry and contiguous batches use shared buffers and Apple SIMD types. Manual NEON intrinsics need a measured benefit.

The CPU coupe baker traces 48 directions per vertex against a bounding volume hierarchy and stores local visibility in the upper color byte. The `admesh` v4 loader validates signature, exact size, bounds, normal and coordinate values, indices, materials and triangle-aligned glass, exterior and cabin ranges before GPU allocation. The initial Bruma S6 had 115,033 vertices of 40 bytes and 158,460 triangles with 32-bit indices. In the 0.6 build it has 164,404 vertices and 229,864 triangles, of which 110,606 belong to the exterior.

## 005 · Metal 4 submission

One queue and reusable command buffer serve three in-flight slots. Each owns an allocator, argument tables, uniforms, indirect arguments, HUD geometry and render targets. Residency separates permanent resources, resized targets and layer drawables. A shared event and completion report protect reuse. See Apple's [Metal 4 sample](https://developer.apple.com/documentation/metal/drawing-a-triangle-with-metal-4) and [synchronization guide](https://developer.apple.com/documentation/metal/resource-synchronization).

1. Generate mipmaps and capture the distant terrain into a static cube on startup.
2. Select groups and LOD on the GPU with wind displacement included in bounds. Gather visible indices per view.
3. Refresh a slot's 256²-per-face near probe after more than 22 cm of movement or a change in the incident light field (see [053](#053--filter-local-and-distant-radiance-together)). Stabilize the 2048² sun shadow map on a texel grid. The 0.6 cockpit adds a 1024² vehicle shadow map and two 416 × 160 door mirrors to the 896 × 256 rear view.
4. Render linear RGBA16F. Multisampled color, multisampled velocity and transient depth use memoryless storage. Resolve only data needed downstream.
5. Derive motion from a previous pose estimated at 1/144 s, including wheel movement. RG8Snorm vectors encode output displacement. Reject incompatible velocities. Composite to an SDR BGRA8 sRGB output with the HUD last.

## 006 · Lighting and reconstruction

The sky model integrates molecular and aerosol scattering in a spherical atmosphere and aligns with an HDR environment. The solar disc is separated from irradiance. The BRDF combines GGX, Smith visibility, Schlick Fresnel, a clear coat and mesh-anchored flakes. Subpixel normal variation broadens specular lobes.

Use [MetalFX spatial scaling](https://developer.apple.com/documentation/metalfx/mtl4fxspatialscaler) when supported and ready. A built-in MSL path covers unavailable devices, async preparation and the Metal debug layer. In the tested environment the debug encoder raised an exception at `globalTraceObjectID` with MetalFX. Separate rendering and validation tests exercise these paths. Core Text prepares glyphs at startup. Metal draws the HUD at output resolution.

## 007 · Sound and input

Core Audio drives a 48 kHz stereo Audio Unit with separate floating-point buffers. Atomic controls feed a four-stroke six-cylinder synthesizer with resonant intake and exhaust, gearbox, wind, tire slip, per-wheel surface and load response, gravel impulses, barrier impacts and cabin filtering. The app can run without audio output. AppKit supplies keyboard events and GameController supplies analog input. Losing focus pauses manual play and silences the mix.

## 008 · Frame budget

A 60 Hz interval is about 16.67 ms. Log CPU submission, simulation, Metal completion and display presentation independently. Overlapping submissions make a reciprocal GPU duration unsuitable for estimating display FPS. See [display link pacing](https://developer.apple.com/documentation/metal/achieving-smooth-frame-rates-with-a-metal-display-link).

## 009 · Vertical dynamics

A 1,325 kg vehicle with a 0.47 m center-of-mass height integrates body heave, pitch, roll and four unsprung displacements around static equilibrium. The model uses small angles, distinct compression and rebound curves, stops at +51 / −72 mm and semi-implicit Euler integration. Vertical load is `max(0, Fz0 + kt × (road − hub))` relative to nominal height. It directly limits tire forces. See the [suspension reference](https://www.mdpi.com/2073-8994/13/12/2442).

| Model input | Front | Rear |
| --- | --- | --- |
| Axle to center of mass | 1.29 m | 1.39 m |
| Unsprung mass per wheel | 37 kg | 41 kg |
| Wheel spring rate | 53,400 N/m | 60,100 N/m |
| Left-right coupling | 13,400 N/m | 8,800 N/m |
| Radial tire stiffness | 262,000 N/m | 262,000 N/m |

## 010 · Track-specific frames

[Mount Panorama](mount-panorama.md) supplies 4,096 metric stations. The renderer and physics share height, slope, bank and road boundaries. Gravity projects onto the road frame and slope changes alter wheel load.

## 011 · Separate reference clocks

Live ghost position uses elapsed lap time. Timing deltas use first arrival at equal distance. Replay aligns each car's entry to a corner. Recordings sample at 120 Hz with interpolated line crossings. [Timing rules](time-trial.md) describe invalidation and persistence.

## 012 · One visible ghost surface

The ghost shares vehicle transforms. A depth-only pass precedes blending the visible exterior and outline. This prevents internal surfaces from stacking opacity. Mirror and 512 × 256 corner inset use their own data. Ghosts do not enter shadow or reflection maps.

## 013 · Opaque specialization

After profiling the world pass, split opaque and coverage-dependent indices at load time. A `usesCoverage` function constant specializes shading while preserving bounds and LODs. Tests verify triangle counts. Metal 4 timestamp instrumentation can change overlap, so compare uninstrumented results too.

## 014 · Paused controller input

[Button handlers](https://developer.apple.com/documentation/gamecontroller/gccontrollerbuttoninput/pressedchangedhandler) keep menu actions available during pause without polling simulation. Treat controller changes separately from continuous axes. Test extended profiles and switching with a virtual controller.

## 015 · Session lighting and ambient visibility

Align the HDR sun and exposure across driving, mirrors, probes and review. Accept saturated image samples only near a confirmed solar peak. Shadow PCF accounts for receiver slope in light space. The CPU ambient baker traces 40 cosine-weighted hemisphere rays per selected vertex with a 5.4 m range and quadratic falloff. It excludes duplicate LODs, cutout foliage and sign lettering.

## 016 · Durable personal records

Reserve four recording slots for active, previous and comparison data and a fifth when saving to disk. Exchange indices to avoid copying whole laps. The original single-ghost format uses a temporary file and rename. Entry 032 supersedes that storage format for interactive driving. Keep an unsaved best in memory and retry at normal exit or track change. Validate data before reuse.

## 017 · Display pacing

Start at one preferred [display link interval](https://developer.apple.com/documentation/quartzcore/cametaldisplaylink/preferredframelatency). After 120 presented intervals request two if mean cadence falls below 57.5 FPS and at least 12 intervals exceed 20 ms. Pause, missing data or a gap over 90 ms reset observation. Size or scale changes restore the initial preference. macOS controls actual presentation. A steadier cadence can increase latency.

## 018 · Per-camera visibility

CPU profiling identified repeated per-batch encoding. GPU visibility separates opaque, cutout and wire groups. A gather step compacts visible indices for three indexed indirect draws per view. Main, mirror and replay views have independent ranges per slot. Debug completion checks range limits, continuity and counts. This trades more GPU allocation for fewer submissions from the CPU.

## 019 · Apex and exit

Sample 65 equal-distance points from entry to exit. Compare first arrivals relative to each entry. Subtract rounded marks for additive millisecond splits. With telemetry visible the trackside camera shifts the optical axis to keep both cars clear of the charts.

## 020 · Diffuse environment response

The near cube includes landscape, hills and HDR sky with direct sun handled separately. Approximate the clamped cosine with second-order harmonics following [Ramamoorthi and Hanrahan](https://lightfield.stanford.edu/papers/envmap/). [Integration tests](../tests/irradiance_tests.cpp) cover constant light, gradients and lobes.

## 021 · Automotive paint

[The specular lookup](../src/world/Specular.cpp) evaluates 96 × 96 angle and roughness pairs using 1,024 samples per pair at load time. The coat attenuates the substrate and the environment filter considers roughness and pixel footprint. Separate vehicle and world shader specializations keep vehicle shading out of the scenery path. References include [Heitz](https://jcgt.org/published/0007/04/01/), [PBRT](https://www.pbr-book.org/4ed/Reflection_Models/Roughness_Using_Microfacet_Theory) and [Filament](https://google.github.io/filament/Filament.html).

## 022 · Overlapping trajectories

Use scene and player depth to preserve the driver's silhouette when the cyan ghost overlaps it. Adjust fade by separation and framing. Check player paint visibility in difficult views including turns 16 and 18.

## 023 · Terrain and braking markers

Project tree bases onto the actual rendered mesh diagonal. Validate clearance with an independent spatial search. Anchor barrier paint in distance and height above the road. Check braking boards for legibility from both driving cameras.

## 024 · Thin fences

Four-sample coverage produced intermittent wire visibility. Blend thin wire over HDR after the sky within the same pass. [Temporal checks](../tests/fence_tests.cpp) compare 60 instants approaching The Chase.

## 025 · Digital steering

[Keyboard steering](../src/sim/SteeringInput.hpp) starts with key state, speed magnitude and held duration at 240 Hz. Changing direction restarts the ramp. Section 042 describes the response to a slide. There is no track or ghost input to the filter. Analog steering keeps its independent response.

## 026 · Finding time gains

Use displayed millisecond clocks for sorted corner differences. Ignore incomplete comparisons and preserve first occurrence on ties. Sector differences become final only at a crossing.

## 027 · Line comparison

[CornerPlan](../src/render/CornerPlan.hpp) uses a uniform plan scale to preserve road shape. HUD strokes pass transverse distance and half-width in output pixels. Fragment coverage smooths edges. Markers use two triangles each and keep the existing 32-byte vertex layout.

## 028 · Isolated sessions

Render to a private Metal texture without a drawable or visible window to test session transitions and controller behavior. This exercises the GPU while leaving foreground presentation and physical input as separate checks.

## 029 · Trackside microphone

[Trackside](../src/sim/Trackside.hpp) uses the apex camera position. Solve `te + distance(te) / 343 = t` for emission time with bounded iterations. Advance the synth clock according to propagation, use constant-power stereo and soften attenuation close to the microphone. Seeking resets the replay context. See [Doppler shift](https://openstax.org/books/university-physics-volume-1/pages/17-7-the-doppler-effect) and [delay interpolation](https://www.dsprelated.com/freebooks/pasp/Delay_Line_Signal_Interpolation.html).

## 030 · Manual scale changes

Use the [same recorded trajectory](render-scales.md) to evaluate native, MetalFX and MSL output. Key **4** selects the lower-cost 80% MSL option from the measured run. Pause shows requested scale and internal size. Telemetry reports the path actually used. Changing resolution preserves the trial.

## 031 · Native iPhone target

Keep macOS as the default CMake build. [The iPhone build](../cmake/iPhone.cmake) reuses the C++ simulation, trial state, renderer, HUD, audio synthesis and Metal shaders. Run asset generators on the build Mac and compile the shader library separately against the iPhoneOS SDK. A [UIKit scene](../src/iphone/Main.mm) owns the display link, motion manager, haptics and audio session. Core Audio uses RemoteIO on iOS.

Use one [layout in UIKit points](../src/iphone/Wheel.hpp) for Metal drawing and touch hit testing. Each finger retains its initial control until release or cancellation. Sample the latest gravity vector on the display callback and reject samples older than 200 ms. Touch steering takes priority. Submit normalized controls to the existing 240 Hz simulation. Scene deactivation pauses the drive, silences audio and drains GPU work. The [device test plan](iphone.md) separates offscreen coverage from hardware validation.

## 032 · Driver identity and persistence

Use the system SQLite library on both targets. A stable integer driver ID, a car ID and a circuit ID scope history and best-lap lookup. A profile name is editable display data and never a path component. The unique folded key prevents duplicate names regardless of letter case. Remember the current driver and each driver's committed car and circuit in the same database.

The [record book](../src/sim/Records.cpp) appends every valid result, including Unix completion time and the unrounded lap, sectors and corner windows. Only the fastest trajectory for each combination occupies a blob. Its checksum covers identity, geometry, timing and sample bytes. A write transaction protects the lap and the matching personal best. The writer serializes outstanding work on a utility queue with its own connection. It can coalesce best-ghost writes while retaining each finish. Save status changes only after the transaction completes. Pausing for the garage, deactivating the iPhone scene and normal exit drain pending saves. The regular draw path never queries the database.

Import a validated older file once per circuit for the original Bruma and driver 1, preserving the file. A partial failure leaves the import retryable. An unavailable store falls back to guest mode with an explicit warning. Profiles are local to the app container. The game has no identity service or cloud synchronization.

## 033 · Three cars on one rig

Keep the [car specifications](../src/sim/Cars.hpp) in immutable SI tables. Interpolate crank torque against rpm and include interval extrema when computing peak power. Integrate suspension, tire force, aerodynamic load and the transmission at 240 Hz, using the same input controller to check the [relative performance](garage.md#choosing-a-car) of all three cars. The active specification also controls the rev limit, firing sequence and intake and exhaust response.

Generate separate indexed meshes for the three bodies. Share a fixed hierarchy of suspension, wheels, steering, cockpit and driver parts. A replay uses the active car's mesh and never crosses car IDs. The wheel baker stores rest-space distances in tire and rotor UVs, so material details rotate with the wheel. The scene owns all three meshes. Swapping driver or car reuses Metal resources when the circuit and lighting remain unchanged.

## 034 · Garage rendering and input

A [single layout](../src/render/GarageLayout.hpp) maps safe-area insets and drawable dimensions to logical controls for both Metal output and hit testing. The application thread owns menu state and lends a view to the renderer for one draw. Mouse and touch drag change the orbit of an off-axis perspective camera. The simulation stays parked. The display link can pause after a selection animation ends.

The [studio](../shaders/Studio.h) draws the car and its planar reflection as two instances in a single HDR pass with reverse depth. Analytic area-light reflections, a ground shadow and a separate tinted glazing pass frame the empty interior. The garage skips road visibility, world shadows and probe updates. The regular compositor draws text at output resolution after scene scaling. The circuit outline comes from the simulation centerline.

## 035 · Stable circuit IDs and geography

Store a circuit's key independently from the garage order. Keep Bahía Clara at 0, Mount Panorama at 1 and append Spa-Francorchamps at 2. A transactional [SQLite upgrade](../src/sim/Records.cpp) widens the original circuit constraints while retaining driver and lap IDs, then checks foreign keys before commit. A database with an unrecognised version remains untouched. The garage reads track outlines and elevation profiles from the driving data. The [Spa baker](spa.md) preserves numeric source samples and runs offline. Both elevated tracks share the binary road reader, relief sampling and geometry tools. Each has independent scenery, markers, lighting data and timing gates.

## 036 · Race decisions and contact

[SessionConfig](../src/sim/Race.hpp) selects one of three disciplines and describes the immutable rules of the current run. A pending configuration remains independent while the garage is open. [LapRun](../src/sim/LapRun.hpp) drives scripted and live sessions through the same physics code. In a race the player remains entry zero and the field owns five other vehicles. The simulation thread computes all inputs before advancing any vehicle. Race setup propagates braking constraints backward around the lap using squared speeds, then stores the resulting speed targets for each model. Traffic decisions run every eighth step, staggered by driver. Each steering controller updates at the full physics rate.

Resolve close pairs in stable ID order. The narrow phase uses oriented car footprints and applies normal and friction impulses, including angular response. The simulation continues without an external rigid-body dependency. Recovery tests the approach of other cars and searches backwards. A stopped or reversed AI driver can use this process after five seconds. Tests count contacts and recoveries separately.

## 037 · Render the field with shared geometry

[Opponent index lists](../src/world/RivalGeometry.cpp) are generated on the asset worker. Each car shares the original vertex buffer across full, medium and distant draws. Reduction clusters by material and rigid part with deterministic tie-breaking. Wheels remain independent of body panels. Projected size, visibility and shadow coverage determine work for each camera. Every in-flight slot has distinct transforms for the field. Near vehicles can invalidate a local probe even when the player is stationary. Leaving a race clears the traffic mask.

The stands on the two elevated tracks also use shared geometry. Each [seating block](../src/world/Crowd.cpp) stores its own facing direction and bounds plus a contiguous slice of 48-byte seat records. The camera discards out-of-view and back-facing sections. Three levels of an instanced seated mesh keep silhouettes in distant views. Head and forearm motion comes from the simulation clock. Time trials and practice leave the stands empty. These figures receive scene lighting. They do not enter the reflection or shadow-caster passes.

The simulation samples tyre contact at 40 Hz. Only active histories within 205 m are copied into the published traffic state. The renderer packs the visible effects into a bounded per-slot buffer before a single instanced draw per participating camera. The same driver IDs index the directional engine voices. The race clock supplies light stages to the gantry, HUD and audio count-in. No gameplay decision relies on renderer timing or audio completion.

## 038 · Classification and records

A signed unwrapped distance preserves backwards travel across the seam. Every completed lap has an interpolated line-crossing timestamp. Only reaching the next full distance can award a new lap. Measured gaps use a fixed table of ten-metre gates shared by all entries. Distance is displayed when timings would be ambiguous. A finish timestamp takes precedence over station in classification. The player's finish freezes this order and shows remaining distances for any unfinished opponents.

The [time-trial recorder](../src/sim/TimeTrial.cpp) stays inactive in practice and races. A race lap begins at a standing start and allows contact and recovery. Keeping the modes separate preserves the meaning of the saved personal best and its ghost.

## 039 · Tyre grip and control near the limit

Keep the steering response at small inputs. [The tyre model](../src/sim/Tire.hpp) uses the same initial lateral stiffness as before. It now reduces the friction coefficient smoothly past peak slip and gives heavily loaded tyres diminishing returns. The previous 240 Hz contact supplies the slip ratio. The current wheel solve allocates the remaining force to acceleration or braking and bounds the final lateral component by the same friction circle. Unloaded tyres discard their stored side force. A locked rear tyre opposes the combined sliding velocity. The [tyre dynamics overview](https://www.racecar-engineering.com/tech-explained/tyre-dynamics/) and [combined slip reference](https://in.mathworks.com/help/vdynblks/ref/fialawheel2dof.html) informed the choice of variables. The curves are empirical game tuning for the three fictional cars. They have no measured tyre fit.

[Vehicle](../src/sim/Vehicle.cpp) applies the planar impulse before rotating both velocity components by the integrated change in heading. This avoids adding kinetic energy through a first-order change of basis during a spin. The speedometer, audio, surface marks and standstill checks use the magnitude of planar velocity. The transmission still uses signed wheel and forward speeds. A sliding driver can request more opposite lock as body sideslip grows past 2.5°. Releasing the wheel and actively steering into the slide have different outcomes in the [manoeuvre tests](../tests/maneuver_tests.cpp).

## 040 · Planning an overtake

At race setup, [RacingLine](../src/sim/RacingLine.cpp) reduces the integrated squared curvature of a closed path. The solver moves nodes along road normals inside a bounded corridor, refines the node spacing twice and samples a periodic cubic spline. Each model has separate speed targets for the free line and for traffic. A backward pass accounts for grade, crest loading, aerodynamic forces, bank and the tyre force still available while cornering. A second pass spans the start line. This is an approximate geometric solution. A minimum-time lap would require a different objective. See [TUM's discussion of racing trajectories](https://mediatum.ub.tum.de/doc/1749120/1749120.pdf#page=26).

[Racecraft](../src/sim/Racecraft.cpp) reads relative progress, road-frame velocity and projected body width at 30 Hz. It chooses a passing side, keeps it while there is overlap, limits repeated defensive moves and reserves space before returning to the line. [Steering and pedal control](../src/sim/Race.cpp) runs at 240 Hz and estimates tyre angles from axle loads. All cars use the same physics step. Difficulty only changes driver inputs. Position, elapsed gaps and the player's pace never change vehicle specifications.

Sample the strongest wake for each car from the previous tick. Drag and downforce can fall by up to 25% and 14% respectively. The effect fades by 85 m and depends on heading, speed, separation across the road and elevation. Multiple wakes never add together. [Newbon, Sims-Williams and Dominy](https://saemobilus.sae.org/articles/aerodynamic-analysis-grand-prix-cars-operating-wake-flows-2017-01-1546) provide background on the effect of wake flows. The coefficients and spatial limits here are game parameters. Time trials, including the ghost, have undisturbed airflow.

## 041 · Personal best at the first crossing

Use [one default reference](../src/sim/TimeTrial.hpp) in the garage, drive, mobile HUD, replay and automated runs. Keep the original numeric values of the telemetry modes. Select the fastest valid recording for the current local driver, car and circuit. The existing database already stores its 120 Hz poses and exact sector and corner crossings. A restarted session can therefore race that lap as soon as its own timer starts. Keep the last lap available as a separate choice. A slower lap goes into history without replacing the record. A new record becomes the reference at the following start, and the result sheet retains the comparison available at the finish. The [persistence tests](../tests/records_tests.cpp) reopen the same database and compare times and playback positions.

## 042 · Keyboard control at the grip limit

In 0.5.0, sampling the keys on each display callback lost a press and release delivered within that interval. Subtracting the two key states also requested a straight wheel when both directions were down. [Drive](../src/app/Drive.cpp) now tracks the physical arrows and WASD separately, using press order to choose among the held keys. A steering press survives its release until the worker consumes it. A tap lasts at least four physics steps (16.7 ms) unless superseded. The latest direction replaces any queued one. Pause, focus loss and garage entry clear the controls.

The [digital controller](../src/sim/SteeringInput.hpp) leaves the tyre coefficients, engine map and normal steering ramp intact. When rear axle slip exceeds 1.8° and a driven wheel has positive slip above 13%, a smooth curve can trim up to 60% of a keyboard throttle request. Full travel remains available on a straight. While correcting oversteer, the wheel unwinds quickly through centre, then gives finer control over the expanded opposite lock. Holding the key still allows full lock.

## 043 · Releasing a direction on Mac

In 0.5.1, the controller could request up to 3.5° of steering for half a second after release to align the wheels with the front axle's motion. Even with a zero target, exponential damping left visible steering travel. In 0.5.2, releasing the last held direction sets a zero target and unwinds the remaining angle over 24 steps. The return blends linear and quadratic rates. The final step removes all residual angle. A new direction or analog input interrupts the return. The [vehicle](../src/sim/Vehicle.cpp) continues to integrate tyre forces, lateral velocity and yaw. The gamepad, touch controls, scripted driver and AI keep the regular rack response.

[AppKit](../src/app/Main.mm) starts each turn and accepts releases even when the window's first responder changes. While the game window has focus, [GameController](https://developer.apple.com/documentation/gamecontroller/gckeyboard) can also release the eight driving keys on a [separate queue](https://developer.apple.com/documentation/gamecontroller/gcdevice/handlerqueue). This path can only clear a held key. It has a weak reference to the driving state and no access to the driver database or renderer. A missing keyboard profile leaves AppKit in charge.

The [simulation worker](../src/sim/Simulation.cpp) consumes the held keys and latest tap under a short lock on each tick, including catch-up steps. Duplicate releases have no effect. Releasing a newer key can expose a held older direction without generating another tap. The [release tests](testing.md#mac-keyboard-recovery) separate steering travel from display timing.

## 044 · One surface model for a whole event

The event fixes its [weather](../src/sim/Conditions.hpp) for all six drivers. [RoadFilm.h](../src/sim/RoadFilm.h) evaluates a position-dependent coverage field in C++ and MSL. The solver samples each tire separately. Pickup, drainage and cooling continue at 240 Hz when the display misses a frame. Wet highlights, wheel spray and tire hiss follow the same conditions. Coverage is dimensionless. This model has no fluid transport between depressions.

One phase function drives the wiper mechanism and its sound. On the GPU the blade path determines when each region of glass last cleared. The reverse-depth test keeps rain behind hands, controls and the mirror housing. A narrow strip of existing glass indices draws the ceramic border in the same render pass. The final glass layer adds dashboard reflection and carries the water height in the negative range of the floating-point alpha channel. The resolve reconstructs an optical slope without a second copy of the scene.

## 045 · Recoverable slides and persistent damage

The tire solver budgets longitudinal and lateral forces together. The direction of sliding friction at lock follows the contact velocity. Releasing the brake lets the wheel spin up again. Countersteer is subject to the same force, heat and load limits as the original turn. The [maneuver tests](dynamics.md#recovery-regression) distinguish a catch from an immediate return of the steering rack.

Use the contact impulse per unit mass to assess a strike. A high-speed scrape along a barrier may do little mechanical damage. A perpendicular strike at the same road speed can end the session. Repeated contact passes within a tick separate a pile-up without billing the same pair for a second impact. The solver carries four damaged body regions, independent tire damage and a drivetrain state. Recovery preserves damage, toe error, temperatures and charge. Starting another event supplies a fresh car.

The [shared deformation code](../shaders/Damage.h) maps those values and peak impact speed to panel motion, a folded mirror, a bent wing and tire shape. The mirror camera reflects the driver's incident ray about the rotated glass normal. The shadow, inspection view and running car use the same deformed geometry. Sparks, fragments and cracks are visual effects. This approximation has no material fracture solver or detachable rigid bodies.

## 046 · Electric drive and acoustic feedback

The [Arco E](dynamics.md#arco-e) uses the same axles, tire contact, steering input and race logic as the combustion cars. A fixed reduction connects the rear motor to the differential. The solver integrates signed battery power, limits regeneration near full charge, and assigns the remaining braking demand to the disks. Controls, instruments and the driver aids see the same available torque.

The audio callback receives an immutable [control snapshot](../src/app/DriveSound.hpp). The display thread evaluates traffic, reflections and camera motion. [Synth](../src/audio/Synth.cpp) keeps oscillator, noise and delay state across buffers, including the independent front and rear contact sounds. Offline exports use this path too. See the [acoustic tests](sound.md#verification).

## 047 · Assistance and comparable laps

The four options have stable bit positions shared by settings, HUD and telemetry. [Guidance](../src/render/Guidance.hpp) computes a display-only profile using the car's available braking and cornering capacity. Thirty-two samples follow the car around the loop. Road-space labels take their speed at the center of the plate and use the instrument glyph atlas. The wet and dry lines stay on the road as the camera moves.

Traction control, stability control and ABS operate through existing torque and brake inputs. Any combination of these three selects the assisted record class. The visual guide alone keeps the original class. Driver, vehicle, circuit, weather and class identify the fastest saved ghost. The [matrix](dynamics.md#comparing-assistance-on-a-timed-lap) checks identical states with the visual guide toggled.

## 048 · The finish line and the official result

[Race](../src/sim/Race.cpp) interpolates crossings within each physics tick. The physical crossing and official time are separate. A confirmed shortcut increments the penalty. The player stops at the flag and stops exchanging contact or wake forces. Rivals run until their times can no longer affect the player's place. During that interval the provisional table hides the stopped car, accepts pause and shows the remaining time. A bounded worker drain on exit covers a close immediately after crossing. Leaving before the finish earns no payment.

The [track limits rules](racing.md#track-limits-and-classification) account for legal kerb use, re-entry and distance returned by recovery. They apply to every entrant. A lap with a recovery or a confirmed cut cannot set the race's fastest lap. Time trials use their own validity rule.

## 049 · One award per event

Use an event identifier across write attempts. The award ledger and its lap or race detail commit together in the local [record book](../src/sim/Records.cpp). Receipts carry the balance at that commit, so opening another driver's card cannot change an earlier promotion. The renderer performs no database queries. The local [career](career.md) tracks credits and seven reputation ranks. Neither currency buys grip or changes the AI. Profiles from earlier schemas retain their times without retroactive payment.

## 050 · Reading performance and physics together

The [frame log](../src/render/Metrics.hpp) carries the active weather and aid masks, actual interventions, energy, tire and brake state, damage, mirror count, penalties and classification state. The optional GPU pass timestamps include the wet reflection. [The report tool](../tools/medir.py) accepts archived schemas. On new runs it also checks the physical and corrected times, field ranges and validity of a pending result. A submitted frame, a timed GPU interval and a drawable presented on screen are distinct observations.

## 051 · Light through the windows

The local reflection cube already supplies 1,536 incoming directions for diffuse lighting. In the driver's view, weight these same samples toward the windscreen and the two side windows in chassis space. Normalize each lobe by its own integrated solid angle. Its RGB triplet fits in the spare lanes of the nine [irradiance coefficients](../src/render/Irradiance.h). Changing cameras or rotating in place invalidates that cache even if the car has not advanced.

The [cabin shader](../shaders/Cabin.h) approximates the diffuse contribution of each window with a finite disk. Interpolate it from vertices, then evaluate grain, contact occlusion, direct shadows and the reflected direction per pixel. A reflection from a polished switch sees bright scenery only inside the projected bounds of the glass. Separate pipeline variants keep this interpolant out of the terrain, other vehicles and exterior cameras. Both stages use the same function constant.

The cabin still uses approximate window shapes and an artistic bounce term. It does not trace multiple bounces between the dashboard and the driver's suit. `world.irradiance` integrates constant and linear incident fields. `metal4.conditions` reads the actual buffer in every frame slot while alternating cameras at rest.

## 052 · Keep a driver visible in traffic

A narrow LED strip can be thinner than one cell of the [opponent mesh reduction](../src/world/RivalGeometry.cpp). Keep the original outward-facing emitter vertices even at a distance. At the intermediate level keep wipers and wing endplates intact, cluster the driver separately from the shell, and retain the original transforms for steering and suspension. The helmet uses finer cells than the dashboard. Omit the live instrument faces. These cars do not display the player's lap time.

Use the intermediate level above 32 projected pixels per metre, including in mirrors. It has three contiguous index ranges for glass, opaque surfaces and the masked deck. Render the glass after the opaque field using the same optical model as nearby cars. At or below 32 pixels per metre the glass is opaque. Above 108 pixels per metre the main camera draws the complete car. The independent shadow and reflection passes keep a lower triangle budget. The offscreen `--full-grid` option allows a matched comparison.

## 053 · Filter local and distant radiance together

After the [local scene](../src/render/Renderer.cpp) writes depth on the six cube faces, draw one far-plane triangle per face into the same attachments. Only uncovered samples need the sky, distant ridges and haze. [Both the GPU and the reference integrator](../src/render/Irradiance.h) derive their directions from the cube face projection. Generating mipmaps after compositing makes a coarse reflection an average over the whole scene, even along rooflines and trees. The clear coat, wet asphalt and diffuse convolution can each use a single cube lookup per direction. The sun disk stays in the direct lighting term.

Each in-flight slot tracks translation, cabin orientation, weather, nearby opponents, bodywork damage and lamp state. The overcast sky moves with simulation time, so a parked car refreshes the cube as clouds advance. During pause the clock stops. The [GPU tests](../tests/conditions_gpu_tests.cpp) advance the sky on a stationary car and then restore the earlier time. A rival reflecting itself and distant architectural glass still use the separate horizon function because the probe origin follows the player.

## 054 · Carry loose material across the surface boundary

Each [wheel](../src/sim/Vehicle.hpp) owns its retained deposit. Contact and rolling distance change the deposit at simulation rate. Steering aids, lap recording and rendering consume the resulting state. The advisory estimates the grip of the dirtiest tire over the next few meters. Its transient adjustment stays outside the cached braking envelope. On an otherwise clean road the line recovers progressively without rebuilding a lap of pace samples.

[TireTrail](../src/sim/TireTrail.hpp) distinguishes a slide from rolling off the shoulder. Sliding keeps its skid ribbon. A rolling tire leaves a faint plume which decays with its deposit. In dry gravel [Metal](../shaders/Race.metal) reuses the inactive ribbon triangles to throw individual stones on short ballistic arcs. A stone falls to its local road plane and cannot damage another car. The tire material uses the wheel's rotating coordinates in both the world and the [inspection bay](../shaders/Studio.h), so a paused car keeps the marks in place. These visual details do not feed forces back to the simulation.

## 055 · Register damage to the glazing

The windshield and rear window slope in opposite directions. [Projecting](../src/render/BladePath.h) each onto its own tangent plane keeps both drops and fracture lengths in local meters. The taller Cala roof uses its own rear tangent. [The mesh test](../tests/mesh_tests.cpp) compares every exposed rear triangle edge to its projection. The cabin, chase view and inspection stage share these coordinates.

Two fixed sites on the laminated windshield respond to front and flank damage. An impact on the other side can add fissures without swapping the previous origin across the car. [The shader](../shaders/Weather.h) adds fine cell boundaries to simulate a broken side pane retained by film, with a distant average below pixel scale. The [Metal test](../tests/conditions_gpu_tests.cpp) follows bright pixels in the driver's field of view across two successive contacts. It allows small changes in reflected light and occlusion.

Evaluate screen-space derivatives for both fracture sites before selecting their contributions. Evaluating one inside a divergent branch made a repeated draw of the same car produce different hairline cracks. Keep the droplet footprint continuous too. [WaterDrop.h](../src/render/WaterDrop.h) reserves space in the rotated cell for each bead's radius, stretch and travel. The car shader blends three body-local projections so a bead follows the paint through a change in heading.

## 056 · Preserve the skyline in the mirrors

A hard distance cutoff saved work but removed the hill behind the bridge at Spa. The circuit vertex function now skips vehicle deformation while retaining flags and moving branches. The [terrain builder](../src/world/BathurstLand.cpp) records each 5 m cell's highest vertex and minimum elevations over 3 × 3, 9 × 9 and 27 × 27 cells. This adds one 4.11 MiB buffer on the two elevated circuits. Bahía Clara uses the frustum alone.

[Each camera](../src/render/Coverage.hpp) must start above the ground, including its entire near plane. The test extends at most 360 m and allows for the tile diagonal and elevation difference when verifying that every intervening tile uses the continuous high-detail surface. The [visibility kernel](../shaders/Race.metal) takes cross sections of the rays to a batch's bounding box. A batch can be skipped if an entire section lies below opaque ground. Sparse probes may miss opportunities to discard geometry. A missing height sample, oversized footprint or unsafe camera keeps the original draw.

The Spa grandstand plinth uses separate depths for its concrete and metal returns. Coplanar faces made one of the stripes appear and disappear with changes in transform precision. The mesh test checks all twelve ends. The raked slab and the canopy run continuously along each stand, with a single structural frame at each shared aisle.

## 057 · Follow the tyre footprint

The suspension measures hub displacement from static equilibrium. Subtracting the whole normal load again would lift a resting tyre by its static spring deflection. Pass the preload and the current deflection separately, along with the road normal transformed into each spinning wheel's own frame. The same [profile](../shaders/Damage.h) drives shadows, reflections, traffic, the ghost and the close car. The contact patch cannot pull an airborne wheel down, change the brake disc or feed extra grip into the simulation.

On steep bends, a nearest centreline chord can jump between two equally close neighbours on opposite sides of a road section. [Locate the foot between the cross sections](../src/render/TyreGround.hpp) and interpolate the height of the matching asphalt triangle. Use the smooth station normal to keep the sidewall from snapping at a diagonal. At a kerb, fit the plane across both shoulders of a nominal 280 mm footprint and move it up to clear the crest. Blend back to load-based deformation outside the paved runoff. This approximates a footprint with a single plane. Severe impacts on loose ground can still leave a gap or clip a tread edge.

Keep the stagger of loads and hub positions in the live suspension solve. For stored laps, [interpolate](../src/sim/TimeTrial.cpp) the recorded normal forces between adjacent 120 Hz keys so the ghost and the audio in a slow-motion replay change continuously. This requires no new recording fields.

## 058 · Look through the rear glass

The interior mirror uses the same centre, orientation, setback and projection in the [mirror camera](../src/render/View.cpp) and the [rear-pane intersection](../src/render/RearGlass.h). Two tangent corrections place each reflected ray on a polynomial fit of the original canopy. Match the heater lines, ceramic border, droplets and fracture sites to the exterior glass in metres. The interior reflector stays dry. Outside mirrors still carry their own water.

The Bruma and Filo render their own wing into the centre mirror from a contiguous range of original indices. The supports bend with rear damage. The separate HUD mirror in an exterior view keeps the unobstructed camera. The interior approximation excludes seat backs and trim reflected inside the glass.

## 059 · Block direct sunlight under full cloud cover

In the storm preset the overcast dome has already replaced the solar disc. A small direct term still produced hard reflections from polished surfaces and required both moving shadow maps. [Use the same test](../src/render/Frame.h) for solar irradiance, the two depth passes, foliage, the dashboard reflection and the scene. Rain keeps a weaker directional component. The inspection stage always has its own softboxes. Ambient occlusion, contact shadows, the light probe and reflected brake lamps remain active in all three weather presets.

A competitor behind the camera may still be visible in a body panel. Populate the [opponent transforms](../src/render/Renderer.cpp) for the reflection cube independently of the shadow casters. The GPU tests alternate the weather through all three frame slots, check for stale depth and verify a mixed grid with five reflected cars outside the camera frustum.

## 060 · Filter radiance and material coverage explicitly

A readback on the M1 Pro showed that the previous mip generation path selected the lower-right texel of each 2 × 2 patch. In one local environment all 523,776 channel values below level zero matched that sample. This made narrow highlights, foliage and distance markers unstable. The observation applies to this configuration. The implementation does not depend on a driver choosing a particular reconstruction filter.

[Material levels](../src/render/Filtering.hpp) use disjoint texture views and a linear-light area average. The colour channels of sRGB surfaces are decoded on read and encoded on write. Premultiplied leaf coverage, numeric maps and masks stay linear. The last 15-to-7 and 3-to-1 reductions integrate partial rows right through the bottom edge. A barrier separates dependent dispatches. Source and destination bindings expire after the load commands finish. Directional signs use anisotropic filtering and a slight increase in contrast once a stroke approaches one pixel.

For the 256 × 256 cube faces, [one dispatch](../shaders/Filtering.h) builds five filtered levels. A group reads 32 × 32 samples, averages each 2 × 2 block and weights the next levels by the solid angle at each block centre. The same kernel processes the distant ridges once and the local radiance when a frame slot needs a fresh reflection. The filter keeps 3 KiB of scratch per group. Each group owns every output texel it writes. The local pass begins after the cube's fragments and completes before projecting the diffuse light onto spherical harmonics. Filtering inside each face approximates the footprint of a rough reflection. It omits GGX convolution across face boundaries.

The [Metal shading language specification](https://developer.apple.com/metal/Metal-Shading-Language-Specification.pdf) describes cube access in section 6.13.6. The [GPU capability tables](https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf) distinguish formats that can be written from those supporting simultaneous read and write through one view. The two views here reference separate levels of the same allocation. No second copy of the environment is required.

## 061 · Preserve detail in headlights and sun glints

The first bright band on a silver Bruma in the Spa grid test persisted when we disabled all lamp emission. Separating direct, indirect and emissive contributions identified the highlight as direct sunlight on the bumper. The [display curve](../shaders/Race.metal) adds a quadratic term to its denominator above 0.73 in scaled scene units. The curve and its first derivative are continuous at the join. Matching the second-order coefficients makes the limit one. It leaves the dark cabin response intact.

[Headlights](../shaders/Lamps.h) retain a different origin for each optical profile in the V coordinate. The vertex stage selects the profile before rasterization. All vertices on a triangle must agree, since a partially covered pixel can have an extrapolated V at the pixel centre. Limit the profile at the edge of an emitter and blend towards its average when the footprint is too wide to resolve it. The [mesh checks](../tests/mesh_tests.cpp) enforce the profile boundaries, and [Metal checks](../tests/conditions_gpu_tests.cpp) look for a continuous, bright diffuser with unclipped highlights.

## 062 · Fit the player's sun map to the car

The [camera code](../src/render/View.cpp) projects an envelope around the body onto the two light axes and caps each extent by the former 2.70 m sphere. The high-sun preset aligns one axis with the projection of the car's longitudinal axis. For the evening presets, world up keeps the basis defined when the road crests towards the sun. The preset is fixed for an event.

The CPU calculates the two half extents and both bias terms once per car projection. The full-size pass and corner replay read the same `carSunFilter` values from [the frame](../src/render/Frame.h) during [shadow filtering](../shaders/Race.metal). The depth slope uses each axis separately. The normal and depth offsets follow the mean texel footprint. Four bilinear comparisons integrate a separable 1-2-1 kernel on the car. The track and showroom keep their 1-1-1 kernels. The same 1024 × 1024 texture serves all live views of the player's car. [Camera tests](../tests/camera_tests.cpp) include the mirrors, splitter, spoiler and roof in the coverage checks.

## 063 · Find suspension height across a corner

[RideSurface](../src/sim/RideSurface.hpp) brackets each contact between adjacent transverse sections. A cubic Hermite curve connects their banked elevations with continuous longitudinal slope. Subtract the height of the chassis reference plane before converting back to single precision. The [rendered footprint](../src/render/TyreGround.hpp) uses the same section search and still meets the triangles of the rendered surface.

The timing system keeps its original projection. The tyre still encounters the raised profile of each kerb. [Vehicle tests](../tests/vehicle_features_tests.cpp) exercise transitions through real lift, braking and changing steering load.

## 064 · Rejoin without gaining ground

[Race recovery](../src/sim/Race.cpp) searches backwards in 8 m intervals. After applying the existing longitudinal exclusion zone, it looks for traffic within two seconds that could run out of braking distance in the selected weather. When necessary it places the stationary car on the opposite side, inside both the track edge and the barrier. It checks the new position against the projection used by the lap clock and moves back if the projection would give the driver any distance. This preserves contact and damage rules for returning cars.

## 065 · Water left in the air

In wet races, [SprayMeter](../src/sim/Spray.h) samples the two halves of the player's windscreen against recent rear-tyre paths at 40 Hz. The CPU uses the same mean plume expansion, transport and suspension time as the particles. Path length, tyre load, standing water and the receiver's speed affect the signal. Only particle rendering adds the turbulent displacement.

The [sound](sound.md) follows a 75 ms average. Each side keeps four integrals covering the last 75, 250, 600 and 1,400 ms. The [glass shader](../shaders/Weather.h) interpolates the history at the time since the last pass of the blade. The [wiper clock](../src/sim/Wipers.h) includes both strokes and the parked interval. Fine spray on unwiped glass drains over 600 ms. The history belongs to the race, so a camera cut or render stall cannot clear it. The plume is a local optical and acoustic estimate. It never alters the tyre contact forces.

## 066 · Keep local light draws in order

The probe draws geometry within 68 m of each bounding sphere. The near sun pass uses 94 m. Both formerly scanned all non-wire ranges at every submission. [LocalLightRanges](../src/render/Coverage.hpp) reserves room once and retains the original order. It rebuilds when the query point moves more than 48 m from the cached centre. The broad phase includes that extra distance and a rounding margin. Each pass still uses its own exact distance and LOD rule. The static sun map scans the original scene once.

The CPU also regenerates the phase of spray particles at each draw, including during replay. [TireTrail](../src/sim/TireTrail.hpp) now divides the float inputs in double precision before subtracting the nearest multiple of the period with one fused operation. A float reciprocal changed the direction of some particles at the half-period boundary. The [replay test](../tests/trial_tests.cpp) checks both sides of these boundaries, ties and signed zero against the previous remainder function.

## 067 · Keep the tyre solver in charge

[ContactDynamics](../src/sim/ContactDynamics.hpp) resolves impulse and moment at a point on the overlapping bodies. A supported vehicle uses its longitudinal, lateral and vertical motion, yaw and the suspension's pitch and roll. A tumbling car uses its own world velocity and inertia tensor. The hull test includes height and attitude so that cars passing above one another can miss. The same response works for the local driver and rivals. The solver still has a fixed 240 Hz step.

[Setup](../src/sim/Setup.hpp) describes the cold car. [Stint](../src/sim/Stint.hpp) tracks energy and tyre condition over time. The [workshop](../src/sim/Workshop.cpp) and a live race use the same vehicle definitions. A held-out [steering comparison](telemetry-reference.md) bounds one part of the tyre model. Its error does not measure rollover, damage, wet traction or wheel feedback.

## 068 · Separate the season from a visit to the track

[Campaign](../src/sim/Campaign.hpp) describes the permitted car, conditions, qualifying, rewards and progression. [Weekend](../src/sim/Weekend.cpp) handles track activity such as qualifying and service. The garage can inspect results after a restart. The [season test](../tests/season_tests.cpp) closes and reopens the driver record between events and earns the next licence or entry through the normal simulation.

A corner rehearsal has a different lifetime. [TurnTrace](../src/sim/Coach.hpp) stores 65 evenly spaced passages. Progress is measured from the entry, so a later starting time never counts as a braking mistake. A 16-interval window finds a part of the turn where the driver lost time. The chart, track line and text refer to that same part of the road. [DrillLayout](../src/render/DrillLayout.hpp) owns the wide and compact report positions used by both the renderer and mouse.

## 069 · Film a race from recorded state

[RaceTape](../src/sim/Broadcast.hpp) retains 45 seconds at 40 Hz and an older race history at 10 Hz for up to 30 minutes. Its keys contain the car poses, field, tyre marks and simulation ticks. [Highlights](../src/sim/Highlights.cpp) maintains an event index. A camera cut can change subject and lens without running physics again. The clip editor replays the chosen time range through the renderer, synthesizes sound at the new cursor and sends frames to the [movie writer](../src/app/MovieWriter.hpp). The [photo pass](../src/render/Photography.cpp) samples one paused scene across the lens. Neither export changes race results.

[WaterLine](../src/sim/WaterLine.hpp) records rear tyre sweeps at circuit stations. Rain replenishes the cells against one session clock. The three-level tree copies only the written path while a replay or a render request holds an older root. A 128 by 256 byte window of this field can travel to the GPU. Practice lap records stay independent of other drivers' lines.

## 070 · Scale the expensive passes separately

[Coverage](../src/render/Coverage.hpp) filters local light work conservatively before submission. A solid shadow caster only writes depth. Cutout foliage still tests coverage. [Cloudscape](../shaders/Cloudscape.h) and [Projectors](../shaders/Projectors.h) take their lighting from the weather clock. [Pacing](../src/app/Pacing.hpp) handles the presentation queue independently of the 240 Hz simulation. The [measurement tool](../tools/fps.py) distinguishes work on the GPU, elapsed frame time and a presentation timestamp. Only the last can establish what the player saw.

## 071 · Trust the simulation on the league host

Single-player profiles and local rewards stay available offline. An operator can run the [league host](../server/autodromo.py) for shared standings, ghosts and duels. A submitted lap contains inputs. The host replays them through the [native library](../server/host.cpp) before accepting a time. A live room advances two drivers on the host. The [client timeline](../src/online/DuelTimeline.hpp) buffers the returned states and the presentation reuses the ordinary race cameras. Reconnecting or scrubbing a replay cannot submit a corrected position or finish time. See the [operator notes](league.md#operator-notes) for the deployment boundary.
