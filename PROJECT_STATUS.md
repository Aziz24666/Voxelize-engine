# Project status

**Version under development:** 0.1.0  
**Current milestone:** Phase 1 — Core foundation  
**Last updated:** 2026-12-14

## Implemented in this change

- SDL3 application lifecycle with window mode and headless event mode.
- Quit and Escape input foundations.
- Core status/error values, logging, assertions, monotonic frame timing, and a PMR tracking resource.
- Taskflow executor wrapper with a conservative automatic worker count.
- GoogleTest coverage for status, memory accounting, and task execution.
- CMake/vcpkg configuration and Windows/Linux GitHub Actions build, test, smoke, package, and tag-release workflow.
- Phase 0 architecture, roadmap, dependency adoption, license, and release documentation.

## Verification state

- Repository inspection: complete; the starting repository contained only THIRD_PARTY.md.
- Local native build: unavailable in the current environment because no C++ compiler/SDK is installed.
- GitHub Actions: pending commit and runner execution.
- Release packages and a version release: not yet verified or published.
- Performance: not measured; the renderer and voxel workload do not exist yet.

Update this section from actual Actions results before calling Phase 1 complete.

## Known limitations

- No renderer, Vulkan device selection, GPU resource management, or graphical scene.
- No .NET host or C# gameplay API yet.
- No voxel storage, chunk generation, world persistence, physics, ECS, audio, or editor.
- SDL input currently handles application quit and Escape only.
- Memory tracking applies only to allocations routed through the supplied PMR resource.
- Taskflow is an execution backend; engine resource priorities and cancellation are not implemented.
