# Roadmap

The [0.6 Mac build](README.md) includes a four-car field, weather, driver aids, local rewards and visible crash damage. The following milestones are proposals. Each needs a reproducible test and a comparison with the current path before adoption.

## 1. Validate the driving model

Compare acceleration, stopping distance, steady-state cornering, countersteer and steering step response with measured reference data. Evaluate Jolt for 3D contacts and compare suspension queries, contact stability, energy drift and p99 cost with the existing model. Keep a single owner for tire forces. Calibrate the [temperature and water models](docs/dynamics.md) against known tires. Investigate wear, fuel, cell temperature, suspension failure and energy absorption in 3D crashes.

## 2. Stabilize the image in motion

Compare temporal reconstruction, disocclusion handling, automatic resolution, occlusion rejection and mesh shading against indexed rendering. Record GPU pass costs, memory, temporal error, thin features, ghost visibility, HUD clarity and end-to-end latency. Keep a measured fallback for unsupported hardware.

## 3. Evaluate light transport and weather

Build reference images with path tracing. Compare indirect illumination and hardware ray-traced reflections with the existing probes. Evaluate output HDR, volumetric lighting, moving sunlight, transitions between weather presets and surface drainage. Test MetalFX temporal scaling, denoising and interpolation independently on devices that report each capability.

## 4. Validate by device

| Target Mac | Output pixels | Intended quality | Display goal |
| --- | --- | --- | --- |
| M1 | 1920 × 1080 | To be defined | 60 FPS |
| M1 Pro, 16-inch MacBook Pro | 3456 × 2234 | High | 60 FPS |
| M4 Pro | 2560 × 1440 | Ultra | 60 FPS |
| M4 Max | 3840 × 2160 | Ultra | 60 FPS |

These are engineering targets. Quality presets remain to be specified. Repeat foreground runs with an external controller on each machine, log dropped frames, thermals and latency, and publish the settings and raw records. [Earlier M1 Pro measurements](docs/performance.md) are specific to those builds.

Credits and reputation track local results. The current build has no shop, paid upgrades, multiplayer, organized championships or vehicle customization.
