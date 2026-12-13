# Architecture decision record

The initial playable build established decisions 001–009. Mount Panorama, record keeping and replay work extended them through 030. See the [dependency review](references.md), [measurement protocol](performance.md) and [tests](testing.md) for the evidence behind the choices.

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

Reserve four recording slots for active, previous and comparison data and a fifth when saving to disk. Exchange indices to avoid copying whole laps. The background writer uses a temporary file and rename. Keep an unsaved best in memory and retry at normal exit or track change. Validate data before reuse.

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

[Keyboard steering](../src/sim/SteeringInput.hpp) depends on key state, speed magnitude and held duration at 240 Hz. Changing direction restarts the ramp. There is no track or ghost input to the filter. Analog steering keeps its independent response.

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
