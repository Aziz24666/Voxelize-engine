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

This capture remains the historical reference for the original three-mesh scene. The expanded 36-chunk Vulkan capture below is the current hardware baseline and the starting point for evaluating renderer candidates.

## 36-chunk Vulkan renderer reference

**Captured:** 2026-12-15
**Engine commit:** `28e214f6b7800c96e0512981e54329472e41cc50`
**Build:** Windows x64 Release development artifact from [GitHub Actions run #43](https://github.com/Aziz24666/Voxelize-engine/actions/runs/49576647092); Windows and Ubuntu 22.04 builds, native tests, ECS comparisons, and headless smoke checks passed. The release job was skipped; no release was published.

### Test setup

- **OS:** Windows 10 IoT Enterprise LTSC, version 10.0.19044
- **CPU:** Intel Core i3-1005G1, 2 physical cores / 4 logical processors
- **Memory:** 7.75 GiB visible system RAM
- **GPUs:** NVIDIA GeForce MX330 (driver 32.0.15.8278) and Intel UHD Graphics (driver 31.0.101.2115)
- **Display and power:** 1920×1080 desktop, Ultimate Performance power plan; engine window fixed at 1280×720
- **Workload:** deterministic 6×6 grid of 16³ voxel chunks, 99,360 voxel triangles, plus a six-triangle indexed pyramid; default camera, no input, `--quality low`
- **Procedure:** separate 7,200-frame warm-up for each GPU followed by five 3,600-frame runs using `--gpu discrete` or `--gpu integrated` and `--diagnostics`

Both adapters were selected by name in the renderer log and supported Vulkan timestamp queries. The logged triangle total counts terrain only; the pyramid adds six triangles. Each measured run reported 3,600 CPU and GPU timing samples.

### Results

Each timing cell is average / p50 / p95 / p99 in milliseconds. The final two rows show the mean of the five per-run statistics; percentile means are descriptive summaries, not percentiles recomputed from pooled frame samples.

| GPU | Run | CPU frame time | GPU command time |
|---|---:|---:|---:|
| NVIDIA MX330 | 1 | 16.63 / 2.92 / 50.03 / 50.13 | 0.57 / 0.57 / 0.58 / 0.60 |
| NVIDIA MX330 | 2 | 16.63 / 2.93 / 49.99 / 50.15 | 0.57 / 0.57 / 0.58 / 0.60 |
| NVIDIA MX330 | 3 | 16.65 / 2.98 / 50.00 / 50.14 | 0.57 / 0.57 / 0.58 / 0.60 |
| NVIDIA MX330 | 4 | 16.64 / 2.93 / 49.99 / 50.14 | 0.57 / 0.57 / 0.58 / 0.60 |
| NVIDIA MX330 | 5 | 16.64 / 2.98 / 49.99 / 50.15 | 0.57 / 0.57 / 0.58 / 0.60 |
| Intel UHD | 1 | 16.63 / 16.66 / 17.36 / 17.88 | 1.31 / 1.30 / 1.37 / 1.41 |
| Intel UHD | 2 | 16.63 / 16.66 / 17.37 / 17.96 | 1.31 / 1.30 / 1.38 / 1.42 |
| Intel UHD | 3 | 16.64 / 16.66 / 17.36 / 17.93 | 1.29 / 1.28 / 1.34 / 1.40 |
| Intel UHD | 4 | 16.63 / 16.66 / 17.33 / 17.91 | 1.29 / 1.28 / 1.35 / 1.40 |
| Intel UHD | 5 | 16.63 / 16.66 / 17.33 / 18.05 | 1.31 / 1.30 / 1.39 / 1.43 |
| MX330 mean of runs | — | 16.64 / 2.95 / 50.00 / 50.14 | 0.57 / 0.57 / 0.58 / 0.60 |
| Intel UHD mean of runs | — | 16.63 / 16.66 / 17.35 / 17.95 | 1.30 / 1.29 / 1.37 / 1.41 |

### Interpretation and limits

- The MX330 GPU command average was 0.57 ms; Intel UHD averaged 1.30 ms on this workload. These are Vulkan reference measurements for this laptop and driver pair, not a renderer-framework comparison.
- CPU frame time covers the main loop interval, including the previous render/present wait and a fixed 1 ms sleep. It is not isolated CPU submission time or worker-thread time. The MX330 runs repeatedly show a roughly 50 ms p95/p99 tail while Intel's p95 stayed near 17.3 ms; retain the per-run figures when comparing later builds.
- Vulkan timestamps cover the submitted command-buffer interval, not presentation or CPU scheduling. Peak memory, process CPU time, and worker-thread CPU time were not measured in this capture.
- The material atlas is generated procedurally, and lighting is basic directional Lambert. PBR, imported mipmapped textures, shadows, streaming, and asset editing remain unimplemented; candidate evaluations should exercise these features and report build/package size, startup memory, integration effort, and feature coverage alongside timings.
