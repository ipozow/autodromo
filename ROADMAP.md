# Roadmap

The [0.4 development build](README.md) is a single-player engineering build. The following milestones are proposals. Each needs a reproducible test and a comparison with the current path before adoption.

## 1. Validate the driving model

Measure acceleration, stopping distance, steady-state cornering and steering step response against reference data. Evaluate Jolt for 3D contacts and compare suspension queries, contact stability, energy drift and p99 cost with the existing model. Keep a single owner for tire forces. Evaluate geometry, tire deformation, differential behavior, tire and brake temperatures, wear, fuel, damage and standing water in separate experiments.

## 2. Stabilize the image in motion

Compare temporal reconstruction, disocclusion handling, automatic resolution, occlusion rejection and mesh shading against indexed rendering. Record GPU pass costs, memory, temporal error, thin features, ghost visibility, HUD clarity and end-to-end latency. Keep a measured fallback for unsupported hardware.

## 3. Evaluate light transport and weather

Build reference images with path tracing. Compare indirect illumination and hardware ray-traced reflections with the existing probes. Evaluate output HDR, volumetric lighting, moving sunlight, rain and wet surfaces. Test MetalFX temporal scaling, denoising and interpolation independently on devices that report each capability.

## 4. Validate by device

| Target Mac | Output pixels | Intended quality | Display goal |
| --- | --- | --- | --- |
| M1 | 1920 × 1080 | To be defined | 60 FPS |
| M1 Pro, 16-inch MacBook Pro | 3456 × 2234 | High | 60 FPS |
| M4 Pro | 2560 × 1440 | Ultra | 60 FPS |
| M4 Max | 3840 × 2160 | Ultra | 60 FPS |

These are engineering targets. Quality presets remain to be specified. Repeat foreground runs with an external controller on each machine, log dropped frames, thermals and latency, and publish the settings and raw records. [Earlier M1 Pro measurements](docs/performance.md) are specific to those builds.

The preview includes local races against five simulated drivers. Multiplayer, organized championships, economy, progression and customization remain outside its scope.
