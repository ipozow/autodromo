# Driver records and reputation on macOS

Each local driver has a credit balance, a reputation score, a rank, and counts of wins, podiums, finished races and rewarded time-trial laps. Wins count toward podiums. Renaming a driver keeps all of these totals. Credits are a score at this stage. They do not buy upgrades. Reputation changes the driver's rank without changing the car, opponents or available circuits.

## Earning rewards

Each valid, saved [time-trial lap](time-trial.md) earns **40 credits and 2 reputation points**, including laps slower than the personal best. Recovery invalidates the current lap. Cross the line again and complete a full lap to earn the next reward.

In a [race](racing.md), the player's finishing position determines the base reward per lap.

| Finish | Credits | Reputation |
| --- | ---: | ---: |
| 1st | 600 | 30 |
| 2nd | 420 | 21 |
| 3rd | 300 | 15 |
| 4th | 180 | 9 |
| 5th | 135 | 6 |
| 6th | 100 | 4 |

Multiply both columns by race length (1, 3 or 5 laps) and difficulty (**Inicial** ×1.0, **Sport** ×1.2, **Experto** ×1.4). Round each total down once. A clean finish adds **3 reputation points per lap** after rounding. Finishing first in a clean three-lap **Experto** race earns 2,520 credits and 135 reputation points.

Contact with another car, a significant barrier impact, recovery, a confirmed shortcut or more than 30 metres of controlled, powered wrong-way driving costs the clean bonus. The direction warning alone carries no deduction. Spinning or briefly backing out does not count as sustained wrong-way driving.

