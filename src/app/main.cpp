#include "core/frame_clock.hpp"
#include "core/frame_profiler.hpp"
#include "core/logger.hpp"
#include "core/performance_profile.hpp"
#include "core/resource_budget.hpp"
#include "geometry/mesh_data.hpp"
#include "gameplay/entity_world.hpp"
#include "jobs/job_system.hpp"
#include "platform/hardware_detection.hpp"
#include "platform/sdl_application.hpp"
#if defined(VOXELIZE_USE_DILIGENT_RENDERER)
#include "renderer/diligent_renderer.hpp"
#else
#include "renderer/vulkan_renderer.hpp"
#endif
#include "world/voxel_chunk.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <iomanip>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <cstdio>
#endif

namespace {

constexpr std::size_t kDemoWorldChunksPerAxis = 6;
constexpr std::size_t kDemoWorldChunkCount =
    kDemoWorldChunksPerAxis * kDemoWorldChunksPerAxis;

#if defined(_WIN32)
LONG WINAPI ReportUnhandledWindowsException(EXCEPTION_POINTERS* exception) {
    const DWORD code = exception != nullptr && exception->ExceptionRecord != nullptr
        ? exception->ExceptionRecord->ExceptionCode
        : 0;
    const void* address = exception != nullptr && exception->ExceptionRecord != nullptr
        ? exception->ExceptionRecord->ExceptionAddress
        : nullptr;
    const auto image_base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto instruction = reinterpret_cast<std::uintptr_t>(address);
    const auto relative_address = instruction >= image_base ? instruction - image_base : 0;
    std::fprintf(
        stderr,
        "[FATAL] Unhandled Windows exception 0x%08lX at %p (image base %p, RVA 0x%llX)\n",
        code,
        address,
        reinterpret_cast<const void*>(image_base),
        static_cast<unsigned long long>(relative_address));
    HANDLE process = GetCurrentProcess();
    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME | SYMOPT_LOAD_LINES);
    if (SymInitialize(process, nullptr, TRUE)) {
        alignas(SYMBOL_INFO)
            std::array<char, sizeof(SYMBOL_INFO) + MAX_SYM_NAME * sizeof(char)> symbol_storage{};
        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(symbol_storage.data());
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = MAX_SYM_NAME;
        DWORD64 symbol_displacement = 0;
        if (SymFromAddr(process, instruction, &symbol_displacement, symbol)) {
            IMAGEHLP_LINE64 source_line{};
            source_line.SizeOfStruct = sizeof(source_line);
            DWORD line_displacement = 0;
            if (SymGetLineFromAddr64(process, instruction, &line_displacement, &source_line)) {
                std::fprintf(
                    stderr,
                    "[FATAL] Faulting symbol: %s at %s:%lu\n",
                    symbol->Name,
                    source_line.FileName,
                    source_line.LineNumber);
            } else {
                std::fprintf(stderr, "[FATAL] Faulting symbol: %s\n", symbol->Name);
            }
        }
        SymCleanup(process);
    }
    std::fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

std::optional<voxelize::core::PerformanceTier> ParseTier(std::string_view value) {
    using voxelize::core::PerformanceTier;
    if (value == "low") {
        return PerformanceTier::Low;
    }
    if (value == "medium") {
        return PerformanceTier::Medium;
    }
    if (value == "high") {
        return PerformanceTier::High;
    }
    return std::nullopt;
}

std::optional<voxelize::renderer::GpuPreference> ParseGpuPreference(std::string_view value) {
    using voxelize::renderer::GpuPreference;
    if (value == "auto") {
        return GpuPreference::Automatic;
    }
    if (value == "integrated") {
        return GpuPreference::Integrated;
    }
    if (value == "discrete") {
        return GpuPreference::Discrete;
    }
    return std::nullopt;
}

double ToMilliseconds(double seconds) {
    return seconds * 1000.0;
}

void UpdateCamera(
    voxelize::renderer::CameraState& camera,
    const voxelize::platform::InputState& input,
    double delta_seconds) noexcept {
    constexpr float kMoveSpeed = 8.0F;
    constexpr float kLookSpeed = 1.8F;
    constexpr float kMaximumFrameDelta = 0.1F;
    constexpr float kMaximumPitch = 1.5F;
    constexpr float kFullTurnRadians = 6.28318530718F;

    const float delta = std::clamp(static_cast<float>(delta_seconds), 0.0F, kMaximumFrameDelta);
    camera.yaw_radians = std::remainder(
        camera.yaw_radians + input.look_horizontal_axis * kLookSpeed * delta,
        kFullTurnRadians);
    camera.pitch_radians = std::clamp(
        camera.pitch_radians + input.look_vertical_axis * kLookSpeed * delta,
        -kMaximumPitch,
        kMaximumPitch);

    float forward_axis = input.move_forward_axis;
    float right_axis = input.move_right_axis;
    const float horizontal_length = std::sqrt(
        forward_axis * forward_axis + right_axis * right_axis);
    if (horizontal_length > 1.0F) {
        forward_axis /= horizontal_length;
        right_axis /= horizontal_length;
    }

    const float sin_yaw = std::sin(camera.yaw_radians);
    const float cos_yaw = std::cos(camera.yaw_radians);
    camera.position[0] += (sin_yaw * forward_axis + cos_yaw * right_axis) * kMoveSpeed * delta;
    camera.position[1] += input.move_vertical_axis * kMoveSpeed * delta;
    camera.position[2] += (cos_yaw * forward_axis - sin_yaw * right_axis) * kMoveSpeed * delta;
}

void AppendDemoTriangle(
    voxelize::geometry::MeshData& mesh,
    const std::array<std::array<float, 3>, 3>& positions,
    const std::array<float, 3>& color) {
    const auto base_index = static_cast<std::uint32_t>(mesh.vertices.size());
    const std::array<float, 3> edge_a{
        positions[1][0] - positions[0][0],
        positions[1][1] - positions[0][1],
        positions[1][2] - positions[0][2],
    };
    const std::array<float, 3> edge_b{
        positions[2][0] - positions[0][0],
        positions[2][1] - positions[0][1],
        positions[2][2] - positions[0][2],
    };
    std::array<float, 3> normal{
        edge_a[1] * edge_b[2] - edge_a[2] * edge_b[1],
        edge_a[2] * edge_b[0] - edge_a[0] * edge_b[2],
        edge_a[0] * edge_b[1] - edge_a[1] * edge_b[0],
    };
    const float normal_length = std::sqrt(
        normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
    for (float& component : normal) {
        component /= normal_length;
    }
    for (const auto& position : positions) {
        voxelize::geometry::MeshVertex vertex{};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            vertex.position[axis] = position[axis];
            vertex.color[axis] = color[axis];
            vertex.normal[axis] = normal[axis];
        }
        vertex.material_id = 4;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.insert(mesh.indices.end(), {base_index, base_index + 1, base_index + 2});
}

voxelize::geometry::MeshData CreateDemoPyramidMesh() {
    constexpr std::array<float, 3> sand{0.62F, 0.45F, 0.27F};
    constexpr std::array<float, 3> gold{0.94F, 0.61F, 0.18F};
    constexpr std::array<float, 3> orange{0.85F, 0.34F, 0.12F};
    constexpr std::array<float, 3> yellow{0.98F, 0.78F, 0.28F};

    constexpr std::array<float, 3> a{8.0F, 7.0F, 11.0F};
    constexpr std::array<float, 3> b{10.0F, 7.0F, 11.0F};
    constexpr std::array<float, 3> c{10.0F, 7.0F, 13.0F};
    constexpr std::array<float, 3> d{8.0F, 7.0F, 13.0F};
    constexpr std::array<float, 3> tip{9.0F, 10.0F, 12.0F};

    voxelize::geometry::MeshData mesh;
    mesh.vertices.reserve(18);
    mesh.indices.reserve(18);
    AppendDemoTriangle(mesh, {a, c, d}, sand);
    AppendDemoTriangle(mesh, {a, b, c}, sand);
    AppendDemoTriangle(mesh, {a, b, tip}, gold);
    AppendDemoTriangle(mesh, {b, c, tip}, orange);
    AppendDemoTriangle(mesh, {c, d, tip}, yellow);
    AppendDemoTriangle(mesh, {d, a, tip}, gold);
    return mesh;
}

} // namespace

int main(int argc, char** argv) {
#if defined(_WIN32)
    SetUnhandledExceptionFilter(&ReportUnhandledWindowsException);
#endif

    bool headless = false;
    bool diagnostics = false;
    std::size_t frame_limit = 0;
    std::optional<voxelize::core::PerformanceTier> requested_tier;
    auto gpu_preference = voxelize::renderer::GpuPreference::Automatic;

    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--headless") {
            headless = true;
        } else if (argument == "--diagnostics") {
            diagnostics = true;
        } else if (argument == "--quality") {
            if (i + 1 >= argc) {
                std::cerr << "--quality requires low, medium, or high\n";
                return 2;
            }
            const std::string_view value(argv[++i]);
            requested_tier = ParseTier(value);
            if (!requested_tier) {
                std::cerr << "--quality requires low, medium, or high\n";
                return 2;
            }
        } else if (argument == "--gpu") {
            if (i + 1 >= argc) {
                std::cerr << "--gpu requires auto, integrated, or discrete\n";
                return 2;
            }
            const std::string_view value(argv[++i]);
            const auto preference = ParseGpuPreference(value);
            if (!preference) {
                std::cerr << "--gpu requires auto, integrated, or discrete\n";
                return 2;
            }
            gpu_preference = *preference;
        } else if (argument == "--frames") {
            if (i + 1 >= argc) {
                std::cerr << "--frames requires a positive integer\n";
                return 2;
            }

            const std::string_view value(argv[++i]);
            const auto result = std::from_chars(
                value.data(),
                value.data() + value.size(),
                frame_limit);
            if (result.ec != std::errc{} ||
                result.ptr != value.data() + value.size() ||
                frame_limit == 0) {
                std::cerr << "--frames requires a positive integer\n";
                return 2;
            }
        } else if (argument == "--help") {
            std::cout << "Voxelize Engine " << VOXELIZE_VERSION << "\n"
                      << "Usage: voxelize_app [--headless] [--frames count] "
                         "[--quality low|medium|high] [--gpu auto|integrated|discrete] "
                         "[--diagnostics]\n"
                      << "Window controls: WASD move, Q/E vertical, arrow keys look.\n";
            return 0;
        } else {
            std::cerr << "Unknown argument: " << argument << '\n';
            return 2;
        }
    }

    if (headless && frame_limit == 0) {
        frame_limit = 1;
    }

    const voxelize::geometry::MeshData prop_mesh = CreateDemoPyramidMesh();
    if (!voxelize::geometry::IsValidTriangleMesh(prop_mesh)) {
        voxelize::core::Log(
            voxelize::core::LogLevel::Critical,
            "The conventional demo mesh is invalid.");
        return 1;
    }

