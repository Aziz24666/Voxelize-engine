# Desktop renderer baseline

**Captured:** 2026-12-15  
**Engine commit:** `578e5bbc04afb52fc997b33bb4546b24b6153137`  
**Build:** Windows x64 development artifact from [GitHub Actions run #40](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49562526950); Windows and Linux build, test, and smoke-check jobs passed. The release job was skipped and no release was published.

## Test setup

- **OS:** Windows 10 IoT Enterprise LTSC, version 10.0.19044
- **CPU:** Intel Core i3-1005G1, 2 physical cores / 4 logical processors
- **Memory:** 7.75 GiB visible system RAM
- **GPUs:** NVIDIA GeForce MX330 (driver 32.0.15.8278) and Intel UHD Graphics (driver 31.0.101.2115)
- **Selected Vulkan device:** NVIDIA GeForce MX330
- **Display and power:** 1920×1080 desktop, Ultimate Performance power plan
- **Engine workload:** fixed 1280×720 window, two adjacent voxel chunks plus the indexed pyramid, default camera, no camera input, `--quality low`
- **Procedure:** 7,200-frame warm-up followed by five independent 3,600-frame runs, each with `--diagnostics`

The quality override currently selects engine budgets and worker count; it does not change render resolution or scene detail. Each measured run reports 3,600 frame intervals and took about 61–64 seconds.

## Results

| Run | Wall time (s) | Avg (ms) | p50 (ms) | p95 (ms) | p99 (ms) | Process CPU (s) | Peak working set (MiB) | Sampled MX330 utilization (%) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Warm-up | 121.59 | 16.65 | 4.25 | 50.07 | 50.61 | 7.1 | 150.1 | 8.8 |
| 1 | 61.17 | 16.63 | 2.49 | 50.07 | 50.43 | 2.7 | 150.0 | 7.7 |
| 2 | 64.32 | 16.86 | 16.66 | 17.29 | 31.30 | 4.6 | 150.0 | 12.9 |
| 3 | 64.19 | 17.20 | 16.65 | 17.34 | 49.82 | 3.3 | 149.9 | 8.1 |
| 4 | 64.28 | 17.18 | 16.66 | 17.20 | 30.71 | 3.3 | 149.9 | 9.0 |
| 5 | 64.24 | 17.35 | 2.94 | 50.08 | 50.54 | 3.5 | 150.0 | 8.4 |

Across the five measured runs, the mean of the reported average frame times was **17.04 ms**. Per-run p95 ranged from **17.20 to 50.08 ms**. Working set stayed close to **150 MiB**. This establishes an initial reference point for the small scene; it does not show renderer-framework performance or satisfy the full acceptance benchmark.

## Measurement limits

- The profiler measures CPU loop intervals. It is not a Vulkan GPU timestamp or isolated main-thread render-time measurement. Each interval includes the previous iteration's rendering/present wait and the fixed 1 ms sleep; the swapchain requests FIFO presentation.
- Timing tails varied sharply between runs. In two runs p50 was about 2.5–3 ms while p95 was about 50 ms; three runs had p50 near 16.7 ms and p95 near 17.2–17.3 ms. Keep per-run data visible when comparing future changes.
- Process CPU time and peak working set were sampled from Windows every three seconds, so peak memory is approximate. NVIDIA utilization was also sampled every three seconds through `nvidia-smi`; it is whole-device utilization, not attribution to the engine process.
- The scene is a rendering smoke workload with only three meshes. It has no textured materials, lighting, chunk streaming, editing, or dense draw workload. Do not use it alone to choose a production renderer.

For the next comparison, keep this capture as the Vulkan reference and first grow a representative voxel material and lighting workload. Then compare the same assets and camera on the existing Vulkan adapter and candidate frameworks, recording GPU timestamps, CPU frame time, package size, startup memory, build/integration effort, and visual feature coverage.
