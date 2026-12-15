#include "renderer/vulkan_renderer.hpp"

#include "core/frame_profiler.hpp"
#include "core/logger.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <VkBootstrap.h>
#include <vulkan/vulkan.h>
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace voxelize::renderer {
namespace {

constexpr std::uint32_t kFramesInFlight = 2;
using Matrix4 = std::array<float, 16>;
using Vector3 = std::array<float, 3>;
using Vertex = geometry::MeshVertex;

struct RenderConstants final {
    Matrix4 view_projection{};
    std::array<float, 4> light_direction{-0.4082483F, 0.8164966F, 0.4082483F, 0.0F};
};

constexpr std::uint32_t kMaterialTileSize = 16;
constexpr std::uint32_t kMaterialTileCount = 5;
constexpr std::uint32_t kMaterialAtlasWidth = kMaterialTileSize * kMaterialTileCount;
constexpr std::uint32_t kMaterialAtlasHeight = kMaterialTileSize;

struct GpuMesh final {
    VkBuffer vertex_buffer{VK_NULL_HANDLE};
    VmaAllocation vertex_allocation{VK_NULL_HANDLE};
    VkBuffer index_buffer{VK_NULL_HANDLE};
    VmaAllocation index_allocation{VK_NULL_HANDLE};
    std::uint32_t index_count{};
};

struct DepthAttachment final {
    VkImage image{VK_NULL_HANDLE};
    VmaAllocation allocation{VK_NULL_HANDLE};
    VkImageView view{VK_NULL_HANDLE};
};

float Dot(const Vector3& left, const Vector3& right) noexcept {
    return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
}

Vector3 Normalize(const Vector3& value) noexcept {
    const float length = std::sqrt(Dot(value, value));
    return {value[0] / length, value[1] / length, value[2] / length};
}

Vector3 Cross(const Vector3& left, const Vector3& right) noexcept {
    return {
        left[1] * right[2] - left[2] * right[1],
        left[2] * right[0] - left[0] * right[2],
        left[0] * right[1] - left[1] * right[0],
    };
}

Matrix4 Multiply(const Matrix4& left, const Matrix4& right) noexcept {
    Matrix4 result{};
    for (std::size_t column = 0; column < 4; ++column) {
        for (std::size_t row = 0; row < 4; ++row) {
            for (std::size_t index = 0; index < 4; ++index) {
                result[column * 4 + row] +=
                    left[index * 4 + row] * right[column * 4 + index];
            }
        }
    }
    return result;
}

Matrix4 CameraViewProjection(
    std::uint32_t width,
    std::uint32_t height,
    const CameraState& camera) noexcept {
    constexpr float kNearPlane = 0.1F;
    constexpr float kFarPlane = 250.0F;
    constexpr float kFieldOfViewRadians = 1.0471975512F;

    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const float focal_length = 1.0F / std::tan(kFieldOfViewRadians * 0.5F);

    Matrix4 projection{};
    projection[0] = focal_length / aspect;
    projection[5] = -focal_length;
    projection[10] = kFarPlane / (kNearPlane - kFarPlane);
    projection[11] = -1.0F;
    projection[14] = (kNearPlane * kFarPlane) / (kNearPlane - kFarPlane);

    const Vector3 eye = camera.position;
    const float cos_pitch = std::cos(camera.pitch_radians);
    const Vector3 forward = Normalize({
        std::sin(camera.yaw_radians) * cos_pitch,
        std::sin(camera.pitch_radians),
        std::cos(camera.yaw_radians) * cos_pitch,
    });
    constexpr Vector3 world_up{0.0F, 1.0F, 0.0F};
    const Vector3 right = Normalize(Cross(forward, world_up));
    const Vector3 up = Cross(right, forward);

    Matrix4 view{};
    view[0] = right[0];
    view[4] = right[1];
    view[8] = right[2];
    view[12] = -Dot(right, eye);
    view[1] = up[0];
    view[5] = up[1];
    view[9] = up[2];
    view[13] = -Dot(up, eye);
    view[2] = -forward[0];
    view[6] = -forward[1];
    view[10] = -forward[2];
    view[14] = Dot(forward, eye);
    view[15] = 1.0F;
    return Multiply(projection, view);
}

core::Status BootstrapFailure(std::string_view operation, const std::error_code& error) {
    std::string message(operation);
    message += ": ";
    message += error.message();
    return core::Status::Error(core::StatusCode::InitializationFailed, message);
}

core::Status VulkanFailure(std::string_view operation, VkResult result) {
    std::string message(operation);
    message += " failed with VkResult ";
    message += std::to_string(static_cast<int>(result));
    return core::Status::Error(core::StatusCode::RuntimeError, message);
}

std::uint64_t AllocateRendererIdentifier() noexcept {
    static std::atomic<std::uint64_t> next_identifier{1};
    std::uint64_t candidate = next_identifier.load(std::memory_order_relaxed);
    while (candidate != std::numeric_limits<std::uint64_t>::max()) {
        if (next_identifier.compare_exchange_weak(
                candidate,
                candidate + 1,
                std::memory_order_relaxed,
                std::memory_order_relaxed)) {
            return candidate;
        }
    }
    return 0;
}

std::vector<std::uint8_t> CreateDemoMaterialAtlasPixels() {
    std::vector<std::uint8_t> pixels(
        static_cast<std::size_t>(kMaterialAtlasWidth) * kMaterialAtlasHeight * 4U,
        255U);
    for (std::uint32_t tile = 0; tile < kMaterialTileCount; ++tile) {
        for (std::uint32_t y = 0; y < kMaterialTileSize; ++y) {
            for (std::uint32_t x = 0; x < kMaterialTileSize; ++x) {
                std::array<int, 3> color{};
                if (tile == 0 || (tile == 1 && y >= 12U)) {
                    color = {76, 153, 59};
                } else if (tile == 1 || tile == 2) {
                    color = {126, 84, 51};
                } else if (tile == 3) {
                    color = {139, 144, 151};
                } else {
                    color = {255, 255, 255};
                }

                const std::uint32_t pattern = (x * 7U + y * 11U + tile * 13U) % 17U;
                const int variation = tile == 4U
                    ? 0
                    : (pattern == 0U ? -18 : (pattern == 1U ? 10 : 0));
                const std::size_t pixel =
                    (static_cast<std::size_t>(y) * kMaterialAtlasWidth +
                     static_cast<std::size_t>(tile) * kMaterialTileSize + x) * 4U;
                for (std::size_t channel = 0; channel < 3; ++channel) {
                    pixels[pixel + channel] = static_cast<std::uint8_t>(
                        std::clamp(color[channel] + variation, 0, 255));
                }
                pixels[pixel + 3] = 255U;
            }
        }
    }
    return pixels;
}

} // namespace

struct VulkanRenderer::Impl final {
    struct MeshSlot final {
        GpuMesh mesh;
        std::uint32_t generation{1};
        bool alive{};
    };

    std::uint64_t renderer_identifier{};
    SDL_Window* window{};
    vkb::Instance instance;
    VkSurfaceKHR surface{VK_NULL_HANDLE};
    vkb::PhysicalDevice physical_device;
    vkb::Device device;
    vkb::Swapchain swapchain;
    VmaAllocator allocator{VK_NULL_HANDLE};
    VkQueue graphics_queue{VK_NULL_HANDLE};
    VkQueue present_queue{VK_NULL_HANDLE};
    VkRenderPass render_pass{VK_NULL_HANDLE};
    VkPipelineLayout pipeline_layout{VK_NULL_HANDLE};
    VkPipeline graphics_pipeline{VK_NULL_HANDLE};
    VkDescriptorSetLayout material_set_layout{VK_NULL_HANDLE};
    VkDescriptorPool material_descriptor_pool{VK_NULL_HANDLE};
    VkDescriptorSet material_descriptor_set{VK_NULL_HANDLE};
    VkImage material_atlas_image{VK_NULL_HANDLE};
    VmaAllocation material_atlas_allocation{VK_NULL_HANDLE};
    VkImageView material_atlas_view{VK_NULL_HANDLE};
    VkSampler material_atlas_sampler{VK_NULL_HANDLE};
    VkFormat depth_format{VK_FORMAT_UNDEFINED};
    std::vector<VkImageView> image_views;
    std::vector<DepthAttachment> depth_attachments;
    std::vector<VkFramebuffer> framebuffers;
    std::vector<MeshSlot> mesh_slots;
    std::vector<std::uint32_t> free_mesh_slots;
    VkCommandPool command_pool{VK_NULL_HANDLE};
    std::array<VkCommandBuffer, kFramesInFlight> command_buffers{};
    VkQueryPool timestamp_query_pool{VK_NULL_HANDLE};
    std::array<bool, kFramesInFlight> timestamp_pending{};
    std::uint32_t timestamp_valid_bits{};
    float timestamp_period_ns{};
    core::FrameProfiler gpu_frame_profiler;
    std::array<VkSemaphore, kFramesInFlight> image_available{};
    std::vector<VkSemaphore> render_finished;
    std::array<VkFence, kFramesInFlight> in_flight{};
    std::vector<VkFence> image_fences;
    std::uint32_t current_frame{};
    bool initialized{};

    [[nodiscard]] core::Status Initialize(
        SDL_Window* target_window,
        GpuPreference gpu_preference) {
        renderer_identifier = AllocateRendererIdentifier();
        if (renderer_identifier == 0) {
            return core::Status::Error(
                core::StatusCode::InitializationFailed,
                "No renderer resource identifiers remain.");
        }
        window = target_window;

        std::uint32_t extension_count = 0;
        const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&extension_count);
        if (extensions == nullptr || extension_count == 0) {
            return core::Status::Error(
                core::StatusCode::InitializationFailed,
                std::string("SDL could not provide Vulkan instance extensions: ") + SDL_GetError());
        }

        auto instance_result = vkb::InstanceBuilder{}
            .set_app_name("Voxelize Engine")
            .set_engine_name("Voxelize Engine")
            .require_api_version(1, 0)
            .set_headless(true)
            .enable_extensions(extension_count, extensions)
            .build();
        if (!instance_result) {
            return BootstrapFailure("Vulkan instance creation", instance_result.error());
        }
        instance = std::move(instance_result.value());

        if (!SDL_Vulkan_CreateSurface(window, instance.instance, nullptr, &surface)) {
            return core::Status::Error(
                core::StatusCode::InitializationFailed,
                std::string("SDL could not create a Vulkan surface: ") + SDL_GetError());
        }

        vkb::PhysicalDeviceSelector physical_device_selector{instance, surface};
        physical_device_selector.set_minimum_version(VK_API_VERSION_1_0);
        if (gpu_preference == GpuPreference::Integrated) {
            physical_device_selector
                .prefer_gpu_device_type(vkb::PreferredDeviceType::integrated)
                .allow_any_gpu_device_type(false);
        } else if (gpu_preference == GpuPreference::Discrete) {
            physical_device_selector
                .prefer_gpu_device_type(vkb::PreferredDeviceType::discrete)
                .allow_any_gpu_device_type(false);
        }
        auto physical_result = physical_device_selector.select();
        if (!physical_result) {
            return BootstrapFailure("Vulkan physical-device selection", physical_result.error());
        }
        physical_device = std::move(physical_result.value());

        auto device_result = vkb::DeviceBuilder{physical_device}.build();
        if (!device_result) {
            return BootstrapFailure("Vulkan logical-device creation", device_result.error());
        }
        device = std::move(device_result.value());

        auto graphics_result = device.get_queue(vkb::QueueType::graphics);
        if (!graphics_result) {
            return BootstrapFailure("Vulkan graphics-queue selection", graphics_result.error());
        }
        graphics_queue = graphics_result.value();

        auto present_result = device.get_queue(vkb::QueueType::present);
        if (!present_result) {
            return BootstrapFailure("Vulkan present-queue selection", present_result.error());
        }
        present_queue = present_result.value();

        const core::Status allocator_status = CreateAllocator();
        if (!allocator_status) {
            return allocator_status;
        }
        const core::Status descriptor_status = CreateMaterialDescriptorLayout();
        if (!descriptor_status) {
            return descriptor_status;
        }
        const core::Status layout_status = CreatePipelineLayout();
        if (!layout_status) {
            return layout_status;
        }

        int width = 0;
        int height = 0;
        if (!SDL_GetWindowSizeInPixels(window, &width, &height) || width <= 0 || height <= 0) {
            return core::Status::Error(
                core::StatusCode::InitializationFailed,
                "Vulkan window has no drawable pixel extent.");
        }
        const core::Status swapchain_status = CreateSwapchain(width, height);
        if (!swapchain_status) {
            return swapchain_status;
        }

        const auto queue_index = device.get_queue_index(vkb::QueueType::graphics);
        if (!queue_index) {
            return BootstrapFailure("Vulkan graphics command-queue selection", queue_index.error());
        }

        VkCommandPoolCreateInfo pool_info{};
        pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool_info.queueFamilyIndex = queue_index.value();
        VkResult result = vkCreateCommandPool(device.device, &pool_info, nullptr, &command_pool);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkCreateCommandPool", result);
        }

        const core::Status atlas_status = CreateMaterialAtlas();
        if (!atlas_status) {
            return atlas_status;
        }
        const core::Status timestamp_status = CreateTimestampQueryPool(queue_index.value());
        if (!timestamp_status) {
            return timestamp_status;
        }

        VkCommandBufferAllocateInfo command_info{};
        command_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        command_info.commandPool = command_pool;
        command_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        command_info.commandBufferCount = kFramesInFlight;
        result = vkAllocateCommandBuffers(device.device, &command_info, command_buffers.data());
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkAllocateCommandBuffers", result);
        }

        VkSemaphoreCreateInfo semaphore_info{};
        semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        VkFenceCreateInfo fence_info{};
        fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        for (std::uint32_t i = 0; i < kFramesInFlight; ++i) {
            result = vkCreateSemaphore(device.device, &semaphore_info, nullptr, &image_available[i]);
            if (result != VK_SUCCESS) {
                return VulkanFailure("vkCreateSemaphore(image available)", result);
            }
            result = vkCreateFence(device.device, &fence_info, nullptr, &in_flight[i]);
            if (result != VK_SUCCESS) {
                return VulkanFailure("vkCreateFence", result);
            }
        }

        initialized = true;
        core::Log(core::LogLevel::Info, "Vulkan device selected: " + physical_device.name);
        core::Log(core::LogLevel::Info, timestamp_query_pool != VK_NULL_HANDLE
            ? "Vulkan GPU timestamp queries enabled."
            : "Vulkan GPU timestamp queries unavailable.");
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status CreateAllocator() {
        VmaAllocatorCreateInfo allocator_info{};
        allocator_info.instance = instance.instance;
        allocator_info.physicalDevice = physical_device.physical_device;
        allocator_info.device = device.device;
        allocator_info.vulkanApiVersion = VK_API_VERSION_1_0;
        const VkResult result = vmaCreateAllocator(&allocator_info, &allocator);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vmaCreateAllocator", result);
        }
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status CreateMaterialDescriptorLayout() {
        VkDescriptorSetLayoutBinding binding{};
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        VkDescriptorSetLayoutCreateInfo layout_info{};
        layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layout_info.bindingCount = 1;
        layout_info.pBindings = &binding;
        const VkResult result = vkCreateDescriptorSetLayout(
            device.device,
            &layout_info,
            nullptr,
            &material_set_layout);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkCreateDescriptorSetLayout(materials)", result);
        }
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status CreateTimestampQueryPool(std::uint32_t graphics_queue_index) {
        std::uint32_t queue_family_count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(
            physical_device.physical_device,
            &queue_family_count,
            nullptr);
        std::vector<VkQueueFamilyProperties> queue_families(queue_family_count);
        vkGetPhysicalDeviceQueueFamilyProperties(
            physical_device.physical_device,
            &queue_family_count,
            queue_families.data());
        if (static_cast<std::size_t>(graphics_queue_index) >= queue_families.size()) {
            return core::Status::Error(
                core::StatusCode::InitializationFailed,
                "Vulkan graphics queue family index is invalid.");
        }

        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical_device.physical_device, &properties);
        timestamp_valid_bits = queue_families[graphics_queue_index].timestampValidBits;
        timestamp_period_ns = properties.limits.timestampPeriod;
        if (timestamp_valid_bits == 0 || timestamp_period_ns <= 0.0F) {
            timestamp_valid_bits = 0;
            return core::Status::Ok();
        }

        VkQueryPoolCreateInfo query_info{};
        query_info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        query_info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        query_info.queryCount = kFramesInFlight * 2;
        const VkResult result = vkCreateQueryPool(
            device.device,
            &query_info,
            nullptr,
            &timestamp_query_pool);
        if (result != VK_SUCCESS) {
            timestamp_valid_bits = 0;
            core::Log(
                core::LogLevel::Info,
                "Vulkan timestamp query pool creation failed; GPU timings are disabled.");
        }
        return core::Status::Ok();
    }

    void DestroyBuffer(VkBuffer& buffer, VmaAllocation& allocation) noexcept {
        if (buffer != VK_NULL_HANDLE && allocator != VK_NULL_HANDLE) {
            vmaDestroyBuffer(allocator, buffer, allocation);
        }
        buffer = VK_NULL_HANDLE;
        allocation = VK_NULL_HANDLE;
    }

    void DestroyGpuMesh(GpuMesh& mesh) noexcept {
        DestroyBuffer(mesh.vertex_buffer, mesh.vertex_allocation);
        DestroyBuffer(mesh.index_buffer, mesh.index_allocation);
        mesh.index_count = 0;
    }

    [[nodiscard]] core::Status CreateMappedBuffer(
        const void* data,
        VkDeviceSize size,
        VkBufferUsageFlags usage,
        VkBuffer& buffer,
        VmaAllocation& allocation,
        std::string_view purpose) {
        VkBufferCreateInfo buffer_info{};
        buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer_info.size = size;
        buffer_info.usage = usage;
        buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VmaAllocationCreateInfo allocation_info{};
        allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
        allocation_info.flags =
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo allocation_result{};
        const VkResult result = vmaCreateBuffer(
            allocator,
            &buffer_info,
            &allocation_info,
            &buffer,
            &allocation,
            &allocation_result);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vmaCreateBuffer(GPU upload)", result);
        }
        if (allocation_result.pMappedData == nullptr) {
            DestroyBuffer(buffer, allocation);
            return core::Status::Error(
                core::StatusCode::InitializationFailed,
                "VMA did not map a GPU upload buffer.");
        }
        std::memcpy(allocation_result.pMappedData, data, static_cast<std::size_t>(size));
        const VkResult flush_result = vmaFlushAllocation(allocator, allocation, 0, VK_WHOLE_SIZE);
        if (flush_result != VK_SUCCESS) {
            DestroyBuffer(buffer, allocation);
            return VulkanFailure(
                std::string("vmaFlushAllocation(") + std::string(purpose) + ")",
                flush_result);
        }
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status CreateGpuMesh(
        std::span<const Vertex> vertices,
        std::span<const std::uint32_t> indices,
        GpuMesh& mesh) {
        if (vertices.empty() || indices.empty() || indices.size() % 3 != 0 ||
            indices.size() > std::numeric_limits<std::uint32_t>::max()) {
            return core::Status::Error(
                core::StatusCode::InvalidArgument,
                "A GPU mesh requires non-empty triangle-list data within Vulkan size limits.");
        }
        for (const std::uint32_t index : indices) {
            if (index >= vertices.size()) {
                return core::Status::Error(
                    core::StatusCode::InvalidArgument,
                    "A GPU mesh index is outside the vertex array.");
            }
        }

        core::Status status = CreateMappedBuffer(
            vertices.data(),
            static_cast<VkDeviceSize>(vertices.size_bytes()),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            mesh.vertex_buffer,
            mesh.vertex_allocation,
            "vertex buffer");
        if (!status) {
            return status;
        }
        status = CreateMappedBuffer(
            indices.data(),
            static_cast<VkDeviceSize>(indices.size_bytes()),
            VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
            mesh.index_buffer,
            mesh.index_allocation,
            "index buffer");
        if (!status) {
            DestroyGpuMesh(mesh);
            return status;
        }
        mesh.index_count = static_cast<std::uint32_t>(indices.size());
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status CreateMaterialAtlas() {
        const std::vector<std::uint8_t> pixels = CreateDemoMaterialAtlasPixels();
        VkBuffer staging_buffer{VK_NULL_HANDLE};
        VmaAllocation staging_allocation{VK_NULL_HANDLE};
        core::Status status = CreateMappedBuffer(
            pixels.data(),
            static_cast<VkDeviceSize>(pixels.size()),
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            staging_buffer,
            staging_allocation,
            "material atlas staging buffer");
        if (!status) {
            return status;
        }

        VkImageCreateInfo image_info{};
        image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image_info.imageType = VK_IMAGE_TYPE_2D;
        image_info.format = VK_FORMAT_R8G8B8A8_UNORM;
        image_info.extent = {kMaterialAtlasWidth, kMaterialAtlasHeight, 1};
        image_info.mipLevels = 1;
        image_info.arrayLayers = 1;
        image_info.samples = VK_SAMPLE_COUNT_1_BIT;
        image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
        image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VmaAllocationCreateInfo image_allocation_info{};
        image_allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
        image_allocation_info.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        VkResult result = vmaCreateImage(
            allocator,
            &image_info,
            &image_allocation_info,
            &material_atlas_image,
            &material_atlas_allocation,
            nullptr);
        if (result != VK_SUCCESS) {
            DestroyBuffer(staging_buffer, staging_allocation);
            return VulkanFailure("vmaCreateImage(material atlas)", result);
        }

        VkCommandBuffer upload_command{VK_NULL_HANDLE};
        VkCommandBufferAllocateInfo command_info{};
        command_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        command_info.commandPool = command_pool;
        command_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        command_info.commandBufferCount = 1;
        result = vkAllocateCommandBuffers(device.device, &command_info, &upload_command);
        if (result != VK_SUCCESS) {
            DestroyBuffer(staging_buffer, staging_allocation);
            return VulkanFailure("vkAllocateCommandBuffers(material atlas)", result);
        }

        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        result = vkBeginCommandBuffer(upload_command, &begin_info);
        if (result != VK_SUCCESS) {
            vkFreeCommandBuffers(device.device, command_pool, 1, &upload_command);
            DestroyBuffer(staging_buffer, staging_allocation);
            return VulkanFailure("vkBeginCommandBuffer(material atlas)", result);
        }

        VkImageMemoryBarrier to_transfer{};
        to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        to_transfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_transfer.image = material_atlas_image;
        to_transfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        to_transfer.subresourceRange.levelCount = 1;
        to_transfer.subresourceRange.layerCount = 1;
        to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(
            upload_command,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &to_transfer);

        VkBufferImageCopy copy{};
        copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copy.imageSubresource.layerCount = 1;
        copy.imageExtent = {kMaterialAtlasWidth, kMaterialAtlasHeight, 1};
        vkCmdCopyBufferToImage(
            upload_command,
            staging_buffer,
            material_atlas_image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1,
            &copy);

        VkImageMemoryBarrier to_shader{};
        to_shader.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        to_shader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_shader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        to_shader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_shader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        to_shader.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_shader.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_shader.image = material_atlas_image;
        to_shader.subresourceRange = to_transfer.subresourceRange;
        vkCmdPipelineBarrier(
            upload_command,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &to_shader);

        result = vkEndCommandBuffer(upload_command);
        if (result == VK_SUCCESS) {
            VkSubmitInfo submit_info{};
            submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            submit_info.commandBufferCount = 1;
            submit_info.pCommandBuffers = &upload_command;
            result = vkQueueSubmit(graphics_queue, 1, &submit_info, VK_NULL_HANDLE);
            if (result == VK_SUCCESS) {
                result = vkQueueWaitIdle(graphics_queue);
            }
        }
        vkFreeCommandBuffers(device.device, command_pool, 1, &upload_command);
        DestroyBuffer(staging_buffer, staging_allocation);
        if (result != VK_SUCCESS) {
            return VulkanFailure("Vulkan material atlas upload", result);
        }

        VkImageViewCreateInfo view_info{};
        view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_info.image = material_atlas_image;
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = image_info.format;
        view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view_info.subresourceRange.levelCount = 1;
        view_info.subresourceRange.layerCount = 1;
        result = vkCreateImageView(device.device, &view_info, nullptr, &material_atlas_view);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkCreateImageView(material atlas)", result);
        }

        VkSamplerCreateInfo sampler_info{};
        sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampler_info.magFilter = VK_FILTER_NEAREST;
        sampler_info.minFilter = VK_FILTER_NEAREST;
        sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.maxLod = 0.0F;
        result = vkCreateSampler(device.device, &sampler_info, nullptr, &material_atlas_sampler);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkCreateSampler(material atlas)", result);
        }

        VkDescriptorPoolSize pool_size{};
        pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        pool_size.descriptorCount = 1;
        VkDescriptorPoolCreateInfo pool_info{};
        pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool_info.maxSets = 1;
        pool_info.poolSizeCount = 1;
        pool_info.pPoolSizes = &pool_size;
        result = vkCreateDescriptorPool(device.device, &pool_info, nullptr, &material_descriptor_pool);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkCreateDescriptorPool(materials)", result);
        }

        VkDescriptorSetAllocateInfo set_info{};
        set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        set_info.descriptorPool = material_descriptor_pool;
        set_info.descriptorSetCount = 1;
        set_info.pSetLayouts = &material_set_layout;
        result = vkAllocateDescriptorSets(device.device, &set_info, &material_descriptor_set);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkAllocateDescriptorSets(materials)", result);
        }

        VkDescriptorImageInfo image_descriptor{};
        image_descriptor.sampler = material_atlas_sampler;
        image_descriptor.imageView = material_atlas_view;
        image_descriptor.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = material_descriptor_set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image_descriptor;
        vkUpdateDescriptorSets(device.device, 1, &write, 0, nullptr);
        return core::Status::Ok();
    }

    void DestroyMaterialResources() noexcept {
        if (device.device != VK_NULL_HANDLE) {
            if (material_descriptor_pool != VK_NULL_HANDLE) {
                vkDestroyDescriptorPool(device.device, material_descriptor_pool, nullptr);
            }
            if (material_atlas_sampler != VK_NULL_HANDLE) {
                vkDestroySampler(device.device, material_atlas_sampler, nullptr);
            }
            if (material_atlas_view != VK_NULL_HANDLE) {
                vkDestroyImageView(device.device, material_atlas_view, nullptr);
            }
            if (material_set_layout != VK_NULL_HANDLE) {
                vkDestroyDescriptorSetLayout(device.device, material_set_layout, nullptr);
            }
        }
        if (material_atlas_image != VK_NULL_HANDLE && allocator != VK_NULL_HANDLE) {
            vmaDestroyImage(allocator, material_atlas_image, material_atlas_allocation);
        }
        material_descriptor_set = VK_NULL_HANDLE;
        material_descriptor_pool = VK_NULL_HANDLE;
        material_atlas_sampler = VK_NULL_HANDLE;
        material_atlas_view = VK_NULL_HANDLE;
        material_atlas_image = VK_NULL_HANDLE;
        material_atlas_allocation = VK_NULL_HANDLE;
        material_set_layout = VK_NULL_HANDLE;
    }

    [[nodiscard]] MeshSlot* FindMeshSlot(MeshHandle handle) noexcept {
        if (!handle.IsValid() || handle.renderer_identifier != renderer_identifier ||
            handle.index >= mesh_slots.size()) {
            return nullptr;
        }
        MeshSlot& slot = mesh_slots[handle.index];
        return slot.alive && slot.generation == handle.generation ? &slot : nullptr;
    }

    [[nodiscard]] core::Status CreateMesh(
        const geometry::MeshData& data,
        MeshHandle& handle) {
        handle = {};
        if (!initialized) {
            return core::Status::Error(
                core::StatusCode::RuntimeError,
                "Vulkan renderer must be initialized before creating a mesh.");
        }
        if (!geometry::IsValidTriangleMesh(data)) {
            return core::Status::Error(
                core::StatusCode::InvalidArgument,
                "Mesh data must contain finite vertices and valid triangle-list indices.");
        }

        const bool reused_slot = !free_mesh_slots.empty();
        std::uint32_t index = 0;
        if (reused_slot) {
            index = free_mesh_slots.back();
            free_mesh_slots.pop_back();
        } else {
            if (mesh_slots.size() >= MeshHandle::kInvalidIndex) {
                return core::Status::Error(
                    core::StatusCode::RuntimeError,
                    "The Vulkan renderer has exhausted its mesh handle slots.");
            }
            index = static_cast<std::uint32_t>(mesh_slots.size());
            mesh_slots.emplace_back();
        }

        MeshSlot& slot = mesh_slots[index];
        const core::Status status = CreateGpuMesh(data.vertices, data.indices, slot.mesh);
        if (!status) {
            if (reused_slot) {
                free_mesh_slots.push_back(index);
            } else {
                mesh_slots.pop_back();
            }
            return status;
        }
        slot.alive = true;
        handle = {renderer_identifier, index, slot.generation};
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status DestroyMesh(MeshHandle handle) {
        MeshSlot* slot = FindMeshSlot(handle);
        if (slot == nullptr) {
            return core::Status::Error(
                core::StatusCode::InvalidArgument,
                "Mesh handle is stale or belongs to a different renderer.");
        }
        const VkResult wait_result = vkDeviceWaitIdle(device.device);
        if (wait_result != VK_SUCCESS) {
            return VulkanFailure("vkDeviceWaitIdle before mesh destruction", wait_result);
        }
        DestroyGpuMesh(slot->mesh);
        slot->alive = false;
        if (slot->generation == std::numeric_limits<std::uint32_t>::max()) {
            return core::Status::Ok();
        } else {
            ++slot->generation;
            free_mesh_slots.push_back(handle.index);
        }
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status CreatePipelineLayout() {
        VkPushConstantRange constants_range{};
        constants_range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        constants_range.offset = 0;
        constants_range.size = static_cast<std::uint32_t>(sizeof(RenderConstants));

        VkPipelineLayoutCreateInfo layout_info{};
        layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layout_info.setLayoutCount = 1;
        layout_info.pSetLayouts = &material_set_layout;
        layout_info.pushConstantRangeCount = 1;
        layout_info.pPushConstantRanges = &constants_range;
        const VkResult result = vkCreatePipelineLayout(
            device.device,
            &layout_info,
            nullptr,
            &pipeline_layout);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkCreatePipelineLayout", result);
        }
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status CreateShaderModule(std::string_view filename, VkShaderModule& module) {
        const char* base_path = SDL_GetBasePath();
        if (base_path == nullptr) {
            return core::Status::Error(
                core::StatusCode::InitializationFailed,
                std::string("SDL_GetBasePath failed: ") + SDL_GetError());
        }
        std::string path(base_path);
        path += "shaders/";
        path.append(filename);

        std::size_t file_size = 0;
        void* file_data = SDL_LoadFile(path.c_str(), &file_size);
        if (file_data == nullptr) {
            return core::Status::Error(
                core::StatusCode::InitializationFailed,
                std::string("Could not load shader ") + path + ": " + SDL_GetError());
        }
        if (file_size == 0 || file_size % sizeof(std::uint32_t) != 0) {
            SDL_free(file_data);
            return core::Status::Error(
                core::StatusCode::InitializationFailed,
                std::string("Shader has an invalid SPIR-V size: ") + path);
        }

        std::vector<std::uint32_t> shader_code(file_size / sizeof(std::uint32_t));
        std::memcpy(shader_code.data(), file_data, file_size);
        SDL_free(file_data);

        VkShaderModuleCreateInfo shader_info{};
        shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        shader_info.codeSize = file_size;
        shader_info.pCode = shader_code.data();
        const VkResult result = vkCreateShaderModule(device.device, &shader_info, nullptr, &module);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkCreateShaderModule", result);
        }
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status CreateGraphicsPipeline() {
        VkShaderModule vertex_shader{VK_NULL_HANDLE};
        VkShaderModule fragment_shader{VK_NULL_HANDLE};
        core::Status status = CreateShaderModule("voxel_scene.vert.spv", vertex_shader);
        if (!status) {
            return status;
        }
        status = CreateShaderModule("voxel_scene.frag.spv", fragment_shader);
        if (!status) {
            vkDestroyShaderModule(device.device, vertex_shader, nullptr);
            return status;
        }

        std::array<VkPipelineShaderStageCreateInfo, 2> shader_stages{};
        shader_stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shader_stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        shader_stages[0].module = vertex_shader;
        shader_stages[0].pName = "main";
        shader_stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shader_stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        shader_stages[1].module = fragment_shader;
        shader_stages[1].pName = "main";

        VkVertexInputBindingDescription vertex_binding{};
        vertex_binding.binding = 0;
        vertex_binding.stride = static_cast<std::uint32_t>(sizeof(Vertex));
        vertex_binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        std::array<VkVertexInputAttributeDescription, 5> vertex_attributes{};
        vertex_attributes[0].location = 0;
        vertex_attributes[0].binding = 0;
        vertex_attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
        vertex_attributes[0].offset = static_cast<std::uint32_t>(offsetof(Vertex, position));
        vertex_attributes[1].location = 1;
        vertex_attributes[1].binding = 0;
        vertex_attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
        vertex_attributes[1].offset = static_cast<std::uint32_t>(offsetof(Vertex, color));
        vertex_attributes[2].location = 2;
        vertex_attributes[2].binding = 0;
        vertex_attributes[2].format = VK_FORMAT_R32G32B32_SFLOAT;
        vertex_attributes[2].offset = static_cast<std::uint32_t>(offsetof(Vertex, normal));
        vertex_attributes[3].location = 3;
        vertex_attributes[3].binding = 0;
        vertex_attributes[3].format = VK_FORMAT_R32G32_SFLOAT;
        vertex_attributes[3].offset = static_cast<std::uint32_t>(offsetof(Vertex, uv));
        vertex_attributes[4].location = 4;
        vertex_attributes[4].binding = 0;
        vertex_attributes[4].format = VK_FORMAT_R32_UINT;
        vertex_attributes[4].offset = static_cast<std::uint32_t>(offsetof(Vertex, material_id));

        VkPipelineVertexInputStateCreateInfo vertex_input{};
        vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertex_input.vertexBindingDescriptionCount = 1;
        vertex_input.pVertexBindingDescriptions = &vertex_binding;
        vertex_input.vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(vertex_attributes.size());
        vertex_input.pVertexAttributeDescriptions = vertex_attributes.data();

        VkPipelineInputAssemblyStateCreateInfo input_assembly{};
        input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineViewportStateCreateInfo viewport_state{};
        viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewport_state.viewportCount = 1;
        viewport_state.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo rasterization{};
        rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterization.polygonMode = VK_POLYGON_MODE_FILL;
        rasterization.cullMode = VK_CULL_MODE_NONE;
        rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rasterization.lineWidth = 1.0F;

        VkPipelineMultisampleStateCreateInfo multisampling{};
        multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo depth_stencil{};
        depth_stencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depth_stencil.depthTestEnable = VK_TRUE;
        depth_stencil.depthWriteEnable = VK_TRUE;
        depth_stencil.depthCompareOp = VK_COMPARE_OP_LESS;
        depth_stencil.depthBoundsTestEnable = VK_FALSE;
        depth_stencil.stencilTestEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState blend_attachment{};
        blend_attachment.colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT |
            VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT |
            VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo color_blending{};
        color_blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        color_blending.attachmentCount = 1;
        color_blending.pAttachments = &blend_attachment;

        const std::array<VkDynamicState, 2> dynamic_states{
            VK_DYNAMIC_STATE_VIEWPORT,
            VK_DYNAMIC_STATE_SCISSOR,
        };
        VkPipelineDynamicStateCreateInfo dynamic_state{};
        dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic_state.dynamicStateCount = static_cast<std::uint32_t>(dynamic_states.size());
        dynamic_state.pDynamicStates = dynamic_states.data();

        VkGraphicsPipelineCreateInfo pipeline_info{};
        pipeline_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipeline_info.stageCount = static_cast<std::uint32_t>(shader_stages.size());
        pipeline_info.pStages = shader_stages.data();
        pipeline_info.pVertexInputState = &vertex_input;
        pipeline_info.pInputAssemblyState = &input_assembly;
        pipeline_info.pViewportState = &viewport_state;
        pipeline_info.pRasterizationState = &rasterization;
        pipeline_info.pMultisampleState = &multisampling;
        pipeline_info.pDepthStencilState = &depth_stencil;
        pipeline_info.pColorBlendState = &color_blending;
        pipeline_info.pDynamicState = &dynamic_state;
        pipeline_info.layout = pipeline_layout;
        pipeline_info.renderPass = render_pass;
        pipeline_info.subpass = 0;
        const VkResult result = vkCreateGraphicsPipelines(
            device.device,
            VK_NULL_HANDLE,
            1,
            &pipeline_info,
            nullptr,
            &graphics_pipeline);

        vkDestroyShaderModule(device.device, fragment_shader, nullptr);
        vkDestroyShaderModule(device.device, vertex_shader, nullptr);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkCreateGraphicsPipelines", result);
        }
        return core::Status::Ok();
    }

    [[nodiscard]] VkFormat FindDepthFormat() const noexcept {
        constexpr std::array<VkFormat, 3> candidates{
            VK_FORMAT_D32_SFLOAT,
            VK_FORMAT_D24_UNORM_S8_UINT,
            VK_FORMAT_D16_UNORM,
        };
        for (const VkFormat format : candidates) {
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(
                physical_device.physical_device,
                format,
                &properties);
            if ((properties.optimalTilingFeatures &
                 VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0) {
                return format;
            }
        }
        return VK_FORMAT_UNDEFINED;
    }

    void DestroyDepthAttachments() noexcept {
        for (DepthAttachment& attachment : depth_attachments) {
            if (attachment.view != VK_NULL_HANDLE && device.device != VK_NULL_HANDLE) {
                vkDestroyImageView(device.device, attachment.view, nullptr);
            }
            if (attachment.image != VK_NULL_HANDLE && allocator != VK_NULL_HANDLE) {
                vmaDestroyImage(allocator, attachment.image, attachment.allocation);
            }
            attachment = {};
        }
        depth_attachments.clear();
        depth_format = VK_FORMAT_UNDEFINED;
    }

    [[nodiscard]] core::Status CreateDepthAttachments() {
        depth_format = FindDepthFormat();
        if (depth_format == VK_FORMAT_UNDEFINED) {
            return core::Status::Error(
                core::StatusCode::InitializationFailed,
                "The selected Vulkan device has no supported depth attachment format.");
        }

        depth_attachments.resize(image_views.size());
        for (DepthAttachment& attachment : depth_attachments) {
            VkImageCreateInfo image_info{};
            image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
            image_info.imageType = VK_IMAGE_TYPE_2D;
            image_info.format = depth_format;
            image_info.extent = {swapchain.extent.width, swapchain.extent.height, 1};
            image_info.mipLevels = 1;
            image_info.arrayLayers = 1;
            image_info.samples = VK_SAMPLE_COUNT_1_BIT;
            image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
            image_info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
            image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

            VmaAllocationCreateInfo allocation_info{};
            allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
            allocation_info.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            VkResult result = vmaCreateImage(
                allocator,
                &image_info,
                &allocation_info,
                &attachment.image,
                &attachment.allocation,
                nullptr);
            if (result != VK_SUCCESS) {
                return VulkanFailure("vmaCreateImage(depth attachment)", result);
            }

            VkImageViewCreateInfo view_info{};
            view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view_info.image = attachment.image;
            view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view_info.format = depth_format;
            view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
            view_info.subresourceRange.baseMipLevel = 0;
            view_info.subresourceRange.levelCount = 1;
            view_info.subresourceRange.baseArrayLayer = 0;
            view_info.subresourceRange.layerCount = 1;
            result = vkCreateImageView(device.device, &view_info, nullptr, &attachment.view);
            if (result != VK_SUCCESS) {
                return VulkanFailure("vkCreateImageView(depth attachment)", result);
            }
        }
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status CreateSwapchain(int width, int height) {
        auto swapchain_result = vkb::SwapchainBuilder{device}
            .set_desired_extent(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height))
            .set_desired_present_mode(VK_PRESENT_MODE_FIFO_KHR)
            .build();
        if (!swapchain_result) {
            return BootstrapFailure("Vulkan swapchain creation", swapchain_result.error());
        }
        swapchain = std::move(swapchain_result.value());

        auto views_result = swapchain.get_image_views();
        if (!views_result) {
            return BootstrapFailure("Vulkan swapchain image-view creation", views_result.error());
        }
        image_views = std::move(views_result.value());

        render_finished.resize(image_views.size(), VK_NULL_HANDLE);
        VkSemaphoreCreateInfo render_semaphore_info{};
        render_semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        for (VkSemaphore& semaphore : render_finished) {
            const VkResult semaphore_result = vkCreateSemaphore(
                device.device,
                &render_semaphore_info,
                nullptr,
                &semaphore);
            if (semaphore_result != VK_SUCCESS) {
                return VulkanFailure("vkCreateSemaphore(swapchain image)", semaphore_result);
            }
        }

        const core::Status depth_status = CreateDepthAttachments();
        if (!depth_status) {
            return depth_status;
        }

        VkAttachmentDescription color_attachment{};
        color_attachment.format = swapchain.image_format;
        color_attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color_attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color_attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        color_attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        color_attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

        VkAttachmentDescription depth_attachment{};
        depth_attachment.format = depth_format;
        depth_attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        depth_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depth_attachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depth_attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        depth_attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depth_attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        depth_attachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkAttachmentReference color_reference{};
        color_reference.attachment = 0;
        color_reference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        VkAttachmentReference depth_reference{};
        depth_reference.attachment = 1;
        depth_reference.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color_reference;
        subpass.pDepthStencilAttachment = &depth_reference;

        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass = 0;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

        const std::array<VkAttachmentDescription, 2> attachments{
            color_attachment,
            depth_attachment,
        };

        VkRenderPassCreateInfo render_pass_info{};
        render_pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        render_pass_info.attachmentCount = static_cast<std::uint32_t>(attachments.size());
        render_pass_info.pAttachments = attachments.data();
        render_pass_info.subpassCount = 1;
        render_pass_info.pSubpasses = &subpass;
        render_pass_info.dependencyCount = 1;
        render_pass_info.pDependencies = &dependency;
        VkResult result = vkCreateRenderPass(device.device, &render_pass_info, nullptr, &render_pass);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkCreateRenderPass", result);
        }

        const core::Status pipeline_status = CreateGraphicsPipeline();
        if (!pipeline_status) {
            return pipeline_status;
        }

        framebuffers.reserve(image_views.size());
        for (std::size_t index = 0; index < image_views.size(); ++index) {
            const std::array<VkImageView, 2> framebuffer_attachments{
                image_views[index],
                depth_attachments[index].view,
            };
            VkFramebufferCreateInfo framebuffer_info{};
            framebuffer_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebuffer_info.renderPass = render_pass;
            framebuffer_info.attachmentCount = static_cast<std::uint32_t>(framebuffer_attachments.size());
            framebuffer_info.pAttachments = framebuffer_attachments.data();
            framebuffer_info.width = swapchain.extent.width;
            framebuffer_info.height = swapchain.extent.height;
            framebuffer_info.layers = 1;
            VkFramebuffer framebuffer{VK_NULL_HANDLE};
            result = vkCreateFramebuffer(device.device, &framebuffer_info, nullptr, &framebuffer);
            if (result != VK_SUCCESS) {
                return VulkanFailure("vkCreateFramebuffer", result);
            }
            framebuffers.push_back(framebuffer);
        }

        image_fences.assign(image_views.size(), VK_NULL_HANDLE);
        return core::Status::Ok();
    }

    void DestroySwapchain() noexcept {
        for (const VkFramebuffer framebuffer : framebuffers) {
            vkDestroyFramebuffer(device.device, framebuffer, nullptr);
        }
        framebuffers.clear();
        DestroyDepthAttachments();
        if (graphics_pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(device.device, graphics_pipeline, nullptr);
            graphics_pipeline = VK_NULL_HANDLE;
        }
        if (render_pass != VK_NULL_HANDLE) {
            vkDestroyRenderPass(device.device, render_pass, nullptr);
            render_pass = VK_NULL_HANDLE;
        }
        if (device.device != VK_NULL_HANDLE) {
            for (const VkSemaphore semaphore : render_finished) {
                if (semaphore != VK_NULL_HANDLE) {
                    vkDestroySemaphore(device.device, semaphore, nullptr);
                }
            }
        }
        render_finished.clear();
        if (swapchain.swapchain != VK_NULL_HANDLE) {
            if (!image_views.empty()) {
                swapchain.destroy_image_views(image_views);
            }
            image_views.clear();
            vkb::destroy_swapchain(swapchain);
            swapchain = {};
        }
        image_fences.clear();
    }

    [[nodiscard]] core::Status RecreateSwapchain(int width, int height) {
        if (width <= 0 || height <= 0) {
            return core::Status::Ok();
        }
        VkResult result = vkDeviceWaitIdle(device.device);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkDeviceWaitIdle before swapchain rebuild", result);
        }
        if (command_pool != VK_NULL_HANDLE) {
            result = vkResetCommandPool(device.device, command_pool, 0);
            if (result != VK_SUCCESS) {
                return VulkanFailure("vkResetCommandPool before swapchain rebuild", result);
            }
        }
        DestroySwapchain();
        return CreateSwapchain(width, height);
    }

    [[nodiscard]] core::Status CollectGpuFrameTiming(std::uint32_t frame_index) {
        if (timestamp_query_pool == VK_NULL_HANDLE || !timestamp_pending[frame_index]) {
            return core::Status::Ok();
        }
        const std::uint32_t first_query = frame_index * 2;
        std::array<std::uint64_t, 2> timestamps{};
        const VkResult result = vkGetQueryPoolResults(
            device.device,
            timestamp_query_pool,
            first_query,
            2,
            sizeof(timestamps),
            timestamps.data(),
            sizeof(std::uint64_t),
            VK_QUERY_RESULT_64_BIT);
        if (result == VK_NOT_READY) {
            return core::Status::Ok();
        }
        timestamp_pending[frame_index] = false;
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkGetQueryPoolResults(frame timing)", result);
        }

        std::uint64_t elapsed_ticks = timestamps[1] - timestamps[0];
        if (timestamp_valid_bits < 64) {
            const std::uint64_t valid_mask = (std::uint64_t{1} << timestamp_valid_bits) - 1U;
            elapsed_ticks &= valid_mask;
        }
        const double elapsed_seconds =
            static_cast<double>(elapsed_ticks) * static_cast<double>(timestamp_period_ns) * 1.0e-9;
        gpu_frame_profiler.RecordFrame(elapsed_seconds);
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status FinalizeGpuTimings() {
        if (timestamp_query_pool == VK_NULL_HANDLE) {
            return core::Status::Ok();
        }
        const VkResult wait_result = vkDeviceWaitIdle(device.device);
        if (wait_result != VK_SUCCESS) {
            return VulkanFailure("vkDeviceWaitIdle before reading GPU timings", wait_result);
        }
        for (std::uint32_t frame_index = 0; frame_index < kFramesInFlight; ++frame_index) {
            const core::Status status = CollectGpuFrameTiming(frame_index);
            if (!status) {
                return status;
            }
        }
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status Render(
        std::span<const MeshHandle> visible_meshes,
        const CameraState& camera_state) {
        if (!initialized) {
            return core::Status::Error(core::StatusCode::RuntimeError, "Vulkan renderer is not initialized.");
        }
        for (const MeshHandle handle : visible_meshes) {
            if (FindMeshSlot(handle) == nullptr) {
                return core::Status::Error(
                    core::StatusCode::InvalidArgument,
                    "Render list contains a stale mesh handle or one from a different renderer.");
            }
        }

        int width = 0;
        int height = 0;
        if (!SDL_GetWindowSizeInPixels(window, &width, &height)) {
            return core::Status::Error(
                core::StatusCode::RuntimeError,
                std::string("SDL_GetWindowSizeInPixels failed: ") + SDL_GetError());
        }
        if (width <= 0 || height <= 0) {
            return core::Status::Ok();
        }
        if (static_cast<std::uint32_t>(width) != swapchain.extent.width ||
            static_cast<std::uint32_t>(height) != swapchain.extent.height) {
            const core::Status resize_status = RecreateSwapchain(width, height);
            if (!resize_status) {
                return resize_status;
            }
        }

        VkResult result = vkWaitForFences(device.device, 1, &in_flight[current_frame], VK_TRUE, UINT64_MAX);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkWaitForFences", result);
        }
        const core::Status timing_status = CollectGpuFrameTiming(current_frame);
        if (!timing_status) {
            return timing_status;
        }

        std::uint32_t image_index = 0;
        result = vkAcquireNextImageKHR(
            device.device,
            swapchain.swapchain,
            UINT64_MAX,
            image_available[current_frame],
            VK_NULL_HANDLE,
            &image_index);
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            return RecreateSwapchain(width, height);
        }
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
            return VulkanFailure("vkAcquireNextImageKHR", result);
        }
        const bool acquired_suboptimal = result == VK_SUBOPTIMAL_KHR;

        if (image_fences[image_index] != VK_NULL_HANDLE) {
            result = vkWaitForFences(device.device, 1, &image_fences[image_index], VK_TRUE, UINT64_MAX);
            if (result != VK_SUCCESS) {
                return VulkanFailure("vkWaitForFences(swapchain image)", result);
            }
        }
        image_fences[image_index] = in_flight[current_frame];

        result = vkResetFences(device.device, 1, &in_flight[current_frame]);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkResetFences", result);
        }
        VkCommandBuffer command_buffer = command_buffers[current_frame];
        result = vkResetCommandBuffer(command_buffer, 0);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkResetCommandBuffer", result);
        }

        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        result = vkBeginCommandBuffer(command_buffer, &begin_info);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkBeginCommandBuffer", result);
        }
        const std::uint32_t first_query = current_frame * 2;
        if (timestamp_query_pool != VK_NULL_HANDLE) {
            vkCmdResetQueryPool(command_buffer, timestamp_query_pool, first_query, 2);
            vkCmdWriteTimestamp(
                command_buffer,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                timestamp_query_pool,
                first_query);
        }

        std::array<VkClearValue, 2> clear_values{};
        clear_values[0].color.float32[0] = 0.035F;
        clear_values[0].color.float32[1] = 0.055F;
        clear_values[0].color.float32[2] = 0.085F;
        clear_values[0].color.float32[3] = 1.0F;
        clear_values[1].depthStencil.depth = 1.0F;
        clear_values[1].depthStencil.stencil = 0;
        VkRenderPassBeginInfo render_begin{};
        render_begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        render_begin.renderPass = render_pass;
        render_begin.framebuffer = framebuffers[image_index];
        render_begin.renderArea.extent = swapchain.extent;
        render_begin.clearValueCount = static_cast<std::uint32_t>(clear_values.size());
        render_begin.pClearValues = clear_values.data();
        vkCmdBeginRenderPass(command_buffer, &render_begin, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport viewport{};
        viewport.width = static_cast<float>(swapchain.extent.width);
        viewport.height = static_cast<float>(swapchain.extent.height);
        viewport.minDepth = 0.0F;
        viewport.maxDepth = 1.0F;
        VkRect2D scissor{};
        scissor.extent = swapchain.extent;
        vkCmdSetViewport(command_buffer, 0, 1, &viewport);
        vkCmdSetScissor(command_buffer, 0, 1, &scissor);
        vkCmdBindPipeline(command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, graphics_pipeline);
        vkCmdBindDescriptorSets(
            command_buffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            pipeline_layout,
            0,
            1,
            &material_descriptor_set,
            0,
            nullptr);
        RenderConstants constants{};
        constants.view_projection = CameraViewProjection(
            swapchain.extent.width,
            swapchain.extent.height,
            camera_state);
        vkCmdPushConstants(
            command_buffer,
            pipeline_layout,
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
            0,
            static_cast<std::uint32_t>(sizeof(constants)),
            &constants);
        constexpr VkDeviceSize vertex_offset = 0;
        for (const MeshHandle handle : visible_meshes) {
            const MeshSlot* slot = FindMeshSlot(handle);
            vkCmdBindVertexBuffers(command_buffer, 0, 1, &slot->mesh.vertex_buffer, &vertex_offset);
            vkCmdBindIndexBuffer(command_buffer, slot->mesh.index_buffer, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(command_buffer, slot->mesh.index_count, 1, 0, 0, 0);
        }
        vkCmdEndRenderPass(command_buffer);
        if (timestamp_query_pool != VK_NULL_HANDLE) {
            vkCmdWriteTimestamp(
                command_buffer,
                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                timestamp_query_pool,
                first_query + 1);
        }

        result = vkEndCommandBuffer(command_buffer);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkEndCommandBuffer", result);
        }

        constexpr VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.waitSemaphoreCount = 1;
        submit_info.pWaitSemaphores = &image_available[current_frame];
        submit_info.pWaitDstStageMask = &wait_stage;
        submit_info.commandBufferCount = 1;
        submit_info.pCommandBuffers = &command_buffer;
        submit_info.signalSemaphoreCount = 1;
        submit_info.pSignalSemaphores = &render_finished[image_index];
        result = vkQueueSubmit(graphics_queue, 1, &submit_info, in_flight[current_frame]);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkQueueSubmit", result);
        }
        if (timestamp_query_pool != VK_NULL_HANDLE) {
            timestamp_pending[current_frame] = true;
        }

        VkPresentInfoKHR present_info{};
        present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present_info.waitSemaphoreCount = 1;
        present_info.pWaitSemaphores = &render_finished[image_index];
        present_info.swapchainCount = 1;
        present_info.pSwapchains = &swapchain.swapchain;
        present_info.pImageIndices = &image_index;
        const VkResult present_result = vkQueuePresentKHR(present_queue, &present_info);
        current_frame = (current_frame + 1) % kFramesInFlight;

        if (present_result == VK_ERROR_OUT_OF_DATE_KHR ||
            present_result == VK_SUBOPTIMAL_KHR ||
            acquired_suboptimal) {
            return RecreateSwapchain(width, height);
        }
        if (present_result != VK_SUCCESS) {
            return VulkanFailure("vkQueuePresentKHR", present_result);
        }
        return core::Status::Ok();
    }

    void Shutdown() noexcept {
        if (device.device != VK_NULL_HANDLE) {
            (void)vkDeviceWaitIdle(device.device);
            if (timestamp_query_pool != VK_NULL_HANDLE) {
                vkDestroyQueryPool(device.device, timestamp_query_pool, nullptr);
                timestamp_query_pool = VK_NULL_HANDLE;
            }
        }
        timestamp_pending = {};
        if (device.device != VK_NULL_HANDLE && command_pool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(device.device, command_pool, nullptr);
            command_pool = VK_NULL_HANDLE;
            command_buffers = {};
        }
        DestroySwapchain();
        for (MeshSlot& slot : mesh_slots) {
            if (slot.alive) {
                DestroyGpuMesh(slot.mesh);
                slot.alive = false;
            }
        }
        mesh_slots.clear();
        free_mesh_slots.clear();
        if (pipeline_layout != VK_NULL_HANDLE && device.device != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(device.device, pipeline_layout, nullptr);
            pipeline_layout = VK_NULL_HANDLE;
        }
        DestroyMaterialResources();
        if (allocator != VK_NULL_HANDLE) {
            vmaDestroyAllocator(allocator);
            allocator = VK_NULL_HANDLE;
        }
        if (device.device != VK_NULL_HANDLE) {
            for (const VkSemaphore semaphore : image_available) {
                if (semaphore != VK_NULL_HANDLE) {
                    vkDestroySemaphore(device.device, semaphore, nullptr);
                }
            }
            for (const VkFence fence : in_flight) {
                if (fence != VK_NULL_HANDLE) {
                    vkDestroyFence(device.device, fence, nullptr);
                }
            }
        }
        image_available = {};
        render_finished.clear();
        in_flight = {};
        if (device.device != VK_NULL_HANDLE) {
            vkb::destroy_device(device);
            device = {};
        }
        if (surface != VK_NULL_HANDLE && instance.instance != VK_NULL_HANDLE) {
            vkb::destroy_surface(instance, surface);
            surface = VK_NULL_HANDLE;
        }
        if (instance.instance != VK_NULL_HANDLE) {
            vkb::destroy_instance(instance);
            instance = {};
        }
        window = nullptr;
        initialized = false;
    }
};

