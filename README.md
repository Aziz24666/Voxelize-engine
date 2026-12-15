# Voxelize Engine

A C++20 engine foundation for a low-end-first voxel sandbox game engine with planned C# game development support. This repository is being built in small, verified milestones.

## Current state

The executable opens an SDL3 Vulkan window and renders a deterministic 6×6 terrain grid (36 voxel chunks) plus a colored indexed pyramid. Chunk meshes carry face normals, local UVs, and demo material IDs; the renderer samples a small procedural material atlas and applies directional Lambert lighting. Vulkan timestamp queries report GPU frame time when supported, and `--diagnostics` prints the workload's chunk and triangle counts. Chunks store byte-sized block types, cull faces hidden by blocks in adjacent chunks, and build world-positioned indexed geometry through a renderer-neutral mesh format. The Vulkan renderer provides generation-checked mesh handles, depth testing, and a visible-mesh list. vk-bootstrap 1.4.363 sets up the device and swapchain, VMA 3.5.0 allocates mesh buffers, the atlas, and per-swapchain depth images, and glslang 16.7.0 compiles GLSL shaders during the build. The renderer rebuilds its pipeline and depth targets on window resize. In the window, use WASD to move, Q/E to move vertically, and the arrow keys to look around. `--headless` remains available for CI smoke checks. The native foundation includes status values, logging, assertions, frame timing, an opt-in PMR memory tracker, and a Taskflow job runner. Phase 2 adds CPU/RAM profiles, shared memory reservations, and frame-time diagnostics. An early ECS prototype provides engine-owned entity handles, a Flecs-backed world, and versioned snapshots; EnTT is test-only for query comparison. PBR materials, mipmapped imported textures, shadows, greedy meshing, chunk streaming/persistence, optimized GPU uploads, C# runtime, and editor are still future work.

Run `voxelize_app --diagnostics` to print detected CPU/RAM, the selected profile, worker count, memory pool budgets and reservations, voxel workload size, CPU frame intervals, and average/p50/p95/p99 GPU frame times when timestamp queries are supported. Use `--quality low|medium|high` to override automatic profile selection and `--gpu auto|integrated|discrete` to select a Vulkan device type for testing. Memory reservations are an engine policy API; subsystems must reserve before allocating for their usage to be accounted for. GPU capability/memory reporting and available-RAM detection remain future work.

See PROJECT_STATUS.md for verification and known limitations, ROADMAP.md for milestones, ARCHITECTURE.md for design, and THIRD_PARTY.md / NOTICE.md for dependencies and licenses.

## Build locally

Install a C++20 toolchain, CMake 3.28 or newer, Git, and platform build prerequisites. On Linux, install autoconf, autoconf-archive, automake, bison, flex, gettext, libtool, Ninja, pkg-config, the X11 development packages (libx11-dev, libxext-dev, libxrandr-dev, libxcursor-dev, libxfixes-dev, libxi-dev, libxss-dev, libxtst-dev), libxkbcommon-dev, libwayland-dev, wayland-protocols, libegl1-mesa-dev, libgl1-mesa-dev, and libgles2-mesa-dev for the selected SDL3 backends. Bootstrap the pinned vcpkg baseline from the revision in vcpkg.json, then configure with that vcpkg toolchain.

Windows PowerShell:

    cmake -S . -B build -A x64 -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows-static
    cmake --build build --config Release
    ctest --test-dir build -C Release --output-on-failure
    .\build\bin\Release\voxelize_app.exe --headless --frames 3

Linux:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-linux -DVCPKG_MANIFEST_FEATURES=linux-window
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure
    ./build/bin/voxelize_app --headless --frames 3

The first CMake configuration downloads the pinned packages and can take several minutes. For a visible window, run voxelize_app without --headless from a desktop session.

## Build and release automation

GitHub Actions builds, tests, and smoke-runs on Windows and Linux. Pushes to `main` also retain the executable and shaders as a three-day Actions artifact for desktop rendering checks. Pushing a version tag such as v0.1.0 runs the same checks, packages both platforms, and publishes a GitHub Release after both packages pass. Create and push a version tag only when a release has been explicitly requested; ordinary engine development uses `main` CI without publishing a release.
