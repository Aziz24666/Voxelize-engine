# Release process

Release versions use semantic version tags prefixed with v, such as v0.1.0.

Creating and pushing a `v*` tag automatically publishes a GitHub Release after the platform checks pass. Do not create or push a version tag, or publish a release, until the user explicitly asks for a release. For regular development work, push to `main` and use its Windows/Linux build and test workflow without tagging a version.

1. Update the project version in the root CMakeLists.txt and add a matching entry to the changelog when versioned release notes are maintained.
2. Update PROJECT_STATUS.md and ROADMAP.md with actual implementation and verification state. Recheck THIRD_PARTY.md and NOTICE.md for redistributed dependencies.
3. Push the version commit to main and confirm the Windows and Linux GitHub Actions build, test, and headless smoke jobs pass.
4. Create and push the version tag at that commit, for example: git tag v0.1.0; git push origin v0.1.0.
5. The workflow rebuilds and tests both platforms, packages x64 archives, then creates or updates the GitHub Release and uploads both assets.
6. Check the release page and download each archive. Linux packages are built on Ubuntu 22.04 and require a compatible x86-64 Linux system; Windows packages target Windows 10/11 x64. A release is not complete if either platform job or asset upload failed.

The workflow requires no personal access token. Its publish job receives a repository-scoped GITHUB_TOKEN with contents: write. Avoid editing or moving an existing version tag; create a new version tag for each release.