Under the [track limits rule](racing.md#track-limits-and-classification), a shortcut requires **all four tires beyond the track and kerbs for at least half a second** and a **net saving of at least 75 cm** against the permitted inside line. Each confirmed shortcut adds at least one second, including on the last corner or after a driver already lost the bonus. The same rule applies to all six cars. The receipt records the corrected race time and final position. For example, finishing second after a penalty in a single-lap **Experto** race pays 588 credits and 29 reputation points.

Recovering before re-entry closes the excursion. Moving back to a clear gap offsets the distance saved. A recovery that gives back the gain costs the clean bonus and eligibility for fastest lap but adds no shortcut time. Repeated recovery commands cannot erase an assessed penalty or charge it twice.

Crossing between laps during a shortcut does not reset the distance or time checks. A longer excursion can increase the assessed time but incurs only one minimum. Fastest-lap eligibility is separate from the race payment. Completing the required distance still earns one reward for the final classification, even if every lap had a penalty.

Leaving before the finish, retiring with terminal damage, practicing, watching replays, running automated captures or driving as a guest earns nothing. Laps completed in a race never count as time-trial laps. The selected car, weather and assists do not multiply payouts.

## Reputation ranks

| Reputation | Rank |
| ---: | --- |
| 0 | Debutante |
| 50 | Club |
| 150 | Regional |
| 350 | Nacional |
| 750 | Internacional |
| 1,500 | Élite |
| 3,000 | Leyenda |

The score continues to accumulate after **Leyenda**. The `Career` API returns absolute thresholds with `rankFloor()` and `nextRank()`. At the highest rank `nextRank()` returns zero.

The race and time-trial views expose `reputationAfter` with the displayed reward. This optional value is the driver's total immediately after that payment. Subtract the reward's reputation points to check the previous rank. When several valid laps commit together, the live display describes the latest lap and the ledger retains every payment. A promotion on an earlier lap in the batch remains visible in **Premios**.

`RecordBook::saveWithReceipt` and `awardRaceWithReceipt` obtain the balance as part of the existing SQLite writes and return it only after commit. Another session can subsequently change the profile without altering this receipt. Duplicate events, failed saves, unpaid sessions and replay views expose no new balance. The renderer never needs to query the database to display rank progress.

## Recent rewards

Press **J** in the garage to open **Premios**. The left column tracks the
current rank and distance to the next one. In the example below a first-place
finish promoted the test driver to Club. A later podium took them to Regional.

![Sample history with two podiums, promotions, a record and regular laps](awards.png)

`RecordBook::recentAwards(driver, limit)` returns up to five payments by default, newest first. The list belongs to one driver across all cars, circuits, weather and assist settings. It follows payment order even when several laps finish in the same second, a save is retried or the system clock changes. A limit of zero or an unknown driver returns an empty list.

`RecordBook::awardPage(driver, offset, limit)` returns a page of the same payments and the number of visible receipts. The garage requests five at a time. Lap history remains a separate, category-specific list. A race can appear in the rewards list without adding a time-trial record.

Each `AwardEntry` includes the credits and reputation earned, the reputation balance after that result, and a Unix timestamp in seconds. A time trial uses the time of crossing and a race uses the time of payment. A position of zero identifies a time trial.

When `details` is true, the entry has a car, circuit, weather, elapsed seconds and lap count. Time trials read those values from the linked lap. Race results also include difficulty and clean status. Earlier race receipts keep their original date, position and amounts. They have `details=false` and a zero duration because the game did not record that information.

The awards page also shows the time-trial assistance class. **Récord actual** marks the current fastest lap for that driver, car, circuit, weather and class. An exact tie retains the earliest lap. The marker moves to a faster lap when the page is next read. It does not change the original payment, date or rank gain. Race receipts show the level and lap count instead.

The `promotion` field names the new rank on the payment that reached its threshold. It is null on other payments. For example, a driver on 48 points reaches **Club** with the next valid lap. The query reads the balance and payments in a single SQLite snapshot, so a short page can still identify the promotion even if earlier results are outside the page.

## Comparing lap times

The [garage](garage.md) remembers the last car, circuit, weather and four assist switches for each driver. Rankings, sector bests, lap history and the personal-best ghost use five keys.

1. Driver ID
2. Car
3. Circuit
4. Weather at the start of the session (dry, rain or storm)
5. Manual or assisted controls

The visual guide leaves the classification unchanged. Any combination of traction control, stability control or ABS moves the session into the assisted class. Turning on the guide alone therefore keeps an older dry manual ghost available. Selecting rain starts a separate set of results. The fastest valid recording in each class persists between sessions, and an exact tie retains the earlier recording.

Selecting a driver activates the profile by ID and reads its current preferences in the same transaction. An older driver list in another window cannot overwrite the car, circuit, weather or aids. Selecting the same driver again keeps that window's uncommitted setup until the driver starts a run.

The opening garage reads the results list. Starting a time trial loads the fastest committed recording for the selected driver and class, including an improvement saved in another session while the garage was open. Direct entry loads it during session setup. Resuming preserves the current comparison. Starting again from the garage loads the latest record. These reads happen before the driving worker starts.

Two runs can start before either sets a record. Each valid lap earns its own reward. The writer checks the winning lap in the same transaction that saves the new time, even if that time was already slower than the local record. If another run owns a faster recording or won an exact tie, the writer loads and validates it after committing. The simulation swaps in the new reference without copying the recording or waiting for the database. A failed refresh cannot roll back a committed payment.

## Storage and compatibility

Quit the game and copy `~/Library/Application Support/Autodromo/Records` before downgrading or moving data. Schema 5 upgrades versions 1 through 4 in one SQLite transaction. The writer rechecks the schema after acquiring the write lock, so a second launch can use the first launch's migration. A failed foreign-key check rolls the migration back. Older builds cannot read the new schema.

Versions 1 and 2 retain driver IDs and names, the active profile, car and circuit choices, lap IDs, splits, dates, and original ghost payloads and checksums. Their records belong to the dry manual class. Drivers start with all aids off. Neither migration nor legacy file import awards credits. Format 3 recordings expand in memory with undamaged panels and tires, a full battery and no electrical draw. Format 4 records damage, battery charge, power and active controller interventions alongside the existing 120 Hz samples.

Development schema 3 already stored weather, assists and payments. It used random event IDs as SQLite row IDs and had no race payment timestamps. Migration preserves those choices, event IDs, lap links and balances. Version 3 payments have a null `paid` timestamp and are excluded from recent history because their original order cannot be recovered. They still count toward promotions and prevent duplicate payments. Version 4 introduced a separate integer sequence and timestamp, both preserved in version 5.

Each format 5 ghost sample uses 232 bytes. It keeps the format 4 field offsets and adds one 32-bit word per wheel. Ten bits store tire temperature in thirds of a degree Celsius, twelve store brake temperature in half degrees, and ten store normalized tire deflation in steps of 1/1023. A 20-minute recording at 120 Hz still fits within the 32 MiB SQLite row limit.

Each wheel's existing contact field holds an integer stored exactly in a binary32 float. Bits 0–2 encode the surface, 3–10 encode slip and 11–20 encode normal load in 16 N steps. Format 5 uses bits 21–23 for material on the tread, rounded to the nearest seventh from clean (0) to full (7). This gives the [wheel arch sound](sound.md) a per-wheel history without increasing the payload. The loader verifies the checksum before expanding old recordings. Formats 3 and 4 still reject any contact value above 21 bits and play back with clean tires, 22 °C tire and brake temperatures and no pressure loss.

New format 5 samples use spare bits in two existing integer-valued floats for [brake audio](sound.md#braking). Both words set bit 23 when all four calipers have measurements. Wheel order is front left, front right, rear left, rear right.

| Word | Original flags | Recorded measurements |
| --- | --- | --- |
| Torque cut | Bit 0 | Bits 1–5, 6–10, 11–16 and 17–22 hold friction torque in 100 N·m steps. The rear wheels have extra range for the handbrake. |
| Assists | Bits 0–2 for traction control, stability control and ABS | Bits 3–22 hold four five-bit pressure reductions in steps of 1/31. A nonzero intervention uses at least one step. |

The loader rejects partial markers, out-of-range values and a disagreement between measured pressure reduction and the ABS flag. Untagged development recordings still play with the previous estimates. Formats 3 and 4 keep their original flag limits. Earlier development builds may reject tagged samples. The SQLite schema and sample size are unchanged. Replay can miss short pulses between samples or small torques that round to zero. None of this playback data affects driving, lap classification or rewards.

Completed events receive a nonzero ID. A unique ledger entry records each reward and serves as the source for career totals. A time-trial transaction saves laps, associated awards and any new best ghost together. The writer keeps the original driver ID even if the player switches profiles while the save is pending. A live event without a positive crossing date rolls back the batch. The normal save path ignores unscored laps without event IDs. Only the explicit legacy import can add such a lap.

Race classification saves the ledger entry and its race details in a single transaction. A second submission of the same event cannot pay twice or replace the original race details, even from a different connection or profile. Reads and replays never award points.

No payment is issued for a provisional position. If the driver crosses with a penalty, other cars can finish until the corrected deadline. Pausing holds this interval. Closing or restarting after crossing gives the simulation worker up to 120 seconds of simulated time (28,800 steps) to settle any open positions using actual crossings. An unresolved result after that limit remains unpaid. The bound applies only to shutdown. Staying in the session allows the full classification interval to run.

## Interrupted writes

The simulation worker attempts a race payment at classification. An uncontested write can appear in the first results frame. If the transaction fails, the worker freezes the classification and retries the original event after successive delays of 60, 140, 300, 600, 1,200, 2,400 and 3,000 ms. The writer asks SQLite to return immediately on lock contention. The countdown between attempts runs even while the simulation is paused. The display can show that the reward is being saved, then show the amount on commit or a failure message if automatic attempts run out.

Entering the garage while the payment is pending or failed requests another attempt on the worker. The menu transition allows up to 35 ms for it to report back. Restarting or closing the session gives the worker one final attempt with a 60 ms SQLite busy timeout. These limits concern lock contention. They do not bound filesystem or device latency.

After the transaction commits, the garage reads the balance and any open rewards page without waiting for a SQLite lock. A second writer can temporarily block this read. The garage retries the display update at most once every 150 ms, preserving the selected driver, setup, editing text and page. After 20 failed reads it stops waking an idle display. A later interaction can still refresh the receipt. Neither a read retry nor reopening the garage issues another payment.

Time-trial saves use a separate background writer. Normal session shutdown waits for a pending write and drains any subsequent laps, retaining their original event IDs. Each paid time trial and its result commit together.

The ledger lives in the local SQLite database. There is no remote account, synchronization or protection against manually editing local files. A persistent storage error, a lock that outlasts the last retry, or a forced quit before commit can lose a pending result. The on-screen reward follows a successful write.

## Verification

Use a configured build directory. These tests use temporary stores and do not read the player's records.

```sh
cmake --build build/release --target career_tests records_tests spa_tests trial_tests race_tests conditions_tests garage_tests
ctest --test-dir build/release --output-on-failure -R '^(dynamics\.(career|records|spa|trial|race|conditions)|input\.garage)$'
```

The fixtures exercise concurrent migrations, old recordings, interrupted writes, duplicate events, profile switches, all 16 assist masks, ghost isolation, race classification, retirements, shortcuts and promotions. One test holds a read lock to fail the commit after SQLite computed the balance, then retries those events concurrently for the same driver. Each receipt must report its own position in the ledger. The garage test acquires an exclusive lock after payment and checks that a later refresh updates the original driver's balance exactly once, even on the second page of awards.

The records tests also hold a writer lock through a lap crossing. Driving must continue while the save is pending. Once the lock clears, the slower session must retain its own previous lap and load the other session's best trajectory. A separate tie test uses two recordings with identical times and different tire temperatures to check which one was loaded.

For a promotion check, start a fresh driver and finish third in three clean, single-lap **Inicial** races. Each one pays 300 credits and 18 reputation points. The third receipt should show the promotion to **Club** with 900 credits and 54 reputation points in the profile. Reopening the garage or starting another race must leave all three receipts intact. A rival finishing or retiring while the player is still driving cannot issue a payment.
