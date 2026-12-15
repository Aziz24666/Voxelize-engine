# Development roadmap

Status follows working, verified behavior. A planned subsystem is not complete because files or interfaces exist.

## Current progress

- **Phase 0 — Research and architectural planning:** initial design and dependency decisions recorded in ARCHITECTURE.md and THIRD_PARTY.md; benchmark targets and method defined. Renderer selection remains gated on a representative comparison.
- **Phase 1 — Core foundation:** implemented and verified on Windows x64 and Ubuntu 22.04 x64. SDL3 window/headless event loop, logging, assertions, timing, PMR tracking, Taskflow jobs, status handling, CMake, tests, and smoke checks pass. Version 0.1.0 is published with Windows and Linux archives.
- **Phase 2 — Performance infrastructure:** implemented, verified on Windows/Linux, and released as v0.2.0. Includes CPU/RAM profile selection, bounded per-pool memory reservations, a shared worker-count policy, and rolling frame timing diagnostics. Hardware GPU/available-RAM detection and subsystem adoption remain future work.
- **Phase 3 — ECS and gameplay foundation:** prototype verified on Windows and Linux; phase remains in development. A Flecs-backed entity world now uses engine-owned handles scoped by runtime world ID and generation, stable persistent IDs, transform/velocity updates, and a versioned custom snapshot. EnTT is included in a test-only query comparison; selection remains provisional pending reference-machine measurements, relationship/persistence parity, and C ABI design.
- **Phase 4 — Renderer integration prototype:** not started. Compare Diligent Engine + DiligentFX with Filament using the same chunk/mesh scene.
- **Phase 5 — Materials and asset pipeline:** not started. Import, validation, versioned assets, and low-end texture paths.
- **Phase 6 — Voxel world foundation:** not started. Chunk storage, edits, meshing, deterministic tests, and persistence.
- **Phase 7 — World streaming:** not started. Hierarchical cells, prioritized asynchronous work, memory reservations, cancellation, and unload/reload.
- **Phase 8 — .NET 10 scripting:** not started. hostfxr integration, C ABI, generation-checked handles, lifecycle, diagnostics, and managed API.
- **Phase 9 — Editor foundation:** not started. Project, scene, viewport, inspector, asset browser, and undoable operations.
- **Phase 10 — Advanced rendering:** not started. Render graph, lighting, shadows, scalable GI, atmosphere, and optional hardware features.
- **Phase 11 — Physics:** not started. Prototype Jolt first; keep CPU-only and voxel collider rebuilding in scope.
- **Phase 12 — Material and shader tools:** not started. Compile and validate real assets through the chosen renderer.
- **Phase 13 — Animation:** not started. Prototype ozz-animation runtime and establish import/LOD workflows.
- **Phase 14 — AI:** not started. BehaviorTree.CPP execution with engine-owned data, navigation, and visual authoring.
- **Phase 15 — Audio:** not started. miniaudio baseline; profile optional Steam Audio before use.
- **Phase 16 — VFX:** not started. Begin with bounded CPU effects; add GPU effects only with fallbacks.
- **Phase 17 — UI and input:** not started. Separate game UI from tool UI; evaluate RmlUi and Dear ImGui in their intended roles.
- **Phase 18 — World generation and environment:** not started. Deterministic terrain, climate, erosion, caves, vegetation, and weather.
- **Phase 19 — Dialogue and additional tools:** not started. Integrate external code editors and add useful authoring workflows.
- **Phase 20 — Production optimization and stability:** not started. Profile, regression-test, package, audit docs/licenses, and report measured budgets.

## Release rule

Every version tag named v* runs the Windows x64 and Linux x64 build, test, headless smoke, and package pipeline. The release job publishes both platform archives only after both matrix builds succeed. Use RELEASING.md.
