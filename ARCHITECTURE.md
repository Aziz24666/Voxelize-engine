# Engine architecture

**Status:** design decisions remain provisional until validated against representative voxel workloads.
**Targets:** Windows 10/11 first, Linux x86-64; C++20 runtime and .NET 10 C# game development.  
**Current implementation:** Phase 1 native foundation and Phase 2 performance infrastructure are verified and released. Phase 3 uses Diligent Engine + DiligentFX as the default Windows renderer, with Vulkan retained as an alternative backend. Diligent renders the voxel scene through Direct3D 12, applies Bloom, and reports GPU timings. An early ECS/gameplay slice exists ahead of its Phase 5 milestone. There is no streamed voxel world, managed runtime, or editor yet.

## Design constraints

1. Keep low-end laptops usable: 2 CPU cores / 4 threads, 8 GiB RAM, integrated graphics or a low-end discrete GPU are the reference class.
2. Store voxel data in chunk-oriented structures. Do not represent individual voxels as ECS entities.
3. Keep frame-critical work bounded. Background work must be admitted through shared engine-owned budgets and priority policy.
4. Keep C++ and third-party types out of the public C# API. Use generation-checked handles and batched calls.
5. Keep rendering capabilities optional and capability-driven. Rasterization and low-cost fallbacks remain the baseline.
6. Measure before selecting heavyweight renderer, physics, ECS, or audio integrations.

## Provisional technology baseline

- **C++20, CMake, vcpkg:** native language and reproducible dependency configuration.
- **SDL3 3.4.22:** window, events, and input foundation behind the Platform interface.
- **Vulkan + vk-bootstrap 1.4.363:** retained alternative Phase 3 renderer. SDL supplies platform surface extensions; vk-bootstrap creates the instance/device/swapchain. The app draws voxel chunks and a conventional mesh through a lit, textured Vulkan pipeline and reads GPU timestamps when supported.
- **Diligent Engine + DiligentFX 2.5.6:** default Windows renderer, pinned to `5301bfd3bb36fe231fee31ae2a28a4e5175a7551`. It draws chunk and prop meshes through Direct3D 12, uses an HDR target and DiligentFX Bloom, composites to the SDL swapchain, and reports delayed GPU duration queries. Its voxel shader uses a metallic-roughness GGX BRDF with per-material presets and a 1024×1024 directional shadow map with 3×3 PCF. Texture-backed material parameters, IBL, and SSAO remain future work. Vulkan remains available as an alternative backend.
- **Vulkan Memory Allocator 3.5.0:** used for the test mesh vertex buffer. Its allocation policies are not yet connected to engine memory budgets.
- **glslang 16.7.0 tools:** build-time GLSL-to-SPIR-V compiler; generated shader binaries are copied beside the executable and packaged with it.
- **Taskflow 4.1.0:** task-graph execution mechanism. Engine-owned scheduling will later add priority, cancellation, memory reservations, and frame admission.
- **Flecs 4.2.0:** experimental ECS backend behind the engine-owned `EntityWorld` API. Do not expose Flecs IDs or types to gameplay callers.
- **EnTT 4.0.0:** test-only query comparison candidate. Select the long-term backend only after equivalent handle, persistence, query, and C ABI workloads are evaluated.
- **GoogleTest 1.18.0:** test-only dependency.
- **.NET 10:** planned managed gameplay runtime. Native hosting will use supported nethost/hostfxr APIs after the engine API and handle model stabilize.
- **Renderer selection:** Diligent Engine + DiligentFX is selected. Vulkan remains as an alternative backend. The renderer shortlist is closed unless implementation evidence shows Diligent cannot meet a required feature or performance target.
- **Flecs, Jolt, miniaudio, RmlUi, Dear ImGui, ozz-animation, BehaviorTree.CPP, FlatBuffers, KTX2, meshoptimizer, Zstandard, and Tracy:** candidates recorded in THIRD_PARTY.md; select each at its milestone rather than importing everything up front.

All package versions are pinned by the vcpkg baseline in vcpkg.json. SDL's Linux window features are explicitly enabled for X11 and Wayland; optional audio features are deferred.

## Module boundaries and dependency direction

```mermaid
graph TD
  App[Application composition] --> Core[Core]
  App --> Platform[Platform: SDL]
  App --> Jobs[Jobs]
  App --> Runtime[Engine runtime]
  Runtime --> Core
  Runtime --> Jobs
  Platform --> Core
  Jobs --> Core
  World[World and voxel data] --> Core
  World --> Jobs
  Renderer[Renderer interface and backend] --> Core
  Renderer --> Platform
  Renderer --> Jobs
  Gameplay[Gameplay and ECS] --> Core
  Gameplay --> World
  Gameplay --> Simulation[Physics, audio, AI, animation]
  Simulation --> Core
  Simulation --> Jobs
  Managed[C# API and .NET host] --> Gameplay
  Editor[Editor and tools] --> Runtime
  Editor --> Renderer
```

