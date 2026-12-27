# Weather, driving aids and damage on Mac

From the [garage](garage.md), press **O** or choose **Ajustes**. Select the weather with the arrow keys and Enter, then use the four switches on the right. Select **Listo** and start an event. With a gamepad, use **Menu**, the D-pad and **A**. The same settings apply for a whole run. Starting a new run saves the selection for that driver.

## Reading the road

| Setting | What to expect | First adjustment |
| --- | --- | --- |
| **Seco** | The dry surface gives the tires their highest peak grip. | Learn where to lift, brake and turn in. |
| **Lluvia** | Grip falls with speed. Painted kerbs, paved runoff and asphalt react differently. | Brake earlier with the wheels pointing straight and feed in power on exit. |
| **Tormenta** | Standing water, spray and fog make the road harder to read. The two sides of the car can meet different amounts of water. | Leave space to the car ahead. Watch its brake lamps through the spray. |

The renderer and physics solver sample the [same road field](../src/sim/RoadFilm.h). Each wheel picks up and sheds water over several steps. The field describes relative coverage. It has no measured depth or flow between patches. Water cools the tires and brakes. The wipers and [their sound](sound.md) follow one cycle, including the rest at the bottom of each sweep.

In a wet race, the car ahead leaves mist over the line its rear tires took. Entering that mist adds fine drops to the windscreen. The patter and the amount of water can differ between the two sides. The next sweep clears the drops in the path of each blade. Look for a clearer sightline before committing to an overtake.

After an excursion, the tread carries a little gravel or grass back to the road. Grip comes back as each tire rolls clean. Take the first few meters gently, especially if just one side left the track. The [driving line](../src/render/Guidance.hpp) accounts for the dirtiest tire near the car. The wheel inspection shows the deposit and the CSV records each corner from `pickup_fl` to `pickup_rr`. These values range from zero to one, with one representing the maximum simulated deposit.

## Choosing assistance

![Rain selected in the garage, with the visual guide and ABS enabled](settings.png)

All four options start off. Each can be changed independently. On the HUD, an orange **TCS**, **ESC** or **ABS** badge means the system is intervening.

| Switch | What it changes | Trade-off |
| --- | --- | --- |
| **Trazada y velocidad** | Draws a line and suggested speeds on the road. | Follows a single approach. Traffic, a missed apex or a local patch of water may call for a different line or pace. |
| **Control de tracción** | Reduces drive torque as a rear wheel spins. | Limits acceleration while it intervenes. |
| **Control de estabilidad** | Can reduce torque and brake one front wheel when the rear steps out. | Costs speed. The handbrake overrides this intervention. |
| **Frenos ABS** | Releases and rebuilds service brake pressure at individual wheels. | Helps preserve steering on slippery pavement. Maximum pedal pressure can take longer to stop on a dry straight. |

![Suggested speed in km/h on the approach to a bend at Spa](guide.png)

Read the number at the point where it is painted. It is rounded to the nearest 5 km/h. Turquoise means there is room to accelerate on the planned line, amber means ease off and red means slow down. A second arrow appears behind each chevron as the excess speed rises. This also makes braking zones recognizable without relying on color. The color compares your current speed with the continuous profile. A plate can therefore begin changing color before you reach its rounded value.

The [guide](../src/render/Guidance.hpp) uses track geometry, elevation, braking distance, available grip, gearing and power. It lowers its target when tires or brakes overheat, when a car loses downforce or power, or when the Arco E is nearly out of charge. A puncture caps the advice at 60 km/h. The driver controls the actual speed.

The line leaves time trials in the manual class. Turning on one or more mechanical aids puts them in the assisted class. Neither class increases peak tire grip. See the [controlled comparison](dynamics.md#comparing-assistance-on-a-timed-lap) and [personal best rules](career.md#comparing-lap-times).

## Catching a slide

1. If the nose runs wide, ease off and reduce the steering angle. More lock can keep the front tires sliding.
2. If the rear moves left, ease the throttle and briefly steer left. If the rear moves right, steer right. A rising, rougher tire sound comes from the rear axle. The brighter rub comes from the front.
3. Ease out of the correction as the car points down the road again. Holding the opposite direction too long can cause a second slide. A short tap works better than full lock in a small slide.

With the keyboard, the last pressed direction wins while both keys overlap. Releasing the final direction returns the rack to center within 100 ms of simulation time. Body rotation can continue after the rack has centered. [Repeatable recovery tests](dynamics.md#recovery-regression) cover both directions and different reaction delays.

## Electric driving

The **Arco E** has a single forward ratio. The display shows **D** or **R**, battery charge and signed power in kW. Positive power draws from the pack. Negative power indicates regeneration. Lift on a straight and watch the bar move into its recovery range. A nearly full battery accepts less energy. The service brakes provide the rest of the requested braking within the available grip and brake temperature limits.

## Inspecting the car

Press **P** and then **J** to pause and inspect. On a gamepad, use **Menu** and **D-pad down**. Drag across the car or hold left or right to rotate it. Press **J** to return to the pause or results screen. Inspection stops the simulation, so the tires and brakes stay at the temperatures they had on entry.

![Inspection after a front-left impact in the Filo V8, with a puncture and loss of drive](inspection.png)

* **Daño por zona** reports the front, rear and each side. The largest speed change at impact measures the normal impulse per unit mass. A fast scrape along a barrier can cause less damage than hitting it head-on at a lower speed.
* **Ruedas** reports tire and brake temperatures in °C and individual damage. A puncture causes pressure loss over time. The hub drops, the tire bulges, drag increases and grip falls at that corner. Dashboard lights remain visible with the HUD off.
* **Efecto en el auto** shows changes in available torque, downforce and drag. Losing a front splitter and damaging a rear wing shift the balance in different directions. A car can remain driveable with reduced performance.

**R** returns a driveable car to the road. It carries over damage, temperatures and battery state. Recovery invalidates a timed lap and costs the clean-race bonus. A terminal impact cuts drive. After a short coast, the session ends and inspection opens automatically. Return to results, then press **Enter** to restart or **B** to go to the garage. A new event starts with a repaired car.

A punctured rear tire can make it impossible to pull away on a steep hill, particularly in the wet. Try gentle throttle or short taps on the accelerator. A hint appears near standstill and fades as the car picks up speed. If it cannot climb, press **P** and then **Enter** to start a new session with the car repaired. On a gamepad use **Menu** and then **A**. This abandons the unfinished run.

The [vehicle model](dynamics.md#impact-and-recovery) resolves planar contacts. The [bodywork](cockpit.md#collision-geometry) uses controlled folds and rigid pieces. Flying fragments are visual effects. The model cannot reconstruct real crashes, predict occupant loads or reproduce arbitrary tearing of a chassis.
