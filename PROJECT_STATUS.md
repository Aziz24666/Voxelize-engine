# Project status

**Released version:** 0.2.0

**Current milestone:** Phase 3 — Diligent renderer foundation (Windows only)

**Last updated:** 2026-12-17

## Implemented

- SDL3 application lifecycle with window mode and headless event mode.
- Quit and Escape input foundations.
- Core status/error values, logging, assertions, monotonic frame timing, and a PMR tracking resource.
- Taskflow executor wrapper with a conservative automatic worker count.
- GoogleTest coverage for status, memory accounting, frame timing, and task execution.
- CMake/vcpkg configuration and Windows x64 GitHub Actions build, test, and smoke workflow. Main-branch runs retain the app and shader artifacts for three days; releases are manual and have not been requested for this work.
- Phase 0 architecture, roadmap, dependency adoption, license, and release documentation.
- SDL-based logical CPU and installed RAM detection, automatic low/medium/high profile selection, and a `--quality` override.
- Shared per-pool memory reservation limits with move-only RAII reservations and synchronized snapshots.
- Shared automatic worker-count policy, capped at eight workers while leaving one logical core available.
- Rolling 20,000-frame timing samples with average/p50/p95/p99 diagnostics through `--diagnostics`; capacity covers a one-minute run up to about 333 FPS.
- Initial Flecs-backed entity world with fixed-layout engine-owned generation handles, persistent IDs, transform/velocity updates, and a versioned little-endian snapshot format.
- EnTT 4.0.0 test-only prototype and a CI query comparison workload; backend performance comparison remains provisional until measured on reference low-end hardware.
- Vulkan renderer using SDL3 and vk-bootstrap 1.4.363: selects a present-capable device, supports `--gpu integrated|discrete` device-type selection, creates a swapchain, supports generation-checked indexed mesh resources and explicit visible-mesh lists, and depth-tests each draw. Meshes carry normals, UVs, material IDs, and vertex tint; a descriptor-bound procedural voxel atlas is sampled with nearest filtering and lit by a directional Lambert shader. Vulkan timestamp queries report render-command GPU frame time when the selected graphics queue supports them. VMA 3.5.0 allocates mapped mesh buffers, the material atlas, and per-swapchain depth images; glslang 16.7.0 compiles GLSL shaders to SPIR-V during the build. Resize rebuilds the swapchain pipeline and depth targets.
- Initial CPU voxel chunk: fixed 16³ byte-sized block storage, deterministic demo terrain, exposed-face meshing, and renderer-neutral indexed geometry output.
- CPU voxel chunk coordinates place mesh vertices in world space; meshing accepts six adjacent chunks and omits shared boundary faces. The development workload builds a deterministic 6×6 grid (36 chunks) and reports its triangle count in diagnostics.
- The mixed render scene includes a colored indexed pyramid mesh beside the voxel chunks. Its geometry is validated in headless mode and uploaded through the renderer mesh API in windowed mode.
- Keyboard camera navigation: WASD movement, Q/E vertical movement, arrow-key look, and R to reset the view. Vertical look is clamped to keep the camera from pointing straight up or down. Camera position and orientation are supplied explicitly to the renderer.
- Diligent Engine 2.5.6 pinned to commit `5301bfd3bb36fe231fee31ae2a28a4e5175a7551` is the default Windows renderer. It renders voxel and prop meshes through Direct3D 12, runs DiligentFX Bloom from an HDR target, and collects GPU duration queries. Its voxel pixel shader evaluates a GGX metallic-roughness BRDF with per-material presets and receives direct light shadowing from a 1024×1024 depth map with 3×3 PCF. A 20-frame local shadow run returned 20 GPU samples at 2.13 ms average (p50 2.08 ms, p95 2.20 ms, p99 2.26 ms). Vulkan remains available through the CMake backend option. The shadow frustum currently covers the fixed demo scene; texture-backed PBR parameters, IBL, SSAO, and dynamic/cascaded shadow bounds remain future work.

## Verification and release

