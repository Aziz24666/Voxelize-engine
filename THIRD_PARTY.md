# Third-party technology evaluation

**Reviewed:** 15 December 2026
**Repository:** `Aziz24666/Voxelize-engine` (private; default branch `main`)  
**Purpose:** choose integration candidates for a low-end-first, C++/C#, Windows/Linux voxel engine. This is a dated research record. Current integration status is recorded below. Pin exact tags/commits and audit transitive licenses before shipping.

## Short recommendations

| System | Lead recommendation | Alternatives and boundary |
|---|---|---|
| Renderer | **Vulkan + vk-bootstrap** for the current presentation foundation | Compare **Diligent Engine + DiligentFX**, **Google Filament**, **OGRE-Next**, **Wicked Engine**, **O3DE Atom**, and **The Forge** at the renderer gate. The shortlist is not exhaustive. **bgfx** is a low-level graphics API abstraction, not a full PBR renderer. |
| Window/input | **SDL3** | Keep behind an engine platform interface. |
| ECS | Prototype **Flecs** | Compare **EnTT** if simplicity/runtime footprint wins. Do not represent voxels as ECS entities. |
| Physics | Prototype **Jolt** for the low-end CPU path | **PhysX** is a strong feature-rich alternative; GPU acceleration is optional and must not be required. |
| Audio | **miniaudio** for device, playback, and mixing | Add **Steam Audio** as an optional spatial/acoustic layer after profiling; keep reflections and propagation budgeted or precomputed. |
| Runtime UI / editor UI | **RmlUi** for game UI; **Dear ImGui** for developer tools | Keep player UI separate from debug/editor panels. |
| Animation | **ozz-animation** runtime and offline tools | Build engine-specific state graph, retargeting workflow, and editor integration around it. |
| AI | **BehaviorTree.CPP** for behavior tree execution | Keep utility AI and State Tree data models engine-owned. Use the current Groot2 path only after checking version compatibility and license. |
| Jobs | Prototype **Taskflow** for task dependencies | Keep streaming priority, cancellation, resource budgets, and frame deadlines in engine-owned scheduling policy. |
| Assets | **KTX2/Basis Universal**, **meshoptimizer**, and **FlatBuffers** as candidates | Use importers as offline/editor tools; retain a compact versioned custom voxel chunk payload. Evaluate Zstandard for that payload. |
| Tests/profiling/math | **GoogleTest**, **Tracy**, **GLM** | Keep test/profiler out of shipping runtime where possible; avoid forcing AVX/SIMD paths on older CPUs. |


## Current dependency adoption

The build pins and integrates SDL3 3.4.22 for window/events/input and Taskflow 4.1.0 as the job-graph execution backend. Phase 3 adds Vulkan, vk-bootstrap 1.4.363 (MIT), Vulkan Memory Allocator 3.5.0 (MIT), and glslang 16.7.0 as a build-time GLSL-to-SPIR-V compiler. SDL3's `vulkan` feature supplies platform-specific surface support. VMA allocates mapped indexed-mesh buffers, the procedural material atlas, and per-swapchain depth attachments; engine budget policy is not integrated yet. GoogleTest 1.18.0 is test-only. The exact vcpkg registry baseline is recorded in vcpkg.json. Taskflow does not define engine streaming priority, cancellation, budgets, or frame admission; those remain engine work. SDL's package enables X11 and Wayland on Linux and does not enable optional audio features yet.

The vcpkg baseline also provides Flecs 4.2.0 and EnTT 4.0.0. Both are MIT-licensed. Flecs is the experimental runtime backend, while EnTT is linked only by ECS tests and the query comparison executable. Neither library's entity IDs or persistence format are part of the engine API. Keep EnTT out of installed runtime packages. Flecs' optional add-ons include bundled third-party code; retain the upstream/vcpkg license notices for any enabled components.

The experimental Diligent renderer is now being built by Windows and Linux CI alongside its DiligentFX Bloom path. Vulkan remains the default renderer. Diligent 2.5.6 is pinned to commit `5301bfd3bb36fe231fee31ae2a28a4e5175a7551`; its Core, FX, and Tools submodules are fetched at the gitlinks from that commit. Upstream Diligent Engine and DiligentFX are Apache-2.0; audit their transitive notices before packaging. The prototype currently renders the same voxel meshes through Vulkan, runs DiligentFX Bloom on an HDR scene buffer, and composites into the SDL swapchain. It does not yet provide the PBR material workflow, SSAO, shadows, GPU timestamps, or a matched performance capture. This is an evaluation backend, not a renderer selection.


