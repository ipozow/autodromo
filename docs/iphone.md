# Driving on iPhone

This experimental target runs the simulation, renderer and audio on a physical iPhone. Driving works offline. The first test device is an iPhone 13 Pro. Device performance, steering latency and sustained temperature still need measurement.

## Build on the Mac

Install the [Mac prerequisites](../README.md#build-and-run) and the iOS 26 or later SDK in Xcode. The phone needs iOS 26 or later and Metal 4. The build targets arm64 iPhone hardware. The simulator and Mac Catalyst are outside this build.

```sh
./tools/iphone.sh build
open build/iphone/Autodromo.xcodeproj
```

For a device SDK compile check without an installed simulator runtime, use `./tools/iphone.sh check`. This leaves the source icon intact and verifies the binary and assets. Packaging still needs the asset catalog compiler.

The script runs the car, track and icon generators on the Mac, compiles the shared C++23 libraries and Metal shaders for iOS, and builds an **unsigned** Release app in `build/iphone/Release-iphoneos`. It checks the Mach-O platform, architecture, device family, assets and license notices. Use `./tools/iphone.sh project` to generate the project without compiling the app. Run the script again after changing the content generators or their input data.

## Run on a phone

1. Connect and unlock the iPhone. Pair it in Xcode and follow [Apple’s Developer Mode instructions](https://developer.apple.com/documentation/xcode/enabling-developer-mode-on-a-device).
2. In the generated project, choose the **Autodromo** scheme and select the connected iPhone as the run destination.
3. On the **Autodromo** target, open **Signing & Capabilities**, leave automatic signing enabled and select your development team. Use a unique bundle identifier if Xcode requests one.
4. Run with **⌘R**. For performance checks choose **Release** under **Edit Scheme → Run → Info** and launch without the debugger attached.

The project is generated. To retain local signing choices across regenerations, set `IPHONE_TEAM` and `IPHONE_BUNDLE_ID` in your shell when running the script. With a valid local identity and provisioning profile, `./tools/iphone.sh signed` builds and verifies a signed Release bundle. Keep signing credentials out of the repository.

## Controls

Start in the [garage](garage.md). Tap **Pilotos** to create or rename a local driver with the on-screen keyboard. Tap the arrows to switch cars, drag across the car to rotate it, and tap the circuit, light, session or ghost to change the selection. **Salir a pista** starts a time trial or practice run. **Tiempos** in the garage shows stored laps and individual corner times.

To race, open **Circuito** for the three route maps. Tap a map, choose **Sesión → Carrera**, and tap the bottom controls to change the length, difficulty or grid. Tap **Aceptar**, then **A parrilla**. The top display shows your position, current lap and nearby competition. The rear view and side arrows help locate other cars. At the finish, tap **Reiniciar**, **Repetición TV** or **Garaje**. See [racing](racing.md) for gap and classification rules.

Hold the phone in landscape with the screen facing you. The first usable [Core Motion gravity sample](https://developer.apple.com/documentation/coremotion/getting-processed-device-motion-data) sets straight ahead. Tap **CENTRO** while holding the phone level to recalibrate. Turn clockwise to steer right. Tilt steering has a 1.25° dead zone. A 15° turn requests about 47% of the available steering input and 30° reaches full input in either direction. The touch bar retains its linear response.

| Control | Action |
| --- | --- |
| **GAS** and **FRENO** | Touch higher for more throttle or braking. Slide vertically to adjust. Lifting a finger releases that pedal. |
| Bar below the speed readout | Drag left or right for touch steering. This overrides tilt until you lift your finger. Use it when the phone is flat or motion data is unavailable. |
| **R** and **MANO** | Hold to reverse or apply the handbrake. |
| **+** and **−** | Shift up or down with a sequential or manual setup. For a manual change, hold **EMB.** above the clutch mark at 72%. |
| **Omitir** or **Boxes** | Skip qualifying and start at the back. In a strategy race the same area requests or cancels service until pit control takes over. Tap the lap time in the top left to cycle the next tyre compound. |
| **TV** | Open the replay from the top right in a race or practice, the pause menu, or the final standings. Drag the timeline to seek. Move between highlights, switch driver or lens, change speed, pause or return to driving. |
| Camera icon and pause | Change view or open session settings. **CONTINUAR** resumes the current run. **GARAJE** opens the garage with the selected track, lighting and mode. **NUEVA TANDA** starts a new session. |
| **TIEMPOS** and **REPETIR** during a time trial | Compare sectors and nearby corners, then review the selected turn. **GANÉ** and **PERDÍ** find the largest gains and losses. **PISTA** returns to driving. |

The default session is a time trial at Mount Panorama. The default **Mejor personal** ghost uses the fastest valid recording on this iPhone for your driver, car and circuit. It appears when you first cross the timing line, even after relaunching. A new combination needs one valid lap first. Tap **Fantasma** in the garage for the previous lap or a hidden ghost. All valid lap times and each best trajectory stay in the app’s Application Support directory. Keep the same bundle identifier when updating to retain this store. Removing the app can remove local results. Switching away pauses the session and releases held controls. The ambient audio session respects silent mode.

## Graphics and measurement

The renderer requests 60 Hz, uses one sample per pixel and draws the HUD at display resolution. The default **Auto** setting starts at 67% resolution per axis. It checks completed GPU work in 24-frame windows and can range from 50% to 82%. It disables bloom and motion blur below 67% and avoids increasing resolution during thermal pressure. In the pause menu, **RESOLUCIÓN** also offers fixed scales of 55%, 67% and 80% per axis. The MSL filter reconstructs the image. The lowest preset disables bloom and motion blur. At serious or critical thermal pressure the app temporarily requests 30 Hz and the lowest preset. Physics keeps its fixed 240 Hz step. **RENDIMIENTO** shows presentation rate, GPU time and scale while driving.

After the [Mac release build](../README.md#build-and-run), run the mobile input and offscreen checks with a physical Mac GPU.

```sh
ctest --test-dir build/release -R '^(input|metal4)\.(phone|garage)$' --output-on-failure
mkdir -p build/iphone-check
build/release/phone_gpu_tests build/release/generated build/iphone-check
build/release/garage_gpu_tests build/release/generated build/iphone-check
```

The images exercise the Metal HUD at 2532 × 1170 using a simulated safe area and test inputs. The Mac tests do not exercise UIKit event delivery, signing, Core Motion, haptics, RemoteIO or an iPhone GPU.

For an on-device check, record the model, OS, build revision, render setting and initial thermal state. Test both landscape orientations, a flat device, simultaneous pedal and steering input, audio, backgrounding and resuming. Complete two laps, inspect a replay and relaunch to check the local record. Repeat with a 15-minute Release session and capture presentation intervals, GPU time, memory and thermal state with Instruments. For motion-to-display latency, film the phone and its on-screen steering marker together with a high-speed camera and report the sample count and distribution.
