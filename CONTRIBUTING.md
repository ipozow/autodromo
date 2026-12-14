# Contributing to Autódromo

Start with the [build instructions](README.md#build-and-run). The primary target is a native arm64 app on macOS 26 or later. The experimental [iPhone target](docs/iphone.md) shares the C++ libraries and Metal shaders. Please use English for documentation, issue descriptions and changes to developer-facing help. The current in-game interface is Spanish.

## A small first change

1. Reproduce a problem on `main`. Search [open issues](https://github.com/ipozow/autodromo/issues) and describe the expected and observed behavior. For sensitive findings use the [private reporting process](SECURITY.md).
2. Fork the repository, create a topic branch and keep each patch focused. For a new dependency or a renderer redesign, explain the tradeoffs and test plan in an issue first.
3. Follow the surrounding C++23, Objective-C++ or MSL style. Keep AppKit integration narrow. Simulation time must stay independent of rendering and audio callbacks must avoid blocking. Add a regression test that would fail without the change.
4. Run the relevant [checks](docs/testing.md). List commands, hardware, results and anything you could not test in the pull request. Include a matching camera pose for visual comparisons.
5. Check `git diff --check` and review every staged file. Keep build products, recordings, signing credentials, local paths, profiling traces and full telemetry runs out of Git.

## Evidence for changes

- **Dynamics** — Give initial conditions, step count, units, tolerance and the expected invariant. Compare identical inputs and distinguish model consistency from real-world accuracy.
- **Rendering** — State the device, OS, Xcode version, drawable and internal dimensions, camera, lighting, sample count and reconstruction path. Report frame-time distributions, power conditions and thermal state. Use presentation timestamps for display claims.
- **Content** — Document provenance, license, modifications, generation steps and hashes. Include only material you can redistribute. Update [asset notices](assets/NOTICE.md) and the package checks if resources change.
- **Interfaces** — Check keyboard, extended gamepad, focus loss, pause, resume, replay and saved records. Keep existing recordings compatible or explicitly explain migration behavior.

The [architecture record](docs/architecture.md) and [roadmap](ROADMAP.md) explain the design constraints. Keep third-party files separate. Identify intentional vendor changes and retain their notices. Unless explicitly stated otherwise, contributions intentionally submitted for inclusion are under the [Apache License 2.0](LICENSE), section 5. Please treat other contributors with respect and focus feedback on the work.
