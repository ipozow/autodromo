# Autódromo

[![macOS CI](https://github.com/ipozow/autodromo/actions/workflows/ci.yml/badge.svg)](https://github.com/ipozow/autodromo/actions/workflows/ci.yml) [![License](https://img.shields.io/badge/license-Apache%202.0-blue)](LICENSE)

A single-player driving simulator for Apple silicon Macs. The 0.6 build opens in a 3D garage. Choose a Cala R4, Bruma S6, Filo V8 or electric Arco E. Race five AI drivers, practise or set a time at Spa-Francorchamps, Mount Panorama or Bahía Clara. Each local driver keeps a history, personal ghosts, credits and a reputation rank.

![A mixed grid on the Spa-Francorchamps start straight, rendered with Metal 4](docs/grid.png)

[Garage and profiles](docs/garage.md) · [Weather, assists and damage](docs/conditions.md) · [Race guide](docs/racing.md) · [Time trials](docs/time-trial.md) · [Rewards and reputation](docs/career.md) · [Spa-Francorchamps](docs/spa.md) · [Mount Panorama](docs/mount-panorama.md) · [Architecture](docs/architecture.md) · [Measurements](docs/performance.md) · [Testing](docs/testing.md) · [Roadmap](ROADMAP.md)

## Build and run

Use **macOS 26 or later on Apple silicon**, full Xcode with a macOS 26 or later SDK and the Metal Toolchain, CMake 3.27 or later, and Python 3.9+ for the development tools. Select the full Xcode installation in Xcode Settings → Locations. If the Metal compiler is missing, run `xcodebuild -downloadComponent MetalToolchain` once.

```sh
git clone https://github.com/ipozow/autodromo.git
cd autodromo
xcodebuild -version
xcrun --sdk macosx metal --version
cmake --preset release
cmake --build --preset release
ctest --preset release
python3 tests/test_mediciones.py -v
python3 tests/test_distribution.py -v
open build/release/Autodromo.app
```

The checkout includes the assets and pinned metal-cpp headers. Building and driving work offline once the tools are installed. The local build uses an ad hoc signature. Keep the app bundle intact when moving it. See [Xcode, debugging and packaging](docs/testing.md) for alternative builds and archive verification.

### Experimental iPhone target

The [experimental iPhone target](docs/iphone.md) shares parts of the simulation and renderer. The 0.6 work and validation described here cover macOS. Device compatibility, controls and performance need a separate iPhone build and test run.

## Set up a race

Open **Circuito** and select a track by its map and elevation profile. Choose **Sesión → Carrera**. Set **Distancia** to 1, 3 or 5 laps and **Dificultad** to Inicial, Sport or Experto. **Monomarca** puts everyone in your car. **Mixta** includes all four models and one rival in the same car as you. Choose **Aceptar**, select your car with the arrows and press **A parrilla**. You start fourth. The race clock starts when the lights change. The [racing guide](docs/racing.md) covers starts, overtaking and classification.

![Track selection with outlines and elevation profiles taken from the simulation](docs/circuits.png)

## Drive in the rain

Press **O** in the garage to open **Ajustes**. Pick **Lluvia** or **Tormenta** and switch on **Trazada y velocidad**. Follow the arrows towards the next corner. The numbers on the road are suggested speeds in km/h. Amber calls for easing off and red for braking. The guide is advisory. Traction control, stability control and ABS operate independently and start disabled.

![Rain on the Arco E windscreen, with the live mirrors and electric power display](docs/conditions.png)

After a collision, pause with **P**, then press **J** to inspect the car. Drag to rotate it. **R** on track returns the car to the road with the same damage. A terminal impact ends the run. Close inspection with **J** and press **Enter** to start again. See [weather, assists and damage](docs/conditions.md) for grip, recovery and dashboard warnings.

Press **J** in the garage to see **Premios**. A valid saved time-trial lap pays 40 credits and 2 reputation points. In a single-lap Inicial race the top three earn 600, 420 and 300 credits. Longer races and higher difficulty raise the reward. [Reputation](docs/career.md) tracks each driver's progress through seven ranks.

## Drive your first two timed laps

The interface is in Spanish. Open **Pilotos** to rename the first driver or add one. Use the arrows in **Garaje** to select a car. Click **Salir a pista** or press **Enter** to start. The first session defaults to the Bruma S6 at Mount Panorama.

Start 43 m before the line. Press **W** to accelerate and brake with **S** before the left turn at Hell Corner. The clock starts at the line. Finish a full lap without resetting the car.

Use smooth steering at speed. If the front pushes wide, ease off and unwind a little to regain grip. If the rear steps out under power, ease the throttle, steer briefly into the slide and straighten as it settles. A hard turn at full throttle can overwhelm the rear tyres even without the handbrake.

On Mac, tap **←** or **→** for small corrections. **A** and **D** work the same way. If two keys overlap, the most recent press wins. Release it to return to the other held direction. When you release the last direction, the [keyboard controller](docs/testing.md#mac-keyboard-recovery) centres the wheel in 100 ms of simulation time. A sliding car can still rotate after the wheels straighten. The keyboard eases the throttle during wheelspin in a turn. The stick and analog pedals keep their own response.

![The personal best in cyan at The Esses, with a corner replay inset rendered by Metal 4](docs/mount-panorama.png)

The cyan ghost follows your **fastest valid lap** for this driver, car, circuit, weather and assist class. The line alone keeps you in the manual class. It starts at your first timed crossing if you have a saved record on this device. With a new combination, finish the first valid lap to set the reference. The main delta tells you how far ahead or behind you are at the same distance. The inset starts both cars at the entry to the last corner. A green negative number means you gained time there. Press **E** to replay that corner or **F** for the full timing sheet. In the sheet press **D**, **Space**, then **T** to inspect your biggest loss. **P** returns to the track.

| Action | Keyboard | Extended gamepad |
| --- | --- | --- |
| Accelerate / brake | W / S or ↑ / ↓ | RT / LT |
| Steer | A / D or ← / → | Left stick |
| Reverse / handbrake | Hold X / Space | Hold B / A |
| Cycle camera / look back | C / hold V | RB / hold LB |
| Recover car and invalidate lap | R | D-pad left |
| Pause or resume | P or Esc | Menu |
| Inspect damage while paused | J | D-pad down |
| Return to garage | B | Menu, then D-pad up |
| Change ghost / toggle corner inset | G / I | Y / D-pad right |
| Last corner replay / timing sheet | E / F | D-pad up / X |
| Telemetry | T | D-pad down |
| Toggle HUD / mute | H / M | — |
| Full screen / quit | Control + Command + F / Command + Q | — |

**Tiempos** in the garage lists valid laps in the selected class and conditions. Open a lap to inspect its sectors and individual corners. **Mejor personal** is the default. Press **G** to switch to **Vuelta anterior** or hide the ghost. See [driver controls, lap history and migration](docs/garage.md). Back up the Records folder before upgrading if you plan to run an older version again.

While paused, use **Tab** or the arrow keys to choose the track, **L** to cycle through time trial, race and practice, and **K** to choose daylight, afternoon or sunset. **Enter** starts a new session. **P** keeps the current one. Losing focus pauses and mutes the game.

Native resolution is the default. **1** and **2** request 67% or 80% per axis with MetalFX spatial scaling when available and a shader fallback. **3** restores native rendering. **4** selects the built-in MSL filter at 80%. The HUD stays at display resolution. See the [render scale study](docs/render-scales.md) before choosing a setting for a particular Mac.

## Inside the simulator

| Area | Current implementation | Limits |
| --- | --- | --- |
| Simulation | [C++23 dynamics](docs/dynamics.md) at 240 Hz, independent suspension, combined slip, load sensitivity, tire and brake heat, wet patches, regenerative braking, aerodynamic and mechanical damage | Road-relative chassis, planar collisions and uncalibrated tires |
| Race | [Racing lines](src/sim/RacingLine.cpp), [passing and defence](src/sim/Racecraft.cpp), slipstream, contact, shared timing points and local results | Five opponents, standing starts and fixed race lengths |
| Time trial | 120 Hz recordings, sector and corner splits, synced replays and [local SQLite history](src/sim/Records.cpp) | One persistent best trajectory per driver, car, circuit, weather and assist class |
| Scene | [Track geometry](src/world), four original coupes, [articulated driver and cockpit](docs/cockpit.md), terrain, [vegetation](docs/vegetation.md), three light settings and three weather presets | Approximate road survey, interpreted buildings, fixed conditions per session |
| Graphics | [Metal 4](src/render), [MSL](shaders/Race.metal), GPU visibility, clear coat, local reflections, diffuse irradiance, wet asphalt, moving wipers, three mirrors, shadows, MSAA, motion vectors and spatial upscaling | Raster pipeline, SDR output, manual scale |
| Audio and input | [Core Audio synthesis](docs/sound.md), three firing patterns, electric drive and regeneration, tire scrub by axle, directional opponents, trackside Doppler, [AppKit and GameController](src/app) | Synthetic sources and uncalibrated vehicle acoustics |
| Diagnostics | Frame CSVs, CPU and GPU timings, physics, memory, geometry, temperature state and presentation history | Offscreen timings cannot establish displayed FPS |

Run `build/release/Autodromo.app/Contents/MacOS/Autodromo --help` for recording and benchmark options. The [offline trailer tool](tools/spot/README.md) is a separate build target. Historical measurements are available in the [0.2 preview](https://github.com/ipozow/autodromo/releases/tag/v0.2.0). Normal tests use small [fixtures](tests/fixtures/panorama).

## Contributing and licensing

See [contributing](CONTRIBUTING.md), [security reporting](SECURITY.md) and the [dependency review](docs/references.md).

Autódromo's original code, shaders, documentation and original assets are licensed under [Apache 2.0](LICENSE). See [NOTICE](NOTICE) for scope and trademarks. Apple [metal-cpp](third_party/metal-cpp/LICENSE.txt), Poly Haven photography, NSW road and elevation data, SPW orthophotos and terrain data, and Copernicus imagery retain their respective terms. [Asset notices](assets/NOTICE.md) cover the game and its rendered images. Contains modified Copernicus Sentinel data 2025.