VulkanRenderer::VulkanRenderer() : impl_(std::make_unique<Impl>()) {}
VulkanRenderer::~VulkanRenderer() {
    if (impl_ != nullptr) {
        impl_->Shutdown();
    }
}

core::Status VulkanRenderer::Initialize(SDL_Window* window, GpuPreference gpu_preference) {
    if (impl_ == nullptr) {
        impl_ = std::make_unique<Impl>();
    }
    if (impl_->initialized) {
        return core::Status::Error(core::StatusCode::AlreadyInitialized, "Vulkan renderer is already initialized.");
    }
    if (window == nullptr) {
        return core::Status::Error(core::StatusCode::InvalidArgument, "Vulkan renderer requires an SDL window.");
    }

    const core::Status status = impl_->Initialize(window, gpu_preference);
    if (!status) {
        impl_->Shutdown();
    }
    return status;
}

core::Status VulkanRenderer::CreateMesh(const geometry::MeshData& mesh, MeshHandle& handle) {
    if (impl_ == nullptr) {
        handle = {};
        return core::Status::Error(core::StatusCode::RuntimeError, "Vulkan renderer has no implementation.");
    }
    return impl_->CreateMesh(mesh, handle);
}

core::Status VulkanRenderer::DestroyMesh(MeshHandle handle) {
    if (impl_ == nullptr) {
        return core::Status::Error(core::StatusCode::RuntimeError, "Vulkan renderer has no implementation.");
    }
    return impl_->DestroyMesh(handle);
}

core::Status VulkanRenderer::Render(
    std::span<const MeshHandle> visible_meshes,
    const CameraState& camera) {
    if (impl_ == nullptr) {
        return core::Status::Error(core::StatusCode::RuntimeError, "Vulkan renderer has no implementation.");
    }
    return impl_->Render(visible_meshes, camera);
}

bool VulkanRenderer::GpuTimestampsAvailable() const noexcept {
    return impl_ != nullptr && impl_->timestamp_query_pool != VK_NULL_HANDLE;
}

core::Status VulkanRenderer::FinalizeGpuTimings() {
    if (impl_ == nullptr) {
        return core::Status::Error(core::StatusCode::RuntimeError, "Vulkan renderer has no implementation.");
    }
    return impl_->FinalizeGpuTimings();
}

core::FrameTimingSnapshot VulkanRenderer::GpuTimingSnapshot() const noexcept {
    return impl_ != nullptr ? impl_->gpu_frame_profiler.Snapshot() : core::FrameTimingSnapshot{};
}

} // namespace voxelize::renderer
