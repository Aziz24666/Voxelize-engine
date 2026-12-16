# Third-party notices

The default application uses Flecs 4.2.0, SDL3 3.4.22, Taskflow 4.1.0, Vulkan, vk-bootstrap 1.4.363, and Vulkan Memory Allocator 3.5.0. glslang 16.7.0 is a build-time shader compiler. The experimental Diligent backend additionally builds Diligent Engine 2.5.6 and DiligentFX at commit `5301bfd3bb36fe231fee31ae2a28a4e5175a7551` under Apache-2.0. EnTT 4.0.0 and GoogleTest 1.18.0 are used only by evaluation/test targets and are not installed in release packages.

- Flecs: MIT; its optional bundled add-ons may contain separately licensed code. Preserve the notices supplied by the selected vcpkg package for every enabled add-on. The pinned vcpkg port calls out EmbeddableWebServer (BSD-2-Clause), wyhash (Unlicense/public domain), and STM32 float-format code.
- EnTT: MIT; test/evaluation-only.
- SDL3: Zlib, MIT, Apache-2.0, and BSD-3-Clause components; see the SDL distribution's license and notices.
- Taskflow: MIT.
- vk-bootstrap: MIT.
- Vulkan Memory Allocator: MIT.
- glslang: BSD-style license set; retain the upstream `LICENSE.txt` and notices for the compiler and any included components.
- Vulkan headers and loader: follow the notices provided by the pinned Khronos Vulkan/vcpkg packages and any Vulkan SDK or loader distributed with a build.
- Diligent Engine and DiligentFX: Apache-2.0; the selected DiligentCore, DiligentFX, and DiligentTools submodules contain their own license files and may have separately licensed dependencies. Preserve those notices and audit the exact fetched dependency set before redistribution.
- GoogleTest: BSD-3-Clause; test-only.

Exact package versions are locked by the vcpkg baseline in vcpkg.json. Recheck package and transitive notices whenever the baseline or dependency features change. No proprietary SDK or Steam Audio binary is currently redistributed.
