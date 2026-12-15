# Third-party notices

The current application uses Flecs 4.2.0, SDL3 3.4.22, and Taskflow 4.1.0. EnTT 4.0.0 and GoogleTest 1.18.0 are used only by evaluation/test targets and are not installed in release packages.

- Flecs: MIT; its optional bundled add-ons may contain separately licensed code. Preserve the notices supplied by the selected vcpkg package for every enabled add-on. The pinned vcpkg port calls out EmbeddableWebServer (BSD-2-Clause), wyhash (Unlicense/public domain), and STM32 float-format code.
- EnTT: MIT; test/evaluation-only.
- SDL3: Zlib, MIT, Apache-2.0, and BSD-3-Clause components; see the SDL distribution's license and notices.
- Taskflow: MIT.
- GoogleTest: BSD-3-Clause; test-only.

Exact package versions are locked by the vcpkg baseline in vcpkg.json. Recheck package and transitive notices whenever the baseline or dependency features change. No proprietary SDK or Steam Audio binary is currently redistributed.
