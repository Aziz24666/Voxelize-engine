# Third-party notices

The current application statically links SDL3 3.4.22 and includes Taskflow 4.1.0 headers. Their upstream licenses are listed below. GoogleTest 1.18.0 is used only by the test executable and is not installed in release packages.

- SDL3: Zlib, MIT, Apache-2.0, and BSD-3-Clause components; see the SDL distribution's license and notices.
- Taskflow: MIT.
- GoogleTest: BSD-3-Clause; test-only.

Exact package versions are locked by the vcpkg baseline in vcpkg.json. Recheck package and transitive notices whenever the baseline or dependency features change. No proprietary SDK or Steam Audio binary is currently redistributed.
