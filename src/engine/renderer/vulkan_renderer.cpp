#include "renderer/vulkan_renderer.hpp"

#include "core/logger.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <VkBootstrap.h>
#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace voxelize::renderer {
namespace {

constexpr std::uint32_t kFramesInFlight = 2;

core::Status BootstrapFailure(std::string_view operation, const vkb::Error& error) {
    std::string message(operation);
    message += ": ";
    message += error.type.message();
    for (const std::string& reason : error.detailed_failure_reasons) {
        message += "\n  ";
        message += reason;
    }
    return core::Status::Error(core::StatusCode::InitializationFailed, message);
}

core::Status VulkanFailure(std::string_view operation, VkResult result) {
    std::string message(operation);
    message += " failed with VkResult ";
    message += std::to_string(static_cast<int>(result));
    return core::Status::Error(core::StatusCode::RuntimeError, message);
}

} // namespace

struct VulkanRenderer::Impl final {
    SDL_Window* window{};
    vkb::Instance instance;
    VkSurfaceKHR surface{VK_NULL_HANDLE};
    vkb::PhysicalDevice physical_device;
    vkb::Device device;
    vkb::Swapchain swapchain;
    VkQueue graphics_queue{VK_NULL_HANDLE};
    VkQueue present_queue{VK_NULL_HANDLE};
    VkRenderPass render_pass{VK_NULL_HANDLE};
    std::vector<VkImageView> image_views;
    std::vector<VkFramebuffer> framebuffers;
    VkCommandPool command_pool{VK_NULL_HANDLE};
    std::array<VkCommandBuffer, kFramesInFlight> command_buffers{};
    std::array<VkSemaphore, kFramesInFlight> image_available{};
    std::vector<VkSemaphore> render_finished;
    std::array<VkFence, kFramesInFlight> in_flight{};
    std::vector<VkFence> image_fences;
    std::uint32_t current_frame{};
    bool initialized{};

    [[nodiscard]] core::Status Initialize(SDL_Window* target_window) {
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

        auto physical_result = vkb::PhysicalDeviceSelector{instance, surface}
            .set_minimum_version(VK_API_VERSION_1_0)
            .select();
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

        VkAttachmentDescription color_attachment{};
        color_attachment.format = swapchain.image_format;
        color_attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color_attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color_attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        color_attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        color_attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

        VkAttachmentReference color_reference{};
        color_reference.attachment = 0;
        color_reference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color_reference;

        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass = 0;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

        VkRenderPassCreateInfo render_pass_info{};
        render_pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        render_pass_info.attachmentCount = 1;
        render_pass_info.pAttachments = &color_attachment;
        render_pass_info.subpassCount = 1;
        render_pass_info.pSubpasses = &subpass;
        render_pass_info.dependencyCount = 1;
        render_pass_info.pDependencies = &dependency;
        VkResult result = vkCreateRenderPass(device.device, &render_pass_info, nullptr, &render_pass);
        if (result != VK_SUCCESS) {
            return VulkanFailure("vkCreateRenderPass", result);
        }

        framebuffers.reserve(image_views.size());
        for (const VkImageView image_view : image_views) {
            VkFramebufferCreateInfo framebuffer_info{};
            framebuffer_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebuffer_info.renderPass = render_pass;
            framebuffer_info.attachmentCount = 1;
            framebuffer_info.pAttachments = &image_view;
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

    [[nodiscard]] core::Status Render() {
        if (!initialized) {
            return core::Status::Error(core::StatusCode::RuntimeError, "Vulkan renderer is not initialized.");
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

        VkClearValue clear_value{};
        clear_value.color.float32[0] = 0.035F;
        clear_value.color.float32[1] = 0.055F;
        clear_value.color.float32[2] = 0.085F;
        clear_value.color.float32[3] = 1.0F;
        VkRenderPassBeginInfo render_begin{};
        render_begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        render_begin.renderPass = render_pass;
        render_begin.framebuffer = framebuffers[image_index];
        render_begin.renderArea.extent = swapchain.extent;
        render_begin.clearValueCount = 1;
        render_begin.pClearValues = &clear_value;
        vkCmdBeginRenderPass(command_buffer, &render_begin, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdEndRenderPass(command_buffer);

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
        }
        if (device.device != VK_NULL_HANDLE && command_pool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(device.device, command_pool, nullptr);
            command_pool = VK_NULL_HANDLE;
            command_buffers = {};
        }
        DestroySwapchain();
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

core::Status VulkanRenderer::Initialize(SDL_Window* window) {
    if (impl_ == nullptr) {
        impl_ = std::make_unique<Impl>();
    }
    if (impl_->initialized) {
        return core::Status::Error(core::StatusCode::AlreadyInitialized, "Vulkan renderer is already initialized.");
    }
    if (window == nullptr) {
        return core::Status::Error(core::StatusCode::InvalidArgument, "Vulkan renderer requires an SDL window.");
    }

    const core::Status status = impl_->Initialize(window);
    if (!status) {
        impl_->Shutdown();
    }
    return status;
}

core::Status VulkanRenderer::Render() {
    if (impl_ == nullptr) {
        return core::Status::Error(core::StatusCode::RuntimeError, "Vulkan renderer has no implementation.");
    }
    return impl_->Render();
}

} // namespace voxelize::renderer
