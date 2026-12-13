# Autódromo

[![macOS CI](https://github.com/ipozow/autodromo/actions/workflows/ci.yml/badge.svg)](https://github.com/ipozow/autodromo/actions/workflows/ci.yml) [![License](https://img.shields.io/badge/license-Apache%202.0-blue)](LICENSE)

A single-player driving simulator for Apple silicon Macs. The 0.2 technology preview opens in a time trial at Mount Panorama. Drive a lap in the Bruma S6, then compare both runs through each of the 23 corners. A shorter 1.8 km test circuit, Bahía Clara, is available from the pause menu.

![The previous lap in cyan at The Esses, with a corner replay inset rendered by Metal 4](docs/mount-panorama.png)

[Driving guide](docs/time-trial.md) · [Circuit and sources](docs/mount-panorama.md) · [Architecture](docs/architecture.md) · [Measurements](docs/performance.md) · [Testing](docs/testing.md) · [Roadmap](ROADMAP.md)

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
open build/release/Autodromo.app
```

The checkout includes the assets and pinned metal-cpp headers. Building and driving work offline once the tools are installed. The local build uses an ad hoc signature. Keep the app bundle intact when moving it. See [Xcode, debugging and packaging](docs/testing.md) for alternative builds and archive verification.

## Drive your first two laps

The interface is in Spanish. Start 43 m before the line. Press **W** to accelerate and brake with **S** before the left turn at Hell Corner. The clock starts at the line. Finish a full lap without resetting the car.

On lap two the cyan ghost follows the **previous valid lap** on its original clock. The main delta tells you how far ahead or behind you are at the same distance. The inset starts both cars at the entry to the last corner. A green negative number means you gained time there. Press **E** to replay that corner or **F** for the full timing sheet. In the sheet press **D**, **Space**, then **T** to inspect your biggest loss. **P** returns to the track.

| Action | Keyboard | Extended gamepad |
| --- | --- | --- |
| Accelerate / brake | W / S or ↑ / ↓ | RT / LT |
| Steer | A / D or ← / → | Left stick |
| Reverse / handbrake | Hold X / Space | Hold B / A |
| Cycle camera / look back | C / hold V | RB / hold LB |
| Recover car and invalidate lap | R | D-pad left |
| Pause or resume | P or Esc | Menu |
| Change ghost / toggle corner inset | G / I | Y / D-pad right |
| Last corner replay / timing sheet | E / F | D-pad up / X |
| Telemetry | T | D-pad down |
| Toggle HUD / mute | H / M | — |
| Full screen / quit | Control + Command + F / Command + Q | — |

While paused, use **Tab** or the arrow keys to choose the track, **L** to switch between time trial and practice, and **K** to choose daylight, afternoon or sunset. **Enter** starts a new session. **P** keeps the current one. Losing focus pauses and mutes the game.

Native resolution is the default. **1** and **2** request 67% or 80% per axis with MetalFX spatial scaling when available and a shader fallback. **3** restores native rendering. **4** selects the built-in MSL filter at 80%. The HUD stays at display resolution. See the [render scale study](docs/render-scales.md) before choosing a setting for a particular Mac.

## Inside the simulator

| Area | Current implementation | Limits |
| --- | --- | --- |
| Simulation | [C++23 dynamics](src/sim) at 240 Hz, four unsprung masses, springs, dampers, anti-roll bars, combined tire forces, Ackermann steering, transmission, drag and downforce | Road-relative chassis, simplified collisions and uncalibrated tires |
| Time trial | 120 Hz recordings, sector and corner splits, synced replays and local best laps | Solo practice with local records |
| Scene | [Track geometry](src/world), original procedural coupe, articulated driver, terrain, vegetation and three HDR skies | Approximate road survey, interpreted buildings, fixed light per session |
| Graphics | [Metal 4](src/render), [MSL](shaders/Race.metal), GPU visibility, clear coat, local reflections, diffuse irradiance, shadows, MSAA, motion vectors and spatial upscaling | Raster pipeline, SDR output, manual scale |
| Audio and input | [Core Audio synthesis](src/audio), trackside Doppler, [AppKit and GameController](src/app) | No measured engine recording or calibrated vehicle acoustics |
| Diagnostics | Frame CSVs, CPU and GPU timings, physics, memory, geometry, temperature state and presentation history | Offscreen timings cannot establish displayed FPS |

Run `build/release/Autodromo.app/Contents/MacOS/Autodromo --help` for recording and benchmark options. The [offline trailer tool](tools/spot/README.md) is a separate build target. Historical measurements are available in the [0.2 preview](https://github.com/ipozow/autodromo/releases/tag/v0.2.0). Normal tests use small [fixtures](tests/fixtures/panorama).

## Contributing and licensing

See [contributing](CONTRIBUTING.md), [security reporting](SECURITY.md) and the [dependency review](docs/references.md).

Autódromo's original code, shaders, documentation and original assets are licensed under [Apache 2.0](LICENSE). See [NOTICE](NOTICE) for scope and trademarks. Apple [metal-cpp](third_party/metal-cpp/LICENSE.txt), Poly Haven photography, NSW road and elevation data and Copernicus imagery retain their respective terms. [Asset notices](assets/NOTICE.md) cover the game and its rendered images. Contains modified Copernicus Sentinel data 2025.
