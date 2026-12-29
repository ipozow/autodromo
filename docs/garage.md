# Garage, drivers and saved laps

On a fresh installation the first driver is **Piloto 1**. The starting combination is the Bruma S6, Mount Panorama, daylight, dry conditions and time trial. Starting a run saves its car, circuit, weather and four assist switches for the active driver. Choose a driver's name to switch. Select **Renombrar** to change the active name without losing results. Select **Nuevo piloto** to create a separate history, balance and rank.

![A Filo V8 on the Metal studio stage with the car, circuit, lighting and ghost controls](garage.png)

## Choosing a car

The opening garage remembers profiles. **N** suggests the [next objective](career.md#a-first-season) and **Y** opens **Carrera**. The Cala R4 is included for each driver. Other models can be driven on loan in free sessions or bought with credits. Performance figures on the active car card account for fitted power upgrades in practice and racing. Time trials return to stock performance.


Drag across the car to inspect it. Use the arrows to change models. The [vehicle specifications](../src/sim/Cars.hpp) drive the power, torque and mass shown on the left. The three combustion cars use a six-speed transaxle. The [Arco E](dynamics.md#arco-e) drives through a single reduction and recovers energy under braking. All four cars use rear-wheel drive and share suspension hard points and tire radius.

| Model | Engine | Peak power | Peak torque | Mass | 0–100 km/h | Braking distance | Bahía Clara | Mount Panorama | Spa-Francorchamps |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Cala R4 | Inline four | 145 kW | 236 Nm | 1,190 kg | 6.202 s | 39.63 m | 1:21.645 | 3:32.344 | 4:00.528 |
| Bruma S6 | V6 | 296 kW | 437 Nm | 1,325 kg | 4.307 s | 36.66 m | 1:18.008 | 3:17.997 | 3:43.748 |
| Filo V8 | V8 | 456 kW | 623 Nm | 1,280 kg | 3.557 s | 32.00 m | 1:16.690 | 3:11.204 | 3:37.097 |
| Arco E | Single motor | 346 kW | 520 Nm | 1,670 kg | 4.231 s | 34.51 m | 1:17.401 | 3:15.398 | 3:40.866 |

These are **in-simulation measurements** from the 0.6 development build on dry asphalt with optional assists off. Run `build/release/fleet_tests assets` and [the Spa test](../tests/spa_tests.cpp) with `build/release/spa_tests assets` after building. The [test](../tests/fleet_tests.cpp) applies full throttle from rest on the Bahía Clara grid, interpolates the crossing of 100 km/h and measures stopping distance from the next simulation tick under full braking. Lap times use the same deterministic driving controller from the standard grid at 240 Hz. They describe that controller and setup. They do not predict real cars, human lap records or GPU performance.

## Garage controls

The interface uses Spanish labels. Click or tap the corresponding action, or use these controls on Mac. **Guía del piloto** shows three steps, the controls in use and a shortcut to each of the nine career sections. Open it from the garage or use H on a career page to focus on that topic. Entering the section never confirms a purchase, starts a session or contacts a server.

| Action | Keyboard | Extended gamepad |
| --- | --- | --- |
| Previous / next car | Left / right | D-pad left / right |
| Profiles / saved times | U / F or up / down | D-pad up / down |
| Circuit / lighting | Tab / K | LB / RB |
| Open the session selector | L | Y |
| Weather and assists from the garage | O | Menu |
| Pilot guide | H or the top-right guide button | X in Ajustes |
| Select guide topic / open section / close guide | Arrows / Enter / Esc | D-pad / A / B |
| Move, select or toggle in Ajustes | Arrows, Enter | D-pad, A |
| Rewards for the active driver | J | LB in Pilotos |
| Previous / next rewards page | Left / right | D-pad left / right |
| Select time trial, race or practice | Left / right, Enter | D-pad left / right, A |
| Choose laps / difficulty in race setup | Up / down | LB / RB |
| Cycle one-make, mixed and power class in race setup | G | X |
| Ghost reference | G | X |
| Start the selected run | Enter | A |
| Return one screen or resume the original run | Esc | B |
| Open garage while driving | B | Pause, then D-pad up |
| Pick a profile or inspect a lap | Up / down, Enter | D-pad up / down, A |
| Create / rename active driver in Pilotos | N / R | Y / X |
| Change driver page | Left / right | D-pad left / right |
| Change history page | 1 / 2 | RB / Y |

On Mac, type a name and press Enter. A name accepts up to 16 characters, including Latin letters such as Ñ, accented vowels, numbers and single internal spaces. Names are unique ignoring case. Use the on-screen keyboard for touch or gamepad input. With a controller press A to type, LB for letter case, X to erase, Y for a space and Menu to save. Escape or B cancels the edit.

**A parrilla** starts a new race. For time trials and practice, use **Salir a pista** or **Nueva tanda** if a drive is already open. **Continuar** resumes the original run. The current driver must match the driver who started the run to resume it. Practice and [races](racing.md) leave time-trial records unchanged. Click or tap the circuit tile to compare all three maps and elevation profiles. **Tab** or **LB** cycles circuits directly.

## Weather and rewards

Open **Ajustes** before starting a run. Choose a weather card, then toggle any combination of **Trazada y velocidad**, **Control de tracción**, **Control de estabilidad** and **Frenos ABS**. **V** opens [wheel settings](weekend.md#wheel-and-pedals) on Mac. **Radio de boxes** can be toggled independently from the aids. The footer shows the class for the next event. Resuming an active drive preserves that event's existing conditions. See [weather and driving aids](conditions.md).

Open **Premios** to check the current driver's balance, reputation, progress to the next rank and recent results. Use the arrows to page through older payments. The [reward guide](career.md) explains how position, race length, difficulty and clean driving affect each entry. A result belongs to the driver who started the event, even if a write finishes after switching profiles.

## Reading saved results

**Tiempos** lists completed valid laps for the active driver, car, circuit, weather and [assist class](career.md#comparing-lap-times), newest first. Change the selection to inspect another combination. The table shows local date and time, the lap, three sectors and the gap to the personal record. Open a lap to see the corner times, including all 23 turns at Mount Panorama, 19 at Spa-Francorchamps and eight at Bahía Clara. An orange edge shows the selected row. Teal marks personal bests. **Empate** means the displayed lap time matches the record to a millisecond. Full-precision crossing times determine which recording the game retains.

**Mejor personal** is the default. At the first timed crossing the cyan ghost starts the fastest valid lap saved for that combination on this device. A faster finish replaces it immediately for the next lap. An exact tie, a slower time or an invalid lap keeps the record intact. Choose **Vuelta anterior** to chase the last valid lap of the current session. Historical lap entries keep split times. Only the best trajectory persists between sessions. See [the timing guide](time-trial.md) for turn replay, validity and comparison clocks.

## Local storage and migration

On macOS, the game uses `~/Library/Application Support/Autodromo/Records/Autodromo.sqlite3`. On iPhone, the database is inside the app's Application Support directory under `Records`. Local profiles have no cross-device sync. League access is optional and has [its own storage](league.md#connect-a-pilot). Profiles share a device and anyone with access to the app can view or rename them. Use a nickname. To back up a Mac installation, quit the game normally and copy the entire Records directory.

Version 0.7 upgrades SQLite schemas 1 through 10 to schema 11 in a single transaction. Existing dry laps from before weather and assists belong to the manual class. Profile IDs, active selections, lap IDs, sector and corner times and best recordings are retained. An integrity failure rolls back the migration. Older builds cannot read schema 11. Keep a separate copy of the original Records directory before upgrading if you intend to downgrade. See the [migration and compatibility notes](career.md#storage-and-compatibility).

On first launch with older files, each validated `mount-panorama.ghost` or `bahia-clara.ghost` becomes a lap and best recording for the first driver with the Bruma S6. Source files stay intact. Older versions only retained each circuit's best, so earlier, slower laps cannot be reconstructed. Reopening the game skips already imported circuits.

**Vuelta guardada** or **Récord personal guardado** confirms a successful write. **Error al guardar** means the result may only be in memory. Keep the app open, check available space and return to the garage to retry. **Modo invitado** indicates the game could not open its store at startup. A guest can drive without saving. Normal shutdown waits for outstanding writes. A forced quit can lose a pending result.