The graph describes intended dependencies, not current implementation. Voxel storage and mesh generation feed a renderer-facing interface; world storage does not depend on a renderer backend. Platform and vendor SDK types stay in adapter modules. The editor will consume runtime public APIs and will not become a dependency of shipped games.

## Native core and managed boundary

Native modules own performance-critical work and native resources. C# will be the primary gameplay authoring language. A C++ bootstrap will locate hostfxr through nethost, initialize the configured runtime, and call a narrow managed entrypoint. Exposed calls will use a versioned C ABI, blittable values, generation-checked entity/resource handles, and batch commands; ordinary scripts will not receive unmanaged pointers.

Script lifecycle, exception reporting, serialization, and development reload are later milestones. Reload must recreate script instances through a collectible AssemblyLoadContext only when all managed references can be released; otherwise the editor will request a safe restart. This is a design, not implemented behavior.

## ECS and gameplay foundation

`EntityWorld` currently uses Flecs behind a PImpl boundary. Public handles contain a 64-bit runtime world identifier, 32-bit slot index, and 32-bit generation; this prevents a handle from one world from matching an entity in another. Persistent IDs and component values are engine-owned. Handles become invalid when a slot is destroyed or that world loads a replacement snapshot. The struct has a fixed 16-byte layout suitable for later C ABI transfer, but no C ABI or C# API exists yet.

The first components are `Transform` and `Velocity`; `Update` integrates matching entities. Snapshot format version 1 is an engine-owned little-endian format containing stable IDs, component flags, and supported component values. It does not serialize Flecs internals, and it is not a generic scene/save system. Voxel data remains in chunk storage rather than ECS entities.

EnTT 4.0.0 is compiled only by the test/evaluation targets. GitHub Actions compares a matching 20,000-entity transform/velocity update query against the Flecs-backed engine API. These hosted-runner timings are informational and do not select a production backend; run the same workload on the reference low-end laptop and compare lifecycle/persistence and managed-boundary costs before deciding.

## Renderer decision and interface

The Vulkan baseline uses SDL3 for surface creation, vk-bootstrap for instance/device/swapchain setup, VMA for indexed mesh buffers, a generated material atlas and per-swapchain depth images, and glslang to compile its vertex/fragment shaders. The renderer-neutral mesh API accepts indexed geometry with normals, UVs, material IDs, and tint. The app renders a deterministic 6×6 grid of voxel chunks (36 draw meshes), culls shared faces, samples a five-tile procedural material atlas, applies a directional Lambert light, and adds a conventional colored pyramid mesh. Timestamp queries provide delayed GPU command-buffer timing when supported. A fixed Release-build capture covers the same workload on both the NVIDIA MX330 and Intel UHD; see `BENCHMARK_BASELINE.md`.

The default Windows Diligent backend uses the renderer-neutral mesh API, creates a Direct3D 12 device and swapchain, renders into an HDR scene target, runs DiligentFX Bloom, and composites to the SDL swapchain. Its voxel shader evaluates a Cook-Torrance GGX metallic-roughness BRDF with material presets and a fixed directional light-space shadow pass. The renderer uses a 1024×1024 D32 depth map and 3×3 PCF sampling, with a fixed orthographic volume fitted to the current 6×6 demo terrain. Windows CI passes the windowed smoke check. A local 20-frame diagnostic run produced 20 GPU samples (2.13 ms average, 2.20 ms p95); this is a smoke capture, not a performance benchmark. Dynamic world bounds, cascaded shadows, texture-backed material inputs, IBL, and SSAO remain future work. Vulkan remains an alternative implementation.

The low-end path will use rasterization and scalable approximations. Ray tracing is optional and must never be required to open a project or render a scene.

## Voxel world and streaming

World data is hierarchical: world → regions → streaming cells → chunks. Chunk voxel storage, generated mesh data, collision data, and ordinary game entities have separate lifetimes. The first `VoxelChunk` prototype stores 16³ byte-sized block types and builds exposed faces. `BuildMesh` accepts a chunk coordinate plus six immediate neighbor references, places vertices in world space, and culls occupied cross-chunk boundaries; a missing neighbor is treated as air. The app builds a fixed 6×6 chunk fixture through this API. There is no world owner to track chunks or rebuild adjacent meshes after edits/unloads, and there is no persistence. The storage layout, greedy meshing, and versioned persistence remain open work and will be measured before they are frozen.