#if defined(VOXELIZE_USE_DILIGENT_RENDERER) && defined(__linux__)
    if (!headless) {
        // Diligent's Linux Vulkan swapchain currently consumes an XCB window.
        // X11 mode also works under Wayland through XWayland.
        if (::setenv("SDL_VIDEODRIVER", "x11", 1) != 0) {
            voxelize::core::Log(
                voxelize::core::LogLevel::Critical,
                "Could not select SDL's X11 video driver for the Diligent renderer.");
            return 1;
        }
    }
#endif

    voxelize::platform::SdlApplication application;
#if defined(VOXELIZE_USE_DILIGENT_D3D12)
    constexpr bool require_vulkan_window = false;
#else
    constexpr bool require_vulkan_window = true;
#endif
    const auto status = application.Initialize(
        headless, "Voxelize Engine", 1280, 720, require_vulkan_window);
    if (!status) {
        voxelize::core::Log(voxelize::core::LogLevel::Critical, status.Message());
        return 1;
    }
    voxelize::core::Log(voxelize::core::LogLevel::Debug, "SDL application initialization completed.");

#if defined(VOXELIZE_USE_DILIGENT_RENDERER)
    voxelize::renderer::DiligentRenderer renderer;
#else
    voxelize::renderer::VulkanRenderer renderer;
