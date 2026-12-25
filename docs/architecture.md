# Architecture decision record

The initial playable build established decisions 001–009. Mount Panorama, record keeping and replay work extended them through 030. Entries 031–034 cover the phone target, per-driver timing, the vehicle lineup and the garage. Decisions 035–038 cover Spa, race dynamics, field rendering and timing. See the [dependency review](references.md), [measurement protocol](performance.md) and [tests](testing.md) for the evidence behind the choices.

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

The CPU coupe baker traces 48 directions per vertex against a bounding volume hierarchy and stores local visibility in the upper color byte. The `admesh` v4 loader validates signature, exact size, bounds, normal and coordinate values, indices, materials and triangle-aligned glass, exterior and cabin ranges before GPU allocation. Bruma S6 has 115,033 vertices of 40 bytes and 158,460 triangles with 32-bit indices. The exterior accounts for 93,790 triangles.

## 005 · Metal 4 submission

One queue and reusable command buffer serve three in-flight slots. Each owns an allocator, argument tables, uniforms, indirect arguments, HUD geometry and render targets. Residency separates permanent resources, resized targets and layer drawables. A shared event and completion report protect reuse. See Apple's [Metal 4 sample](https://developer.apple.com/documentation/metal/drawing-a-triangle-with-metal-4) and [synchronization guide](https://developer.apple.com/documentation/metal/resource-synchronization).

1. Generate mipmaps and capture the distant terrain into a static cube on startup.
2. Select groups and LOD on the GPU with wind displacement included in bounds. Gather visible indices per view.
3. Refresh a slot's 256²-per-face near probe after more than 22 cm of movement. Stabilize the 2048² sun shadow map on a texel grid. Render the 896 × 256 rear view when required.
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