A shared resource coordinator will reserve memory before work is scheduled, prioritize requests by player/editor relevance and movement, cancel obsolete work, and throttle uploads/saves. Generation, meshing, and I/O run in background jobs; the main thread consumes bounded completions. Distant regions may move to simplified representations. Meshes and conventional assets coexist with voxel terrain through the renderer interface.

## Performance management

The shared coordinator will track CPU time, queued work, memory, GPU resources when available, and per-subsystem budgets. It may reduce quality or defer work under pressure, but must not let unrelated subsystems fight over an untracked shared budget. Taskflow supplies execution mechanics only; engine policy remains project-owned.

### Phase 2 implementation

The current runtime detects logical CPU count and installed system RAM through SDL3. Automatic classification selects low for at most four logical cores or 8 GiB RAM, medium for at most eight logical cores or 16 GiB RAM, and high above both thresholds; unknown RAM selects low conservatively. `--quality low|medium|high` overrides the active profile. The automatic Taskflow worker policy leaves one logical core available and caps workers at eight.

The reservation coordinator partitions the profile memory budget into world (45%), assets (20%), simulation (10%), and renderer host-memory (25%) pools. Low, medium, and high budgets use 20%, 30%, and 35% of installed RAM, capped at 2, 6, and 12 GiB; unknown RAM uses a conservative 1 GiB budget. Move-only RAII reservations prevent overcommit within each pool and release capacity when their owner is destroyed. Subsystems must request a reservation before allocating for the coordinator to account for that memory. These are policy limits, not process-wide allocation interception. Available RAM and GPU VRAM are not detected yet.

`FrameProfiler` keeps the most recent 20,000 CPU frame intervals and reports average plus nearest-rank p50/p95/p99. The capacity retains one minute of samples through about 333 frames/s. `--diagnostics` prints this timing snapshot alongside hardware and budget state; both Vulkan and Diligent report delayed GPU duration-query measurements when supported. The fixed Vulkan desktop captures are recorded in `BENCHMARK_BASELINE.md`.

### Provisional acceptance targets

These are goals for a defined release build and reference scene, not measurements or current guarantees:

- Low profile: sustain 30 frames/s at 1280×720 on the reference laptop without ray tracing.
- Main-thread CPU work: p95 at or below 8 ms in the steady reference scene.
- Empty editor/runtime process: working set at or below 512 MiB after startup and warm-up.
- Loaded reference scene: working set at or below 1.5 GiB on the 8 GiB reference machine.
- Default job workers: leave at least one hardware thread for the foreground; cap the automatic worker count at eight until measurements justify a different policy.
- Background generation, loading, and saving must not block the foreground thread on disk or task completion.

The original two-chunk-plus-pyramid capture in `BENCHMARK_BASELINE.md` remains the historical reference. Diligent is now the selected renderer. Its short local timing run establishes that duration queries work but is not a long-run comparison against Vulkan. The next work is to integrate and validate Diligent's PBR, shadow, and SSAO features on the current voxel scene. If later results expose a material weakness, record the evidence and revise the renderer decision explicitly.

### Benchmark method

Use release builds; record OS, compiler, GPU/driver, CPU, memory, display resolution, power mode, and engine commit. On hybrid systems run separately with `--gpu integrated` and `--gpu discrete`, and verify the selected device name in the log. Warm the scene for two minutes, then collect five one-minute runs with a fixed seed, camera path, view distance, quality profile, and 1280×720 output. Report average and p50/p95/p99 frame time, main-thread and worker CPU time, GPU time, peak process memory, queued jobs, streaming stalls, and chunk load latency. Compare like-for-like builds and keep raw per-run data with the report. The initial 36-chunk Vulkan reference follows the warm-up and run count and includes CPU-loop and GPU timestamp percentiles; isolated CPU submission/worker timing and memory capture remain future instrumentation work.

## Repository layout

- src/engine/core: status, logging, assertions, time, memory.
- src/engine/jobs: job execution adapter.
- src/engine/platform: SDL window and input adapter.
- src/engine/renderer, world, gameplay, simulation, assets, tools: add when a real milestone needs them.
- src/app: executable entry point and composition.
- tests: automated native tests, separate from runtime targets.
- Root Markdown files: design, status, contributor workflow, dependency and license records.

Do not create placeholder source trees. Add a module when it has working behavior and tests or a demonstrable integration.
