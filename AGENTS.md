# Repository instructions

Read PROJECT_STATUS.md, ROADMAP.md, ARCHITECTURE.md, and THIRD_PARTY.md before changing engine architecture or dependencies. Treat the master specification as the product direction: build incrementally, preserve working functionality, and report what is actually implemented and verified.

## Engineering rules

- Use C++20 for native runtime code. Keep public APIs small, ownership explicit, and platform or vendor APIs behind engine interfaces.
- Keep engine-owned policies such as resource budgets, streaming priorities, cancellation, handles, and serialization independent of third-party library types.
- Do not add empty modules or describe planned systems as implemented. Mark work as planned, experimental, in development, implemented, tested, or production-ready.
- Pin third-party dependencies and record exact versions and licenses in THIRD_PARTY.md and NOTICE.md. Audit redistribution terms before packaging new libraries or data.
- Keep runtime, editor, and test dependencies separated. Tests should not be included in release packages.
- Preserve low-end hardware support. No baseline feature may require ray tracing, mesh shaders, CUDA, or dedicated VRAM.
- Update PROJECT_STATUS.md and ROADMAP.md when milestone scope or implementation status changes.
- Use the CMake/vcpkg commands in README.md. GitHub Actions is the authoritative Windows/Linux build and test path.
- Run relevant tests for implementation changes. Never hide failed builds, tests, smoke checks, or release packaging.
- Do not create or push a version tag or publish a GitHub Release unless the user explicitly asks for a release. Ordinary engine changes should build and test through GitHub Actions on main without a version tag.
- Pushing a version tag matching v* automatically publishes a GitHub Release after the Windows x64 and Linux x64 builds and tests pass; only push such a tag after explicit release authorization.
- Do not commit generated build output, vcpkg downloads, editor settings, or machine-specific files.
