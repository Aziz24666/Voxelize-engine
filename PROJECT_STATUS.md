# Project status

**Released version:** 0.1.0  
**Current milestone:** Phase 1 — Core foundation (implemented, tested, and released)  
**Last updated:** 2026-12-14

## Implemented

- SDL3 application lifecycle with window mode and headless event mode.
- Quit and Escape input foundations.
- Core status/error values, logging, assertions, monotonic frame timing, and a PMR tracking resource.
- Taskflow executor wrapper with a conservative automatic worker count.
- GoogleTest coverage for status, memory accounting, frame timing, and task execution.
- CMake/vcpkg configuration and Windows/Linux GitHub Actions build, test, smoke, package, and tag-release workflow.
- Phase 0 architecture, roadmap, dependency adoption, license, and release documentation.

## Verification and release

- Repository inspection: complete; the starting repository contained only THIRD_PARTY.md.
- Local native build: unavailable because the current development environment has no C++ compiler/SDK.
- GitHub Actions run #10, tag v0.1.0 at commit 62fb305dffa9087337603c4595aed02f042b0d79: Windows x64 and Ubuntu 22.04 x64 Release builds passed.
- The native GoogleTest executable passed on both platforms (four test cases in one CTest target).
- The headless application smoke check and package staging passed on both platforms.
- GitHub Release v0.1.0 is published with both platform archives: https://github.com/Aziz24666/Voxelize-engine/releases/tag/v0.1.0.
- Performance: not measured; the renderer and voxel workload do not exist yet.

## Known limitations

- No renderer, Vulkan device selection, GPU resource management, or graphical scene.
- No .NET host or C# gameplay API yet.
- No voxel storage, chunk generation, world persistence, physics, ECS, audio, or editor.
- SDL input currently handles application quit and Escape only.
- Memory tracking applies only to allocations routed through the supplied PMR resource.
- Taskflow is an execution backend; engine resource priorities and cancellation are not implemented.
