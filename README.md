# Autódromo

[![macOS CI](https://github.com/ipozow/autodromo/actions/workflows/ci.yml/badge.svg)](https://github.com/ipozow/autodromo/actions/workflows/ci.yml) [![License](https://img.shields.io/badge/license-Apache%202.0-blue)](LICENSE)

Autódromo is a native driving simulator for Apple silicon Macs. Race five computer-controlled drivers in a changing climate or enter a live two-driver race on a private league server. The Spanish interface includes driving lessons, licences, championships, a workshop, time trials and broadcast replays. Solo play works offline.

Version **0.7** includes four original cars and three circuits. Every driver owns a Cala R4 and can try the Bruma S6, Filo V8 and electric Arco E on loan. A driver can spend earned credits on a car, take it into a championship, sign for a team and change its setup and paint.

![A mixed grid on the Spa-Francorchamps start straight, rendered with Metal](docs/grid.png)

[Garage and profiles](docs/garage.md) · [Weather, assists and damage](docs/conditions.md) · [Race guide](docs/racing.md) · [Time trials](docs/time-trial.md) · [Career and reputation](docs/career.md) · [Race weekend](docs/weekend.md) · [Wheel and pedals](docs/weekend.md#wheel-and-pedals) · [League](docs/league.md) · [Spa-Francorchamps](docs/spa.md) · [Mount Panorama](docs/mount-panorama.md) · [Architecture](docs/architecture.md) · [Measurements](docs/performance.md) · [Testing](docs/testing.md) · [Roadmap](ROADMAP.md)

## Build and run

Use an **Apple silicon Mac** with full Xcode, a macOS 26 or later SDK and the Metal Toolchain, CMake 3.27 or later, and Python 3.9+ for the development tools. Select the full Xcode installation in Xcode Settings → Locations. If the Metal compiler is missing, run `xcodebuild -downloadComponent MetalToolchain` once.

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

The `release` preset targets Metal 4 on macOS 26+. For **macOS 15** use the Metal 3 compatibility preset instead.

```sh
cmake --preset compat
cmake --build --preset compat
ctest --preset compat
open build/compat/Autodromo.app
```

If the Metal Toolchain is mounted but unavailable to xcrun, set `-DAUTODROMO_METAL_BIN=/path/to/Metal.xctoolchain/usr/bin` on the configure command. The checkout includes the assets and pinned metal-cpp headers. Building and driving work offline once the tools are installed. The local build uses an ad hoc signature. Keep the app bundle intact when moving it. See [Xcode, debugging and packaging](docs/testing.md) for alternative builds and archive verification.

### Experimental iPhone target

The [experimental iPhone target](docs/iphone.md) shares parts of the simulation and renderer. Run `tools/iphone.sh check` to compile it without signing. Device compatibility, controls and performance need a physical iPhone.

## First session

- **H** in the garage opens **Guía del piloto**. Pick a topic and confirm to open that section of **Carrera**. On a controller use **X** from **Ajustes**.
- **N** in the opening garage suggests the next career objective. Confirm with **Enter**. **Y** opens **Carrera** directly. Use **Q / E** for sections, arrows to select or adjust and **Enter** to confirm.
- In **Escuela** press **L** to choose a short braking, apex or exit drill. **R** restarts with the same vehicle state. The debrief overlays your line and speed against the instructor and identifies where the gap changed most.
- Return to the full licence tests for a timed lap. With licence C and a car of your own you can enter the regional series. See the [career guide](docs/career.md) for unlocks, contracts, scoring and seasonal records.
- **Carrera → En línea** connects to a [league host](docs/league.md) for verified times, downloadable ghosts, invitations and rated duels. Each host maintains its own standings. No public server is configured.

After a personal best, open [Telemetria.command](tools/Telemetria.command) to save a local 120 Hz CSV and an [interactive comparison](docs/time-trial.md#offline-lap-review) of braking, speed and line.

## Set up a race

Open **Circuito** and select a track by its map and elevation profile. Choose **Sesión → Carrera**. Set **Distancia** to 1, 3 or 5 laps and **Dificultad** to Inicial, Sport or Experto. Use **G** to pick a single make, a mixed field or a power-to-weight class. Choose **Aceptar**, select your car with the arrows and press **A parrilla**.

The default grid puts you fourth. **Carrera → Reglas** offers qualifying, pit strategy and sporting rules. A multi-lap strategy race requires a stop. Press **Z** to request or cancel a visit and **F** to change the next tyres before service. Local yellows call for 80 km/h. **N** on track controls short team messages and directional audio alerts. At the finish replay the broadcast with **E**. In playback **J** opens photo mode and **V** opens the video editor. See the [weekend guide](docs/weekend.md) for details.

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

![The personal best in cyan at The Esses, with a corner replay inset rendered by Metal](docs/mount-panorama.png)

The cyan ghost follows your **fastest valid lap** for this driver, car, circuit, weather and assist class. The line alone keeps you in the manual class. It starts at your first timed crossing if you have a saved record on this device. With a new combination, finish the first valid lap to set the reference. The main delta tells you how far ahead or behind you are at the same distance. The inset starts both cars at the entry to the last corner. A green negative number means you gained time there. Press **E** to replay that corner or **F** for the full timing sheet. In the sheet press **D**, **Space**, then **T** to inspect your biggest loss. **P** returns to the track.

| Action | Keyboard | Extended gamepad |
| --- | --- | --- |
| Accelerate / brake | W / S or ↑ / ↓ | RT / LT |
| Steer | A / D or ← / → | Left stick |
| Manual downshift / upshift / clutch | [ / ] / Q | LB / RB / X |
| Pit request / next tyres in a strategy race | Z / F | D-pad right / tap down |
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

In manual mode **Y** on the controller cycles cameras. Hold D-pad down to open telemetry in an automatic strategy race. From a timed run **F → D → Enter** starts an isolated practice run for the selected corner.

**Tiempos** in the garage lists valid laps in the selected class and conditions. Open a lap to inspect its sectors and individual corners. **Mejor personal** is the default. Press **G** to switch to **Vuelta anterior** or hide the ghost. See [driver controls, lap history and migration](docs/garage.md). Back up the Records folder before upgrading if you plan to run an older version again.

While paused, use **Tab** or the arrow keys to choose the track, **L** to cycle through time trial, race and practice, and **K** for lighting, including night and a continuous cycle. **Enter** starts a new session. **P** keeps the current one. Losing focus pauses local play and mutes the game. A live duel continues on the host.

Interactive play defaults to **adaptive resolution**. Press **0** to restore it after a manual change. **1** and **2** request 67% or 80% per axis with MetalFX spatial scaling when available and a shader fallback. **3** restores native rendering. **4** selects the built-in MSL filter at 80%. The HUD stays at display resolution. See the [render scale study](docs/render-scales.md) before choosing a setting for a particular Mac.

## Inside the simulator

| Area | Current implementation | Limits |
| --- | --- | --- |
| Simulation | [C++23 physics](docs/dynamics.md) at 240 Hz, independent suspension, combined slip, pressure, wear, fuel, battery, clutch, adjustable chassis, airborne contacts and rollovers | Reduced vehicle model. [Instrumented steering comparison](docs/telemetry-reference.md) covers specific manoeuvres |
| Racing | [Racecraft](src/sim/Racecraft.cpp), five rival personalities, qualifying, strategy, weather, penalties and championship tables | Six cars offline. The [league](docs/league.md) supports two live seats per race |
| Coaching | [Time trials](docs/time-trial.md), corner analysis and repeatable drills, a personal record and a saved league target | Reference laps need comparable conditions and assists |
| Scene | [Terrain](src/world), animated crews, spectators, [cockpits](docs/cockpit.md), [vegetation](docs/vegetation.md), volumetric clouds, wet roads, rubber, dirt and spray | Approximate road survey, interpreted venues and weather |
| Graphics | [Metal](src/render), [MSL](shaders/Race.metal), local reflections, diffuse transport, contact shadows, MSAA, motion vectors, adaptive scaling | SDR raster output. Film and photo export are offline jobs |
| Sound and input | [Procedural sound](docs/sound.md), electric drive, spatial rivals, Doppler, warnings, keyboard, gamepad and optional wheel | Synthetic acoustics. Wheel support depends on the device and driver |
| Diagnostics | [Frame budget](docs/performance.md), CPU and GPU phases, physics, memory, thermals and display timestamps | Offscreen timings cannot establish displayed FPS |

Run `build/release/Autodromo.app/Contents/MacOS/Autodromo --help` for recording and benchmark options. The [offline trailer tool](tools/spot/README.md) is a separate build target. Historical measurements are available in the [0.2 preview](https://github.com/ipozow/autodromo/releases/tag/v0.2.0). Normal tests use small [fixtures](tests/fixtures/panorama).

## Contributing and licensing

See [contributing](CONTRIBUTING.md), [security reporting](SECURITY.md) and the [dependency review](docs/references.md).

Autódromo's original code, shaders, documentation and original assets are licensed under [Apache 2.0](LICENSE). See [NOTICE](NOTICE) for scope and trademarks. Apple [metal-cpp](third_party/metal-cpp/LICENSE.txt), Poly Haven photography, NSW road and elevation data, SPW orthophotos and terrain data, and Copernicus imagery retain their respective terms. [Asset notices](assets/NOTICE.md) cover the game and its rendered images. Contains modified Copernicus Sentinel data 2025.