## Renderer: Vulkan foundation and framework candidates

### Vulkan + vk-bootstrap — current presentation foundation

vk-bootstrap is a small MIT-licensed helper used to create the Vulkan instance/device and swapchain. It does not supply a scene model or material system. The current adapter uses it for SDL's Vulkan surface, indexed voxel meshes, a generated material atlas, directional Lambert lighting, depth testing, and optional timestamp queries. This gives the engine a measured Vulkan reference path while keeping the higher-level renderer choice open.

### Diligent Engine — higher-level framework candidate

Diligent is a low-level graphics abstraction with a modular renderer framework. The upstream project supports Vulkan on Windows and Linux, and DiligentFX includes a glTF loader, PBR with image-based lighting, shadows, SSR, SSAO, bloom, TAA, and tone mapping. Both repositories declare Apache-2.0. It remains a candidate when the engine needs ready-made rendering components while retaining custom voxel passes and resource ownership. [Diligent Engine](https://github.com/DiligentGraphics/DiligentEngine) and [DiligentFX](https://github.com/DiligentGraphics/DiligentFX).

**Prototype result:** the first backend keeps the current chunk-mesh resource API, Vulkan device/swapchain, and SDL window; DiligentFX Bloom adds an HDR intermediate target and a fullscreen composite. Linux uses SDL's X11 path (including XWayland) because the Diligent Vulkan swapchain consumes XCB. GPU timestamps are not yet exposed, so compare CPU timing and rendering behavior first, then add Diligent timing before using GPU numbers in a decision. PBR materials, SSAO, and shadows remain subsequent feature checks.

**Costs to validate:** it has submodules and separately licensed dependencies; builds can be broad. Upstream warns that GCC 9+ has produced incorrect optimized code in some configurations and recommends Clang or reduced optimization, so Linux CI uses Clang for the Release candidate. Configure only required backends and components. Test renderer integration and frame scheduling on both GPUs. Do not enable ray tracing or mesh shaders as baseline features.

### Google Filament — quality and integration comparison

Filament is a complete real-time PBR renderer with a material compiler, IBL tools, shadows, SSAO/SSR/refraction, fog, HDR/post processing, dynamic resolution, and glTF support. Its source and static libraries support Windows and Linux, with Vulkan and OpenGL renderer backends, and the repository is Apache-2.0. It has explicit low/normal/high material quality settings, making it especially relevant to the quality-scalability requirement. [Upstream repository](https://github.com/google/filament) and [build instructions](https://github.com/google/filament/blob/main/BUILDING.md).

**Costs to validate:** upstream CMake defaults `FILAMENT_SUPPORTS_VULKAN` to OFF, so enable and verify it explicitly; the source build expects Clang 17+ with libc++ on Linux and MSVC/Python on Windows. The renderer owns an opinionated scene/material model. Prototype custom chunk meshes, voxel material batching, streaming unload, editor viewport composition, and custom render passes before adopting it. A rich feature list does not by itself prove low-end performance in this workload.

### bgfx — not the feature-rich renderer choice

bgfx offers a cross-platform rendering API with Vulkan, Direct3D, and OpenGL-family backends, and configurable multithreaded command submission. It is useful if portable low-level draw submission is the main need. It is not a ready PBR/editor renderer with the material, lighting, and post-processing systems this project wants; adopting it would still leave those systems to implement. Keep it as a fallback portability prototype, not the first rendering pick.

### Additional candidates for the renderer evaluation

- **OGRE-Next** is a focused C++ rendering engine rather than a whole game engine. Its upstream project documents Vulkan, Direct3D 11, OpenGL, and Metal backends, Windows/Linux support, PBS/HDR, clustered forward rendering, threaded scene processing, and background texture streaming. It is MIT-licensed. It is a strong candidate for a renderer-first integration; validate its dependency/build footprint and material/shader workflow against the project's chunk renderer. [Upstream repository](https://github.com/OGRECave/ogre-next).
- **Wicked Engine** is a broader open-source C++ engine/framework, MIT-licensed, with Windows/Linux targets, Vulkan, PBR, texture streaming, shadows, and a built-in editor/scene/runtime. That feature coverage makes it relevant, while the larger engine boundary may overlap with this project's platform, scene, ECS, UI, physics, and editor plans. Test embedding the renderer independently and confirm each target platform/backend combination. [Upstream repository](https://github.com/turanszkij/WickedEngine).
- **O3DE Atom** is a modular PBR renderer and RHI within the larger Apache-2.0 Open 3D Engine. Its official docs list DX12 for Windows and Vulkan for Windows/Linux, with Forward+ and deferred paths. It is a stretch candidate because its Gem/RHI/asset/build ecosystem could be costly to extract and integrate into this smaller custom engine. [Atom renderer features](https://docs.o3de.org/docs/welcome-guide/features-intro/) and [RHI backend support](https://www.docs.o3de.org/docs/atom-guide/dev-guide/rhi/).
- **The Forge** is an Apache-2.0 cross-platform graphics framework with rendering, GPU configuration, memory, input, and effect building blocks. Its current PC target emphasizes DX12 on Windows and Vulkan on Steam Deck; Linux and Windows backend parity must be verified for the exact release before treating it as a like-for-like candidate. It is lower-level than Filament and still expects significant application-side scene/material integration. [Upstream repository](https://github.com/ConfettiFX/The-Forge).

### First prototype set

Start with **Diligent Engine + DiligentFX**, **Filament**, and **OGRE-Next**. They offer three distinct trade-offs: an API abstraction with optional high-level effects, a ready PBR renderer and material toolchain, and a renderer-focused scene engine with clustered/PBS paths. Test each on the same voxel workload and compare the actual CMake integration, shader/material conversion, chunk mesh/resource lifecycle, Linux compiler constraints, CPU/GPU timings, and packaged runtime footprint. Keep Wicked Engine, O3DE Atom, The Forge, bgfx, and any stronger candidates as alternatives rather than dropping them from consideration.

| Candidate | Likely advantage for this engine | Main question for the prototype |
|---|---|---|
| Diligent Engine + DiligentFX | Keep custom chunk rendering and pass scheduling while adding optional glTF/PBR and effects | Can the same SDL window, Vulkan surface path, and two local GPUs work cleanly on both OSes, and how much of DiligentFX is reusable outside its samples? The first prototype now covers the Vulkan/SDL path and Bloom; PBR, SSAO, shadowing, and performance remain to evaluate. |
| Filament | Strong built-in PBR/material pipeline, material compiler, glTF support, and desktop SDL-based samples | Can voxel material batching and custom passes fit its scene model, and can its Clang/libc++ Linux build and package size fit the project? |
| OGRE-Next | Built-in scene/render resource systems, PBS/HDR, clustered forward rendering, and background texture loading | Can its larger dependency set and window/resource ownership be integrated without adopting a second engine-shaped layer? |

These are integration hypotheses, not a ranking or renderer selection. Filament's native samples create the renderer swapchain from a native window; OGRE documents an external-window path. Diligent's Linux Vulkan window setup needs a specific SDL/X11/XCB compatibility check. The prototype results will determine whether these are real costs for this app. [Filament native setup](https://github.com/google/filament/blob/main/README.md), [OGRE external window handle](https://github.com/OGRECave/ogre-next/blob/master/OgreMain/include/OgreRenderSystem.h), [Diligent Linux native window discussion](https://github.com/DiligentGraphics/DiligentEngine/discussions/290).

### Candidate evaluation and decision gate

The deterministic 36-chunk Vulkan reference and five-run captures on both local GPUs are recorded in `BENCHMARK_BASELINE.md`; the initial renderer comparison point has arrived. Build the same workload through viable candidates. The candidate fixture should sample imported material textures, exercise physically based materials, directional lighting and shadows, include voxel chunks and an ordinary mesh, resize, unload/reload chunk GPU resources, and run on both local GPUs. Record clean build time, binary/package size, startup and peak memory, average/p95 CPU frame time, GPU timestamp time at 720p, draw/instance limits, shader/material workflow, backend/platform constraints, and ease of adding a custom pass. Include current project dependencies/asset workflows as integration costs; compare multiple suitable renderers and expand the candidate list when research finds a stronger fit. Keep the public engine renderer interface narrow so replacing a backend remains possible.

## Audio

**Steam Audio** has materially more built-in spatial features than a basic mixer: HRTF binaural rendering, Ambisonics, custom HRTFs, direct occlusion/transmission, reflections, path propagation, and scene-driven reverb. Upstream documents built-in, Embree, Radeon Rays, or caller-provided ray-tracing implementations. Its guide warns that reflections can have significant CPU cost; a documented example uses up to 4096 rays and two simulation threads. GPU acceleration must not contend with the renderer on low-end machines. The code repository is Apache-2.0, but the SDK downloads are governed by a license agreement; inspect the exact binaries, data, notices, and redistribution terms before packaging.

Use **miniaudio** as the simpler cross-platform device/playback/mixing baseline (public domain or MIT-0 choice; no external runtime dependencies). Integrate Steam Audio behind an optional spatialization interface. Low profile should use HRTF/direct positioning and inexpensive occlusion; reflections, path propagation, and expensive simulations should be disabled, throttled, or baked unless profiling supports them. Do not make Steam Audio responsible for device output or the engine's sound-event API.

## ECS, physics, and jobs

### Flecs vs EnTT

**Flecs** is the stronger feature-rich prototype: C99 core with C++17 API, relationships, query/observer facilities, reflection/add-ons, and a C boundary that can help interop. MIT. **EnTT** is a smaller, header-only, sparse-set C++ ECS with MIT licensing and C++20 alignment; it may be simpler for a lean engine. Neither solves managed lifecycle, durable serialization, scene undo, or editor object handles automatically.

Prototype both only against one workload: actor creation/destruction, query iteration, relationship traversal, snapshot/save, C# handle access, and compile time. Select one and hide its identifiers behind generation-checked engine handles. Voxel data remains specialized chunk storage.

The current pinned baseline resolves Flecs 4.2.0 and EnTT 4.0.0. EnTT 4.0 requires C++20 and raises its CMake build requirement to 3.28. The current prototype uses Flecs behind `EntityWorld::Impl`; EnTT is test-only. GitHub Actions compares a 20,000-entity Transform/Velocity update query, but those hosted-runner numbers are informational. Do not treat them as a hardware selection result; repeat the comparison on the reference low-end laptop and include lifecycle, persistence, memory, compile, and C ABI costs before finalizing the backend.

### Jolt vs PhysX

**Jolt** is the preferred first CPU physics prototype: MIT, cross-platform, and a focused simulation library. Test character movement, contacts against frequently rebuilt chunk colliders, broadphase cost, and save/restore behavior.

**PhysX 5** is now documented upstream under Apache-2.0 and exposes a broad, scalable multi-platform CPU/GPU physics SDK. It may be preferable if its advanced deformables or ecosystem fit later cloth/fluid needs. Its GPU path depends on platform/device support and must remain optional. Compare CPU-only mode on the MX330-class laptop; do not select GPU simulation just because it exists.

### Taskflow plus engine scheduling

Taskflow is a header-only, MIT-licensed C++ task-graph system with work stealing, dependency graphs, parallel algorithms, and a built-in profiler. It supports Windows/Linux and C++20. Prototype it for bounded generation/import/meshing dependency graphs. The engine still needs its own shared priority policy, cancellation, memory reservations, starvation control, and frame-time admission; do not submit unlimited streaming work directly to a general task graph.

## UI, animation, and AI

- **RmlUi** is an HTML/CSS-like cross-platform runtime UI with dynamic layout, styling, controls, event handling, and a renderer interface. MIT. It is a better player-UI candidate than embedding a browser, but validate the exact accessibility, shaping/localization, input, and editor authoring needs. Bundled debugger fonts/assets have separate licenses.
- **Dear ImGui** is MIT and intentionally designed for programmer tools and diagnostics. Upstream explicitly distinguishes this from average end-user UI and notes missing full internationalization/accessibility. Use it for editor/debug UI, not as the only runtime UI.
- **ozz-animation** is MIT, renderer/game-engine agnostic, data-oriented, focused on performance/memory, and supplies runtime sampling/blending plus offline conversion tools. Runtime requires only the C++17 standard libraries; sample/tool dependencies are separate. Adopt the runtime after skeletal asset pipeline design; do not assume it supplies a complete visual animation editor.
- **BehaviorTree.CPP** is MIT and provides asynchronous/reactive tree execution, dataflow, runtime XML-defined trees, plugins, logging/profiling. Good execution runtime for authored behavior trees. Groot v1 is maintenance-mode and does not target BT.CPP 4.x; use the Groot2 integration only after matching its current protocol/API. Build the engine's visual State Tree/utility AI separately instead of pretending one behavior-tree editor covers every AI model.

## Asset formats, serialization, tests, and math

- **FlatBuffers** (Apache-2.0) is a good candidate for versioned asset/data schemas shared by C++ and C#. It provides access directly from the serialized buffer and supports schema evolution. Use it for structured assets, not necessarily every hot mutable world-chunk edit.
- **KTX2/Basis Universal** can store portable GPU-compressed texture payloads and transcode to device formats. KTX-Software project metadata is Apache-2.0 but includes separately licensed components/assets. Audit the exact codec and tool set selected for shipping.
- **meshoptimizer** (MIT) provides mesh/index/vertex optimization, simplification, meshlet-related utilities, and buffer compression; use it for imported/static mesh assets and LOD generation. It does not replace voxel chunk meshing.
- **Zstandard** offers BSD or GPLv2 licensing; preserve the BSD option if selected. Benchmark compression ratio, decode time, and peak memory on actual save/chunk data.
- **GoogleTest** (BSD-3-Clause) is a test-only native framework candidate. Keep test targets separate from runtime packaging.
- **Tracy** (BSD-3-Clause) is the opt-in profiling candidate for CPU/GPU/memory instrumentation. Verify profiler overhead and configure production builds without collection.
- **GLM** is a header-only C++17 math library under MIT or Happy Bunny License. Use consistent coordinate conventions and avoid project-wide SIMD flags that make binaries require unsupported CPU instructions.

## Build and license policy

- Keep CMake + Ninja and a committed vcpkg manifest/baseline for project libraries. Use a controlled submodule or pinned package revision for large renderer integrations when the registry revision is unsuitable.
- Pin dependencies; do not pull floating default branches into reproducible builds.
- For every integration, check build-system requirements, Windows and Linux support, transitive dependencies, exact license and binary/data redistribution terms, update cadence, and optional feature switches.
- Runtime libraries must not force Vulkan ray tracing, mesh shaders, CUDA, dedicated VRAM, or high CPU core counts.
- Prefer engine-owned renderer, audio, physics, ECS, and asset interfaces. Record measured resource cost before calling an integration optimized.

## Primary upstream sources

- [Diligent Engine repository and feature/platform matrix](https://github.com/DiligentGraphics/DiligentEngine)
- [Filament repository/features/platforms](https://github.com/google/filament), [material quality controls](https://github.com/google/filament/blob/main/docs/Materials.md.html), [libraries and tools](https://github.com/google/filament/blob/main/filament/README.md)
- [bgfx README](https://github.com/bkaradzic/bgfx/blob/master/README.md), [backends and threading configuration](https://github.com/bkaradzic/bgfx/blob/master/docs/internals.rst)
- [Steam Audio feature docs](https://github.com/ValveSoftware/steam-audio/blob/master/core/doc/index.rst), [performance/integration guidance](https://github.com/ValveSoftware/steam-audio/blob/master/core/doc/guide.rst), [license](https://github.com/ValveSoftware/steam-audio/blob/master/LICENSE.md)
- [miniaudio](https://github.com/mackron/miniaudio)
- [Flecs](https://github.com/SanderMertens/flecs), [EnTT](https://github.com/skypjack/entt)
- [Jolt Physics](https://github.com/jrouwe/JoltPhysics), [PhysX](https://github.com/NVIDIA-Omniverse/PhysX)
- [RmlUi](https://github.com/mikke89/RmlUi), [Dear ImGui](https://github.com/ocornut/imgui)
- [ozz-animation](https://github.com/guillaumeblanc/ozz-animation)
- [BehaviorTree.CPP](https://github.com/BehaviorTree/BehaviorTree.CPP), [Groot status](https://github.com/BehaviorTree/Groot)
- [Taskflow](https://github.com/taskflow/taskflow)
- [FlatBuffers](https://github.com/google/flatbuffers), [KTX-Software](https://github.com/KhronosGroup/KTX-Software), [meshoptimizer](https://github.com/zeux/meshoptimizer), [Zstandard](https://github.com/facebook/zstd)
- [GoogleTest](https://github.com/google/googletest), [Tracy](https://github.com/wolfpld/tracy), [GLM](https://github.com/g-truc/glm)