#endif
    std::vector<voxelize::renderer::MeshHandle> visible_meshes;
    visible_meshes.reserve(kDemoWorldChunkCount + 1);
    std::size_t voxel_triangle_count = 0;
    if (!headless) {
        voxelize::core::Log(voxelize::core::LogLevel::Debug, "Starting renderer initialization.");
        const auto renderer_status = renderer.Initialize(application.Window(), gpu_preference);
        if (!renderer_status) {
            voxelize::core::Log(voxelize::core::LogLevel::Critical, renderer_status.Message());
            return 1;
        }
        voxelize::core::Log(
            voxelize::core::LogLevel::Debug,
            "Windowed renderer initialization completed.");

        using voxelize::world::ChunkCoordinate;
        using voxelize::world::VoxelChunk;
        voxelize::core::Log(
            voxelize::core::LogLevel::Debug,
            "Building the demo voxel chunk meshes.");
        std::vector<ChunkCoordinate> chunk_coordinates;
        std::vector<VoxelChunk> chunks;
        chunk_coordinates.reserve(kDemoWorldChunkCount);
        chunks.reserve(kDemoWorldChunkCount);
        for (std::size_t z = 0; z < kDemoWorldChunksPerAxis; ++z) {
            for (std::size_t x = 0; x < kDemoWorldChunksPerAxis; ++x) {
                const ChunkCoordinate coordinate{
                    static_cast<std::int32_t>(x),
                    0,
                    static_cast<std::int32_t>(z),
                };
                chunk_coordinates.push_back(coordinate);
                chunks.push_back(VoxelChunk::CreateDemoTerrain(coordinate));
            }
        }

        for (std::size_t z = 0; z < kDemoWorldChunksPerAxis; ++z) {
            for (std::size_t x = 0; x < kDemoWorldChunksPerAxis; ++x) {
                const std::size_t index = z * kDemoWorldChunksPerAxis + x;
                voxelize::world::VoxelChunkNeighbors neighbors{};
                if (x > 0) {
                    neighbors.negative_x = &chunks[index - 1];
                }
                if (x + 1 < kDemoWorldChunksPerAxis) {
                    neighbors.positive_x = &chunks[index + 1];
                }
                if (z > 0) {
                    neighbors.negative_z = &chunks[index - kDemoWorldChunksPerAxis];
                }
                if (z + 1 < kDemoWorldChunksPerAxis) {
                    neighbors.positive_z = &chunks[index + kDemoWorldChunksPerAxis];
                }

                const auto terrain_mesh = chunks[index].BuildMesh(chunk_coordinates[index], neighbors);
                voxel_triangle_count += terrain_mesh.indices.size() / 3;
                voxelize::renderer::MeshHandle terrain_handle;
                const std::string upload_message =
                    "Uploading voxel chunk mesh " + std::to_string(index + 1) + ".";
                voxelize::core::Log(voxelize::core::LogLevel::Debug, upload_message);
                const auto mesh_status = renderer.CreateMesh(terrain_mesh, terrain_handle);
                if (!mesh_status) {
                    voxelize::core::Log(voxelize::core::LogLevel::Critical, mesh_status.Message());
                    return 1;
                }
                voxelize::core::Log(
                    voxelize::core::LogLevel::Debug,
                    "Voxel chunk mesh upload completed.");
                visible_meshes.push_back(terrain_handle);
            }
        }

        voxelize::renderer::MeshHandle prop_handle;
        voxelize::core::Log(
            voxelize::core::LogLevel::Debug,
            "Uploading the demo prop mesh.");
        const auto prop_status = renderer.CreateMesh(prop_mesh, prop_handle);
        if (!prop_status) {
            voxelize::core::Log(voxelize::core::LogLevel::Critical, prop_status.Message());
            return 1;
        }
        voxelize::core::Log(
            voxelize::core::LogLevel::Debug,
            "Demo prop mesh upload completed.");
        visible_meshes.push_back(prop_handle);
    }

    const voxelize::core::HardwareInfo hardware = voxelize::platform::DetectHardware();
    const voxelize::core::PerformanceProfile profile =
        voxelize::core::SelectPerformanceProfile(hardware, requested_tier);
    voxelize::core::ResourceBudgetManager budgets(profile.pool_budgets);
    voxelize::jobs::JobSystem profiled_jobs(profile.worker_count);
    voxelize::gameplay::EntityWorld entities;
    voxelize::core::FrameClock clock;
    voxelize::core::FrameProfiler frame_profiler;
    voxelize::renderer::CameraState camera;
    voxelize::core::Log(
        voxelize::core::LogLevel::Info,
        headless ? "Native foundation started in headless mode."
                 : "Native foundation window opened.");

    std::size_t completed_frames = 0;
    bool running = true;
    while (running && (frame_limit == 0 || completed_frames < frame_limit)) {
        const voxelize::platform::InputState input = application.PumpEvents();
        running = !input.quit_requested && !input.escape_pressed;
        const double delta_seconds = clock.TickSeconds();
        frame_profiler.RecordFrame(delta_seconds);
        UpdateCamera(camera, input, delta_seconds);
        const auto entity_status = entities.Update(static_cast<float>(delta_seconds));
        if (!entity_status) {
            voxelize::core::Log(voxelize::core::LogLevel::Critical, entity_status.Message());
            return 1;
        }
        if (!headless) {
            voxelize::core::Log(voxelize::core::LogLevel::Debug, "Starting frame rendering.");
            const auto render_status = renderer.Render(visible_meshes, camera);
            if (!render_status) {
                voxelize::core::Log(voxelize::core::LogLevel::Critical, render_status.Message());
                return 1;
            }
            voxelize::core::Log(voxelize::core::LogLevel::Debug, "Frame rendering completed.");
        }

        ++completed_frames;
        if (running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    const std::string workers_message =
        "Worker threads available: " + std::to_string(profiled_jobs.WorkerCount());
    voxelize::core::Log(voxelize::core::LogLevel::Debug, workers_message);

    if (diagnostics) {
        if (!headless && renderer.GpuTimestampsAvailable()) {
            const auto finalize_status = renderer.FinalizeGpuTimings();
            if (!finalize_status) {
                voxelize::core::Log(voxelize::core::LogLevel::Warning, finalize_status.Message());
            }
        }
        constexpr double kBytesPerMiB = 1024.0 * 1024.0;
        const auto budget_snapshot = budgets.Snapshot();
        const auto timing = frame_profiler.Snapshot();
        std::cout << std::fixed << std::setprecision(2)
                  << "\nVoxelize diagnostics\n"
                  << "Voxel workload: " << (headless ? 0 : kDemoWorldChunkCount)
                  << " chunks, " << voxel_triangle_count << " triangles\n"
                  << "GPU preference: "
                  << (gpu_preference == voxelize::renderer::GpuPreference::Integrated
                          ? "integrated"
                          : (gpu_preference == voxelize::renderer::GpuPreference::Discrete
                                 ? "discrete"
                                 : "auto"))
                  << '\n'
                  << "CPU logical cores: " << hardware.logical_cpu_cores << '\n'
                  << "System memory: "
                  << static_cast<double>(hardware.physical_memory_bytes) / kBytesPerMiB
                  << " MiB\n"
                  << "Performance profile: "
                  << voxelize::core::PerformanceTierName(profile.active_tier)
                  << " (detected: "
                  << voxelize::core::PerformanceTierName(profile.detected_tier) << ")\n"
                  << "Background workers: " << profile.worker_count << '\n'
                  << "Engine memory budget: "
                  << static_cast<double>(budget_snapshot.total_capacity_bytes) / kBytesPerMiB
                  << " MiB\n";
        for (std::size_t i = 0; i < voxelize::core::kResourcePoolCount; ++i) {
            const auto pool = static_cast<voxelize::core::ResourcePool>(i);
            const auto& usage = budget_snapshot.pools[i];
            std::cout << "  " << voxelize::core::ResourcePoolName(pool) << ": "
                      << static_cast<double>(usage.reserved_bytes) / kBytesPerMiB << " / "
                      << static_cast<double>(usage.capacity_bytes) / kBytesPerMiB
                      << " MiB reserved\n";
        }
        std::cout << "Frame timing samples: " << timing.sample_count << '\n'
                  << "Frame time avg / p50 / p95 / p99: "
                  << ToMilliseconds(timing.average_seconds) << " / "
                  << ToMilliseconds(timing.p50_seconds) << " / "
                  << ToMilliseconds(timing.p95_seconds) << " / "
                  << ToMilliseconds(timing.p99_seconds) << " ms\n";
        if (renderer.GpuTimestampsAvailable()) {
            const auto gpu_timing = renderer.GpuTimingSnapshot();
            std::cout << "GPU timing samples: " << gpu_timing.sample_count << '\n'
                      << "GPU frame time avg / p50 / p95 / p99: "
                      << ToMilliseconds(gpu_timing.average_seconds) << " / "
                      << ToMilliseconds(gpu_timing.p50_seconds) << " / "
                      << ToMilliseconds(gpu_timing.p95_seconds) << " / "
                      << ToMilliseconds(gpu_timing.p99_seconds) << " ms\n";
        } else {
            std::cout << "GPU frame time: unavailable (timestamp queries unsupported or headless)\n";
        }
    }
    return 0;
}
