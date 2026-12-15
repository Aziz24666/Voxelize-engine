# Voxelize Engine

A C++20 engine foundation for a low-end-first voxel sandbox game engine with planned C# game development support. This repository is being built in small, verified milestones.

## Current state

The executable opens an SDL3 Vulkan window, draws a colored indexed test cube with a perspective camera and depth testing, and handles quit/Escape input; `--headless` remains available for CI smoke checks. vk-bootstrap 1.4.363 sets up the device and swapchain, VMA 3.5.0 allocates the test mesh and per-swapchain depth images, and glslang 16.7.0 compiles the GLSL shaders during the build. The renderer rebuilds its pipeline and depth targets on window resize. The native foundation includes status values, logging, assertions, frame timing, an opt-in PMR memory tracker, and a Taskflow job runner. Phase 2 adds CPU/RAM profiles, shared memory reservations, and frame-time diagnostics. An early ECS prototype provides engine-owned entity handles, a Flecs-backed world, and versioned snapshots; EnTT is test-only for query comparison. Public mesh resources, optimized GPU uploads, lighting, voxel world, C# runtime, and editor are still future work.

Run `voxelize_app --diagnostics` to print detected CPU/RAM, the selected profile, worker count, memory pool budgets and reservations, and average/p50/p95/p99 frame times. Use `--quality low|medium|high` to override automatic profile selection. Memory reservations are an engine policy API; subsystems must reserve before allocating for their usage to be accounted for. GPU capability/memory reporting and available-RAM detection remain future work.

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

GitHub Actions builds, tests, and smoke-runs on Windows and Linux. Pushing a version tag such as v0.1.0 runs the same checks, packages both platforms, and publishes a GitHub Release after both packages pass. Create and push a version tag only when a release has been explicitly requested; ordinary engine development uses `main` CI without publishing a release.
