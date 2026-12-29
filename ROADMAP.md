# Roadmap

The [0.7 Mac build](README.md) has a local championship ladder, an economy, a driving school, car setup, live duels and a self-hosted league. The following items are work to validate or extend that build. Each needs a reproducible test, a comparison with the shipping path and a clear fallback.

## 1. Keep a 60 Hz frame budget

Measure each stage from input sampling to presentation on a display. Count frames that miss 16.67 ms and consecutive late frames, including the first moments after a camera cut, the finish and a return from the garage. Use the [six driving scenes](docs/performance.md) with a controller. Publish settings, raw records, thermal state and the exact build. Keep instrumented shader checks separate from timing runs.

| Target Mac | Output pixels | Display goal |
| --- | --- | --- |
| M1 | 1920 × 1080 | 60 FPS |
| M1 Pro, 16-inch MacBook Pro | 3456 × 2234 | 60 FPS |
| M4 | 1920 × 1080 | 60 FPS |
| M4 Pro | 2560 × 1440 | 60 FPS |
| M4 Max | 3840 × 2160 | 60 FPS |

These are targets. Earlier measurements apply to the specific builds, modes and devices indicated in the [records](docs/performance.md). Require per-device foreground testing before claiming a sustained minimum.

## 2. Extend the driving reference

Repeat the [steering comparison](docs/telemetry-reference.md) with a matching wheelbase, mass, tyre and centre of gravity. Keep manoeuvres out of the tuning set to measure prediction error. Add measured combined slip, fuel use, brake fade, tyre pressure and long-run wear. Check angular momentum, body deformation and energy loss in oblique collisions and multi-car pile-ups. Test the wheel calibration and force sign on named wheel, pedal and shifter models.

## 3. Improve motion, light and weather

Capture identical drives in different lighting with wet glass, spray, spectators and thin fences. Compare temporal reconstruction, disocclusion handling and native sampling on changing internal sizes. Check luminance stability, ghost visibility and the readability of braking markers at speed. Compare probes and near shadows against offline lighting references. Measure mist, standing water and drainage against repeat passes over a wet road. Keep the frame budget visible in every comparison.

## 4. Grow the race programme

Measure progression with first-time players in addition to the [simulated season](docs/testing.md). Review licence thresholds, earnings, pit advice and difficulty by car and circuit. Test new events against the original save migrations. Build additional cars and venues to the same cockpit, collision, reference lap, scenery, replay and performance standards.

## 5. Qualify online play for a wider audience

Run the [league](docs/league.md) across independent networks. Test latency, reconnection, data retention and operator recovery under load. Verify race adjudication, ghost compatibility and sportsmanship with human drivers. Larger grids, a managed public competition service, moderation and cross-region operation need separate testing and operational ownership.
