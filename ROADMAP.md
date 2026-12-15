# Development roadmap

Status follows working, verified behavior. A planned subsystem is not complete because files or interfaces exist.

## Current progress

- **Phase 0 — Research and architectural planning:** initial design and dependency decisions recorded in ARCHITECTURE.md and THIRD_PARTY.md; benchmark targets and method defined.
- **Phase 1 — Core foundation:** implemented and verified on Windows x64 and Ubuntu 22.04 x64. SDL3 window/headless event loop, logging, assertions, timing, PMR tracking, Taskflow jobs, status handling, CMake, tests, and smoke checks pass. Version 0.1.0 is published with Windows and Linux archives.
- **Phase 2 — Performance infrastructure:** implemented, verified on Windows/Linux, and released as v0.2.0. Includes CPU/RAM profile selection, bounded per-pool memory reservations, a shared worker-count policy, and rolling frame timing diagnostics. Hardware GPU/available-RAM detection and subsystem adoption remain future work.
- **Phase 3 — Rendering foundation:** in development. SDL3 and vk-bootstrap 1.4.363 create the Vulkan device and swapchain. The generation-checked indexed mesh API, explicit visible-mesh lists, per-swapchain depth targets, and first app-rendered voxel chunk passed Actions run #31. The two-chunk scene with world placement and cross-chunk face culling passed Windows/Linux CI in run #33; mixed voxel and conventional indexed mesh geometry passed in run #35; keyboard camera navigation passed in run #37. The latest development slice adds face normals, UV/material IDs, a procedural atlas, directional Lambert lighting, and optional GPU timestamp queries. The scene fixture now builds a deterministic 6×6 grid of 36 chunks and reports its triangle count; CI and desktop verification are pending. The comparison gate still requires measurements on both local GPUs, and renderer candidates remain open beyond Filament and Diligent. Interactive chunk updates and ordinary asset loading remain.
- **Phase 4 — Initial editor:** not started. Editor app, docking, scene viewport, hierarchy, inspector, console, asset browser, and play controls.
- **Phase 5 — ECS and scene system:** an early ECS prototype exists ahead of its planned milestone. Flecs currently backs engine-owned handles, transform/velocity updates, persistent IDs, and a versioned snapshot; EnTT remains test-only. The full scene system still needs hierarchy, prefabs, entity references, component editing, and serialization design.
- **Phase 6 — Voxel world foundation:** an initial chunk prototype exists ahead of schedule. It stores a fixed 16³ array of byte-sized block types, emits exposed faces, and has deterministic mesh-count tests. Chunk-coordinate placement and six-direction neighbor boundary culling passed Windows/Linux CI in run #33. Greedy meshing, chunk edits in the app, world ownership, persistence, and streaming remain.
- **Phase 7 — World streaming:** not started. Hierarchical cells, prioritized asynchronous work, memory reservations, cancellation, and unload/reload.
- **Phase 8 — .NET 10 scripting:** not started. hostfxr integration, C ABI, generation-checked handles, lifecycle, diagnostics, and managed API.
- **Phase 9 — Asset and data framework:** not started. Asset registry, import, versioned metadata, validation, and storage workflows.
- **Phase 10 — Advanced rendering:** not started. Render graph, physically based materials, shadows, scalable GI, atmosphere, and optional hardware features.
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
