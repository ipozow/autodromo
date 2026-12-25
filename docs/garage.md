# Garage, drivers and saved laps

On a fresh installation the first driver is **Piloto 1**. The starting combination is the Bruma S6, Mount Panorama, daylight and time trial. Each profile remembers the car and circuit from its last committed selection. Choose a driver's name to switch. Select **Renombrar** to change the active name without losing results. Select **Nuevo piloto** to create a separate history.

![A Filo V8 on the Metal studio stage with the car, circuit, lighting and ghost controls](garage.png)

## Choosing a car

Drag across the car to inspect it. Use the arrows to change models. The [vehicle specifications](../src/sim/Cars.hpp) drive the power, torque and mass shown on the left. A semi-automatic six-speed transaxle drives the rear wheels. The models share suspension hard points and tire radius.

| Model | Engine | Peak power | Peak torque | Mass | 0–100 km/h | Braking distance | Bahía Clara | Mount Panorama | Spa-Francorchamps |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Cala R4 | Inline four | 145 kW | 236 Nm | 1,190 kg | 6.202 s | 39.63 m | 1:21.645 | 3:32.377 | 4:00.546 |
| Bruma S6 | V6 | 296 kW | 437 Nm | 1,325 kg | 4.307 s | 36.66 m | 1:18.008 | 3:18.011 | 3:43.759 |
| Filo V8 | V8 | 456 kW | 623 Nm | 1,280 kg | 3.557 s | 32.00 m | 1:16.690 | 3:11.214 | 3:37.103 |

These are **in-simulation measurements** from the 0.5 development build. Run `build/release/fleet_tests assets` and [the Spa test](../tests/spa_tests.cpp) with `build/release/spa_tests assets` after building. The [test](../tests/fleet_tests.cpp) applies full throttle from rest on the Bahía Clara grid, interpolates the crossing of 100 km/h and measures stopping distance from the next simulation tick under full braking. Lap times use the same deterministic driving controller from the standard grid at 240 Hz. They describe that controller and setup. They do not predict real cars, human lap records or GPU performance.

## Garage controls

The interface uses Spanish labels. Click or tap the corresponding action, or use these controls on Mac.

| Action | Keyboard | Extended gamepad |
| --- | --- | --- |
| Previous / next car | Left / right | D-pad left / right |
| Profiles / saved times | U / F or up / down | D-pad up / down |
| Circuit / lighting | Tab / K | LB / RB |
| Open the session selector | L | Y |
| Select time trial, race or practice | Left / right, Enter | D-pad left / right, A |
| Choose laps / difficulty in race setup | Up / down | LB / RB |
| Switch between one-make and mixed in race setup | G | X |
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

## Reading saved results

**Tiempos** lists completed valid laps for the active driver, car and circuit, newest first. Switch car or circuit to inspect another combination. The table shows local date and time, the lap, three sectors and the gap to the personal record. Open a lap to see the corner times, including all 23 turns at Mount Panorama, 19 at Spa-Francorchamps and eight at Bahía Clara. An orange edge shows the selected row. Teal marks personal bests. **Empate** means the displayed lap time matches the record to a millisecond. Full-precision crossing times determine which recording the game retains.

**Mejor personal** is the default. At the first timed crossing the cyan ghost starts the fastest valid lap saved for the current driver, car and circuit on this device. A faster finish replaces it immediately for the next lap. An exact tie, a slower time or an invalid lap keeps the record intact. Choose **Vuelta anterior** to chase the last valid lap of the current session. Historical lap entries keep split times. Only the best trajectory persists between sessions. See [the timing guide](time-trial.md) for turn replay, validity and comparison clocks.

## Local storage and migration

On macOS, the game uses `~/Library/Application Support/Autodromo/Records/Autodromo.sqlite3`. On iPhone, the database is inside the app's Application Support directory under `Records`. The game has no account service or cross-device sync. Profiles share a device and anyone with access to the app can view or rename them. Use a nickname. To back up a Mac installation, quit the game normally and copy the entire Records directory.

Version 0.4 upgrades the local SQLite schema from 1 to 2 in a single transaction. The new circuit key extends the two existing IDs. Profile IDs, active selection, lap IDs, sector and corner times, and best recordings are retained. An integrity failure rolls back the migration. Older builds cannot read schema 2. Keep a copy of the original Records directory if you intend to downgrade.

On first launch with older files, each validated `mount-panorama.ghost` or `bahia-clara.ghost` becomes a lap and best recording for the first driver with the Bruma S6. Source files stay intact. Older versions only retained each circuit's best, so earlier, slower laps cannot be reconstructed. Reopening the game skips already imported circuits.

**Vuelta guardada** or **Récord personal guardado** confirms a successful write. **Error al guardar** means the result may only be in memory. Keep the app open, check available space and return to the garage to retry. **Modo invitado** indicates the game could not open its store at startup. A guest can drive without saving. Normal shutdown waits for outstanding writes. A forced quit can lose a pending result.