- Repository inspection: complete; the starting repository contained only THIRD_PARTY.md.
- Local native build: unavailable because the current development environment has no C++ compiler/SDK. Windows GitHub Actions run [#50063273861](https://github.com/Aziz24666/Voxelize-engine/actions/runs/50063273861) at commit `a068973` passed the Release build, native tests, ECS comparison, headless smoke check, and Diligent Direct3D 12 plus Bloom windowed smoke check. Hosted smoke checks establish that the renderer initializes and renders frames; visual inspection on the local GPUs remains pending.
- Windows GitHub Actions run [#50086380093](https://github.com/Aziz24666/Voxelize-engine/actions/runs/50086380093) at commit `e47a6fc` passed the Release build, native tests, ECS comparison, headless smoke, and Diligent Direct3D 12/Bloom windowed smoke. The downloaded build also ran locally for 20 frames with 20 GPU timing samples and exit code 0.
- Windows GitHub Actions run [#50092953173](https://github.com/Aziz24666/Voxelize-engine/actions/runs/50092953173) at commit `ac1f6a3` passed the Release build, native tests, ECS comparison, headless smoke, and Diligent Direct3D 12/Bloom windowed smoke. The downloaded build also ran locally for 20 frames with the shadow pass and reported 20 GPU timing samples at 2.13 ms average.
- No new release was published, as requested.
- GitHub Actions run #10, tag v0.1.0 at commit 62fb305dffa9087337603c4595aed02f042b0d79: Windows x64 and Ubuntu 22.04 x64 Release builds passed.
- The native GoogleTest executable passed on both platforms (four test cases in the Phase 1 CTest target).
- The Phase 1 headless application smoke check and package staging passed on both platforms.
- GitHub Release v0.1.0 is published with both platform archives: https://github.com/Aziz24666/Voxelize-engine/releases/tag/v0.1.0.
- Performance reference: the deterministic 36-chunk scene records 99,360 voxel triangles and has five one-minute Vulkan GPU timing captures for each local GPU in [BENCHMARK_BASELINE.md](BENCHMARK_BASELINE.md). The selected Diligent backend has a successful 20-frame GPU timing smoke capture; it is too short for a renderer performance comparison.
- GitHub Actions run #13 at commit 9ae3ba094ab95eb7ac9eb988e47b25e3335cc22c: Phase 2 Windows x64 and Ubuntu 22.04 x64 Release builds, native tests, and headless smoke checks passed.
- GitHub Actions run #43 at commit 28e214f6b7800c96e0512981e54329472e41cc50: Windows x64 and Ubuntu 22.04 Release builds, native tests, ECS comparisons, and headless smoke checks passed. The release job was skipped.
- GitHub Actions tag run #15 passed Windows x64 and Ubuntu 22.04 x64 builds, native tests, headless smoke checks, and package staging.
- GitHub Release v0.2.0 is published with both platform archives: https://github.com/Aziz24666/Voxelize-engine/releases/tag/v0.2.0.
- GitHub Actions run [#20](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49503106864) at commit `cab72cb47069e3d3c49efb9b25c20d8462d80907`: Windows x64 and Ubuntu 22.04 x64 builds, native tests, ECS comparison, and headless smoke checks passed. The release job was skipped; no release was published.
- The 20,000-entity Flecs/EnTT comparison measured median times per 30-frame sample of 1.369/3.172 ms on the Windows runner and 0.267/1.647 ms on the Linux runner. These are CI observations, not low-end hardware results or a final backend decision.
- GitHub Actions run [#23](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49512346280) at commit `a5c972819176f15f5a202eb154ccc3eeed088619`: Windows x64 and Ubuntu 22.04 x64 builds, native tests, ECS comparisons, and headless smoke checks passed. The publish job was skipped because no version tag was pushed.
- GitHub Actions run [#26](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49518697498) at commit `965a326eed01b10004d263e5492b67d30cc06f13`: Windows x64 and Ubuntu 22.04 x64 builds, shader compilation, native tests, ECS comparisons, and headless smoke checks passed. The publish job was skipped because no version tag was pushed.
- GitHub Actions run [#28](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49524019131) at commit `83e466c7f53974df2a388d0f6a0a30cce4092f07`: Windows x64 and Ubuntu 22.04 x64 builds, shader compilation, native tests, ECS comparisons, and headless smoke checks passed for the indexed mesh and depth-buffer slice. The publish job was skipped; no release was published.
- Hosted runners do not provide a visible Vulkan window, so visible rendering still needs desktop GPU verification.
- GitHub Actions run [#31](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49530099274) at commit `3e2c25d922ce178d4a891fc82b91e0fdda5e31fe`: Windows x64 and Ubuntu 22.04 x64 builds, shader compilation, native tests, ECS comparisons, and headless smoke checks passed for the mesh resource API and CPU voxel chunk. The publish job was skipped; no release was published.
- GitHub Actions run [#33](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49548558301) at commit `3c07fa6edd8242ef95ecf18cb86ec8abd9e8c936`: Windows x64 and Ubuntu 22.04 x64 builds, shader compilation, native tests (including all six chunk-neighbor directions and world-coordinate placement), ECS comparisons, and headless smoke checks passed. The publish job was skipped; no release was published.
- GitHub Actions run [#35](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49552302554) at commit `92a6c2f5ccb7cab2f644043d7a1be4ac7b3b80fd`: Windows x64 and Ubuntu 22.04 x64 builds, native tests, ECS comparisons, and headless smoke checks passed with the conventional indexed pyramid mesh. The publish job was skipped; no release was published.
- GitHub Actions run [#37](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49555185355) at commit `fed23ee63622b12391a6cf575e11177f3cb0efbb`: Windows x64 and Ubuntu 22.04 x64 builds, native tests, ECS comparisons, and headless smoke checks passed with keyboard camera navigation. The publish job was skipped; no release was published.
- GitHub Actions run [#40](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49562526950) at commit `578e5bbc04afb52fc997b33bb4546b24b6153137`: Windows x64 and Ubuntu 22.04 x64 builds, native tests, ECS comparisons, and headless smoke checks passed with a 20,000-frame profiler window. The publish job was skipped; no release was published.
- Initial desktop Vulkan baseline captured on the reference Windows laptop: the current fixed scene selected the NVIDIA MX330, averaged 17.04 ms across five one-minute runs, and used about 150 MiB working set. Per-run timing tails varied substantially; method and diagnostics are recorded in [BENCHMARK_BASELINE.md](BENCHMARK_BASELINE.md). This is a small-scene development baseline, not a renderer comparison or acceptance result.

## Known limitations

- The demo uses a deterministic 6×6 grid of 36 adjacent chunks, a small procedural five-tile atlas, a Cook-Torrance GGX metallic-roughness shader with material presets, a fixed-frustum directional shadow map, and a generated conventional pyramid. The scene background is a solid sky color, not a skybox. Diligent does not yet support texture-backed PBR inputs, IBL, SSAO, dynamic shadow bounds, or cascaded shadows. Camera movement is keyboard-only, with no mouse look or collision. There is no world/chunk owner to maintain neighbor references or rebuild meshes after edits/unloads. Greedy meshing, world persistence/streaming, interactive chunk editing, additional ordinary assets, optimized GPU uploads, and GPU budget reporting are not implemented. Diligent GPU timing covers render and post-process GPU duration, not CPU frame scheduling or presentation. VMA is not yet connected to the engine's resource-budget policy.
- No .NET host or C# gameplay API yet.
- No dynamic world/chunk manager, general world/voxel persistence, physics, audio, or editor. ECS scene hierarchies, prefabs, entity references, and C# access are also not implemented.
- SDL input handles quit, Escape, and camera movement/look keys; mouse input and general action mapping are not implemented.
- Memory tracking applies only to allocations routed through the supplied PMR resource.
- Taskflow is an execution backend; engine resource priorities and cancellation are not implemented.
- Memory reservations are opt-in policy accounting; allocations are not intercepted, and no current subsystem reserves memory yet.
- Hardware detection covers logical CPUs and installed RAM only; available RAM, GPU capability reporting, and GPU memory tracking remain future work.
- The ECS currently supports only transform and velocity components; there is no scene hierarchy, C ABI, C# API, or chunk integration.
