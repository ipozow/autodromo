# A race weekend

Use **Y** from the Mac garage to enter **Carrera**, then **Q / E** to move through the tabs. Use the vertical arrows to pick an item, left or right to change it, and **Enter** to confirm. **B** returns to the garage. The controller uses the shoulder buttons to change tabs. **L** on the keyboard and **Y** on a controller open the alternate view in **Escuela**, **Copas** and **Taller**.

For a direct local race with all the sporting rules enabled, run the following command from a compatibility build.

```sh
build/compat/Autodromo.app/Contents/MacOS/Autodromo \
  --race --track bahia --car bruma --weekend --laps 3 --dynamic --guide --abs
```

## Set up the car

Buy or select a car in **Tienda**. Open **Taller** and choose cold pressure, springs, differential, wing, transmission, tyres and starting fuel. **L** opens the secondary settings. Compare a change in **Pruebas** with **J** and change the surface with **C**. Run a practice session before entering a championship. Free time trials use stock performance parts and fixed conditions so that credit purchases cannot buy a faster leaderboard lap.

| Control | What changes |
| --- | --- |
| Presión en frío, Presión trasera | Choose 165–245 kPa cold. Each rear trim step shifts the rear pair by 5 kPa within the same limits |
| Suspensión, Compresión, Extensión | A spring step changes stiffness by 10%. Each damper step changes compression or rebound by 7.5% |
| Barras | Move roll stiffness between axles, 9% per step in opposing directions |
| Bloqueo diferencial, Retención | Change locking under power and at closed throttle. The coast setting blends out by 20% throttle |
| Carga aerodinámica, Balance | A wing step changes downforce by 12% and drag by 3.4%. Balance shifts the load between axles |
| Frenada, desarrollo | Move braking effort forward or rearward by one percentage point per step. Each final-drive step changes the ratio by 2% |
| Combustible | Set the initial fill between 1 and 48 L. The electric Arco starts with a charged pack |
| Caja | Automatic, sequential or manual clutch for combustion engines. Arco has a fixed ratio |

Use **[ / ]** for a lower or higher gear. In clutch mode hold **Q** before pressing the shift key and release after selecting the gear. The clutch must be at least 72% depressed. An over-rev interlock can reject the downshift. On a gamepad use **LB / RB** to shift, **X** for the clutch and **Y** for the camera. The clutch model controls drive torque and selection. It does not simulate a complete flywheel, stall and restart sequence.

## Wheel and pedals

1. In the Mac garage open **O → V** for **Ajustes → Volante y pedales**. Enable the device and check that the input meters move. The game uses the macOS Game Controller racing wheel profile. Accelerator, brake and clutch are separate inputs. A missing pedal can use the corresponding fallback control.
2. Centre the wheel and release all pedals. Start **Calibrar recorridos**, sweep to both stops and depress each installed pedal fully. Confirm once the limits have been recorded. The dead zone, usable travel and brake response can then be adjusted. Profiles are stored locally by product name.
3. Paddles work in the manual modes. Select **Palanca en H** only when the physical profile exposes a pattern shifter.
4. **Retorno de fuerza** is off by default. When a single compatible wheel and a matching macOS constant-force driver are present, the requested gain can be raised in 5% steps up to 30%. The value is session-only. There is no device-wide calibration implicit in the percentage. The equivalent launch options are `--wheel --ffb 0.05`.

The feedback signal uses the vehicle state, including the front tyres and road disturbance. Effects expire in 70 ms. A paused session, loss of signal, pit assistance or a rollover stops output. Disconnecting or giving up window focus releases the device. A working input profile alone cannot establish that the driver accepts forces. Automated tests cover mapping and generated commands. Direction and feel on a particular physical wheel still require verification.

## Race control

Under **Reglas** choose the session below. The **Monomarca** default uses the selected car model. **Mixta** includes all four. **Por clase** uses installed power per tonne. Turismo covers cars below 180 kW/t. Gran Turismo covers 180 through 294 kW/t. Prototipo starts at 295 kW/t.

- **Clasificación** gives each driver one clear flying lap. Times are compared at the last common timing loop and the line. Going outside the limits for a third of a second, taking a substantial hit or failing to finish invalidates a run. **Z** can abandon your qualifying run. Valid times form the front of the grid. With qualifying disabled the player starts fourth.
- **Comisarios** enables local yellow flags in response to a crash, spin, stopped car or rollover. The yellow sector runs from 270 m before to 40 m beyond the incident, including across the timing line. Slow to 80 km/h. Sustained speeds over 83 km/h for three seconds add a three-second penalty. The signal clears after six seconds without renewal.
- **Parada en boxes** enables strategy. In a three- or five-lap event missing the required stop costs 25 s. An early plan targets lap one, a late one the penultimate lap and a balanced one the middle lap. A manual plan waits for the driver.
- **Clima y luz** can vary in practice or a race. A moving front changes rainfall and surface water at different rates. Headlights, cloud shadows, mirrors, wipers, spray, wet reflections and grip follow the session clock.

The five [driver profiles](../src/sim/Sport.hpp) combine aggression, wet pace, precision and preferred stop timing. The driver model can miss the apex or lift early under pressure. It uses repeatable seeded decisions. Opponents reconsider a stop when they detect a puncture, high wear, low energy, threatening rain or a yellow.

## Pit procedure

Watch the fuel or battery estimate, tyres, forecast and planned visit. **Z** or D-pad right requests or cancels a stop before commitment. Press **F** or tap D-pad down to cycle the next compound. The automatic selection considers surface film, the short forecast and distance after the stop. **Mixto** is the grooved road set, **Resistencia** the hard set, **Blando** the soft dry set, **Lluvia** the wet set and **Turismo** a lower-grip road option with a [measured steering reference](telemetry-reference.md).

Stay on course and call early enough for the approach. A very late request can carry over to the next lap. Assistance brakes and steers through the lane. Cars queue for stalls and wait for a safe release. Tyres are replaced and energy restored. Existing body and mechanical damage stays with the car. The 12-second base time plus replenishment is a condensed game rule, including for the electric car. Resume control at the release message.

Use **N** on track or **Ajustes** to toggle the pit radio. Short Spanish messages report overlaps, flags, penalties, grip, service, the last lap and range. Brief stereo signals identify an occupied side. The cues use synthesized sound.

## Broadcast, photos and clips

Open TV with **E** during a race or practice, after classification, or from pause in a time trial. A live league race needs to finish first. The tape stores recent action at 40 Hz and a longer race archive at 10 Hz, up to about 30 minutes. It is kept in memory. Export a highlight before changing sessions.

| TV action | Mac key |
| --- | --- |
| Pause or play | Space |
| Seek or change subject | Left / right or up / down |
| Move between highlights | Tab / G |
| Cycle director, trackside, boom, rail, helicopter and reverse | C |
| Change playback speed | T |
| Toggle the broadcast overlay | H |
| Take a photograph | J |
| Edit a clip | V |
| Return | E or Esc |

Photo mode freezes the scene. Use the arrows to select and change a setting, **C** to change the preset, **I** for a grid and **Enter** to save a PNG in `~/Pictures/Autodromo`. The Mac movie editor sets start, end, camera, subject, speed, TV graphics and stereo audio. **Space** previews the selection. **Enter** renders an H.264 MP4 at 1920 × 1080 and 60 frames per second in `~/Movies/Autodromo`, with AAC audio when enabled. Encoding is independent of gameplay and its output rate is not a display measurement.

The podium scene uses the classified order, including penalties. **C** from an eligible result opens it again. For sporting rules and awards see [racing](racing.md) and [career](career.md).
