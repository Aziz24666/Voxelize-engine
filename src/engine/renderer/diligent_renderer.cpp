#include "renderer/diligent_renderer.hpp"

#include "core/logger.hpp"

#include <SDL3/SDL.h>

#include <Graphics/GraphicsEngine/interface/Buffer.h>
#include <Graphics/GraphicsEngine/interface/DeviceContext.h>
#include <Graphics/GraphicsEngine/interface/InputLayout.h>
#include <Graphics/GraphicsEngine/interface/PipelineState.h>
#include <Graphics/GraphicsEngine/interface/Query.h>
#include <Graphics/GraphicsEngine/interface/RenderDevice.h>
#include <Graphics/GraphicsEngine/interface/Shader.h>
#include <Graphics/GraphicsEngine/interface/SwapChain.h>
#include <Graphics/GraphicsEngine/interface/Texture.h>
#if defined(_WIN32)
#include <Graphics/GraphicsEngineD3D12/interface/EngineFactoryD3D12.h>
#else
#include <Graphics/GraphicsEngineVulkan/interface/EngineFactoryVk.h>
#endif
#include <Platforms/interface/NativeWindow.h>
#include <Common/interface/RefCntAutoPtr.hpp>
#include <PostProcess/Bloom/interface/Bloom.hpp>
#include <PostProcess/Common/interface/PostFXContext.hpp>

namespace Diligent::HLSL {
#include <Shaders/Common/public/ShaderDefinitions.fxh>
#include <Shaders/Common/public/BasicStructures.fxh>
#include <Shaders/PostProcess/Bloom/public/BloomStructures.fxh>
} // namespace Diligent::HLSL

#if defined(_WIN32)
#include <SDL3/SDL_video.h>
#elif defined(__linux__)
#include <X11/Xlib-xcb.h>
#include <xcb/xcb.h>
#endif

#if defined(Status)
#undef Status
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace voxelize::renderer {
namespace {

using Matrix4 = std::array<float, 16>;
using Vector3 = std::array<float, 3>;
using Vertex = geometry::MeshVertex;

struct SceneConstants final {
    Matrix4 view_projection{};
    std::array<float, 4> light_direction{-0.4082483F, 0.8164966F, 0.4082483F, 0.0F};
    std::array<float, 4> camera_position{};
    Matrix4 light_view_projection{};
};

struct ShadowConstants final {
    Matrix4 light_view_projection{};
};

float Dot(const Vector3& left, const Vector3& right) noexcept {
    return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
}

Vector3 Normalize(const Vector3& value) noexcept {
    const float length = std::sqrt(Dot(value, value));
    if (length <= 1.0e-8F) {
        return {0.0F, 0.0F, 0.0F};
    }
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
                result[column * 4 + row] += left[index * 4 + row] * right[column * 4 + index];
            }
        }
    }
    return result;
}

Matrix4 CameraViewProjection(
    std::uint32_t width,
    std::uint32_t height,
    const CameraState& camera) noexcept {
    constexpr float near_plane = 0.1F;
    constexpr float far_plane = 250.0F;
    constexpr float field_of_view = 1.0471975512F;

    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const float focal_length = 1.0F / std::tan(field_of_view * 0.5F);
    Matrix4 projection{};
    projection[0] = focal_length / aspect;
    projection[5] = -focal_length;
    projection[10] = far_plane / (near_plane - far_plane);
    projection[11] = -1.0F;
    projection[14] = (near_plane * far_plane) / (near_plane - far_plane);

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

Matrix4 DirectionalShadowViewProjection() noexcept {
    constexpr Vector3 target{48.0F, 3.0F, 48.0F};
    constexpr Vector3 light_direction{-0.4082483F, 0.8164966F, 0.4082483F};
    constexpr Vector3 world_up{0.0F, 1.0F, 0.0F};
    constexpr float light_distance = 160.0F;
    constexpr float half_extent = 72.0F;
    constexpr float near_plane = 0.1F;
    constexpr float far_plane = 320.0F;

    const Vector3 eye{
        target[0] + light_direction[0] * light_distance,
        target[1] + light_direction[1] * light_distance,
        target[2] + light_direction[2] * light_distance,
    };
    const Vector3 forward = Normalize({
        -light_direction[0], -light_direction[1], -light_direction[2]});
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

    Matrix4 projection{};
    projection[0] = 1.0F / half_extent;
    projection[5] = -1.0F / half_extent;
    projection[10] = 1.0F / (near_plane - far_plane);
    projection[14] = near_plane / (near_plane - far_plane);
    projection[15] = 1.0F;
    return Multiply(projection, view);
}

std::uint64_t AllocateRendererIdentifier() noexcept {
    static std::atomic<std::uint64_t> next_identifier{1};
    const std::uint64_t value = next_identifier.fetch_add(1, std::memory_order_relaxed);
    return value == 0 || value == UINT64_MAX ? 0 : value;
}

core::Status InitFailure(std::string message) {
    return core::Status::Error(core::StatusCode::InitializationFailed, std::move(message));
}

constexpr char kVertexShader[] = R"(
cbuffer SceneConstants
{
    float4x4 ViewProjection;
    float4 LightDirection;
    float4 CameraPosition;
    float4x4 LightViewProjection;
};

struct VSInput
{
    float3 Position   : ATTRIB0;
    float3 Color       : ATTRIB1;
    float3 Normal      : ATTRIB2;
    float2 UV           : ATTRIB3;
    uint MaterialId     : ATTRIB4;
};

struct PSInput
{
    float4 Position    : SV_POSITION;
    float3 WorldPosition : POSITION0;
    float4 ShadowPosition : TEXCOORD0;
    float3 Color        : COLOR0;
    float3 Normal       : NORMAL0;
    nointerpolation uint MaterialId : MATERIAL0;
};

void main(in VSInput Input, out PSInput Output)
{
    Output.Position = mul(ViewProjection, float4(Input.Position, 1.0));
    Output.WorldPosition = Input.Position;
    Output.ShadowPosition = mul(LightViewProjection, float4(Input.Position, 1.0));
    Output.Color = Input.Color;
    Output.Normal = Input.Normal;
    Output.MaterialId = Input.MaterialId;
}
)";

constexpr char kPixelShader[] = R"(
cbuffer SceneConstants
{
    float4x4 ViewProjection;
    float4 LightDirection;
    float4 CameraPosition;
    float4x4 LightViewProjection;
};

Texture2D<float> ShadowMap;

struct PSInput
{
    float4 Position    : SV_POSITION;
    float3 WorldPosition : POSITION0;
    float4 ShadowPosition : TEXCOORD0;
    float3 Color        : COLOR0;
    float3 Normal       : NORMAL0;
    nointerpolation uint MaterialId : MATERIAL0;
};

float3 FresnelSchlick(float cosine, float3 f0)
{
    return f0 + (1.0 - f0) * pow(1.0 - saturate(cosine), 5.0);
}

float DistributionGGX(float nDotH, float roughness)
{
    float alpha = roughness * roughness;
    float alphaSquared = alpha * alpha;
    float denominator = nDotH * nDotH * (alphaSquared - 1.0) + 1.0;
    return alphaSquared / max(3.14159265 * denominator * denominator, 1.0e-5);
}

float GeometrySchlickGGX(float nDotV, float roughness)
{
    float k = (roughness + 1.0) * (roughness + 1.0) * 0.125;
    return nDotV / max(nDotV * (1.0 - k) + k, 1.0e-5);
}

float ShadowVisibility(float4 shadowPosition)
{
    if (shadowPosition.w <= 0.0)
        return 1.0;

    float3 lightNdc = shadowPosition.xyz / shadowPosition.w;
    float2 shadowUv = float2(lightNdc.x * 0.5 + 0.5, 0.5 - lightNdc.y * 0.5);
    if (any(shadowUv < 0.0) || any(shadowUv > 1.0) || lightNdc.z < 0.0 || lightNdc.z > 1.0)
        return 1.0;

    int2 texel = int2(shadowUv * 1024.0);
    float visibility = 0.0;
    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            int2 sampleTexel = clamp(texel + int2(x, y), int2(0, 0), int2(1023, 1023));
            float blockerDepth = ShadowMap.Load(int3(sampleTexel, 0));
            visibility += lightNdc.z - 0.0012 <= blockerDepth ? 1.0 : 0.0;
        }
    }
    return lerp(0.28, 1.0, visibility / 9.0);
}

float4 main(in PSInput Input) : SV_TARGET
{
    float3 baseColor = Input.Color;
    float roughness = 0.82;
    float metallic = 0.0;
    if (Input.MaterialId == 0)      { baseColor *= float3(0.30, 0.72, 0.25); roughness = 0.9; }
    else if (Input.MaterialId == 1) { baseColor *= float3(0.56, 0.43, 0.28); roughness = 0.94; }
    else if (Input.MaterialId == 2) { baseColor *= float3(0.48, 0.31, 0.20); roughness = 0.88; }
    else if (Input.MaterialId == 3) { baseColor *= float3(0.55, 0.57, 0.61); roughness = 0.78; }
    else if (Input.MaterialId == 4) { roughness = 0.32; metallic = 0.12; }

    float3 normal = normalize(Input.Normal);
    float3 light = normalize(LightDirection.xyz);
    float3 view = normalize(CameraPosition.xyz - Input.WorldPosition);
    float3 halfVector = normalize(light + view);
    float nDotL = saturate(dot(normal, light));
    float nDotV = max(saturate(dot(normal, view)), 1.0e-4);
    float nDotH = saturate(dot(normal, halfVector));
    float hDotV = saturate(dot(halfVector, view));

    float3 f0 = lerp(float3(0.04, 0.04, 0.04), baseColor, metallic);
    float3 fresnel = FresnelSchlick(hDotV, f0);
    float distribution = DistributionGGX(nDotH, roughness);
    float geometry = GeometrySchlickGGX(nDotV, roughness) * GeometrySchlickGGX(nDotL, roughness);
    float3 specular = distribution * geometry * fresnel / max(4.0 * nDotV * nDotL, 1.0e-4);
    float3 diffuseWeight = (1.0 - fresnel) * (1.0 - metallic);
    float shadow = ShadowVisibility(Input.ShadowPosition);
    float3 directLight = (diffuseWeight * baseColor / 3.14159265 + specular) * nDotL * 3.0 * shadow;
    float3 ambient = baseColor * (0.10 * (1.0 - metallic));
    float emissive = Input.MaterialId == 4 ? 1.1 : 0.0;
    return float4(directLight + ambient + emissive, 1.0);
}
)";

constexpr char kShadowVertexShader[] = R"(
cbuffer ShadowConstants
{
    float4x4 LightViewProjection;
};

struct VSInput
{
    float3 Position : ATTRIB0;
};

void main(in VSInput Input, out float4 Position : SV_POSITION)
{
    Position = mul(LightViewProjection, float4(Input.Position, 1.0));
}
)";

constexpr char kShadowPixelShader[] = R"(
void main() {}
)";

constexpr char kCompositeVertexShader[] = R"(
struct VSOutput
{
    float4 Position : SV_POSITION;
};

void main(uint VertexId : SV_VertexID, out VSOutput Output)
{
    float2 position = float2((VertexId << 1) & 2, VertexId & 2);
    Output.Position = float4(position * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
)";

constexpr char kCompositePixelShader[] = R"(
Texture2D<float4> SceneColor;
Texture2D<float4> BloomColor;

float4 main(float4 Position : SV_POSITION) : SV_TARGET
{
    int2 pixel = int2(Position.xy);
    float3 hdrColor = SceneColor.Load(int3(pixel, 0)).rgb + BloomColor.Load(int3(pixel, 0)).rgb;
    float3 mappedColor = hdrColor / (1.0 + hdrColor);
    return float4(pow(saturate(mappedColor), 1.0 / 2.2), 1.0);
}
)";

} // namespace

struct DiligentRenderer::Impl final {
    static constexpr std::size_t kGpuTimingFrames = 2;
    static constexpr std::uint32_t kShadowMapResolution = 1024;
    struct MeshSlot final {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> vertices;
        Diligent::RefCntAutoPtr<Diligent::IBuffer> indices;
        std::uint32_t index_count{};
        std::uint32_t generation{1};
        bool alive{};
    };

    std::uint64_t renderer_identifier{};
    SDL_Window* window{};
#if defined(_WIN32)
    Diligent::IEngineFactoryD3D12* factory{};
#else
    Diligent::IEngineFactoryVk* factory{};
#endif
    Diligent::RefCntAutoPtr<Diligent::IRenderDevice> device;
    Diligent::RefCntAutoPtr<Diligent::IDeviceContext> context;
    std::array<Diligent::RefCntAutoPtr<Diligent::IQuery>, kGpuTimingFrames> gpu_queries;
    std::array<bool, kGpuTimingFrames> gpu_query_pending{};
    core::FrameProfiler gpu_frame_profiler;
    std::size_t gpu_timing_slot{};
    bool gpu_timing_recording{};
    Diligent::RefCntAutoPtr<Diligent::ISwapChain> swapchain;
    Diligent::RefCntAutoPtr<Diligent::ITexture> scene_color;
    Diligent::RefCntAutoPtr<Diligent::ITexture> scene_depth;
    Diligent::RefCntAutoPtr<Diligent::ITexture> motion_vectors;
    Diligent::RefCntAutoPtr<Diligent::ITexture> shadow_map;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> composite_pipeline;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> composite_resources;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pipeline;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> scene_resources;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> shadow_pipeline;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> shadow_resources;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> constants;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> shadow_constants;
    std::unique_ptr<Diligent::PostFXContext> postfx_context;
    std::unique_ptr<Diligent::Bloom> bloom;
    Diligent::HLSL::BloomAttribs bloom_settings{};
    std::vector<MeshSlot> meshes;
    std::vector<std::uint32_t> free_meshes;
    std::uint32_t width{};
    std::uint32_t height{};
    std::uint32_t frame_index{};
    bool initialized{};

    [[nodiscard]] core::Status CollectGpuTiming(std::size_t slot) {
        if (!gpu_query_pending[slot]) {
            return core::Status::Ok();
        }
        Diligent::QueryDataDuration data{};
        if (gpu_queries[slot]->GetData(&data, sizeof(data)) && data.Frequency != 0) {
            gpu_frame_profiler.RecordFrame(static_cast<double>(data.Duration) / static_cast<double>(data.Frequency));
            gpu_query_pending[slot] = false;
        }
        return core::Status::Ok();
    }

    [[nodiscard]] MeshSlot* FindMesh(MeshHandle handle) noexcept {
        if (!handle.IsValid() || handle.renderer_identifier != renderer_identifier ||
            handle.index >= meshes.size()) {
            return nullptr;
        }
        MeshSlot& slot = meshes[handle.index];
        return slot.alive && slot.generation == handle.generation ? &slot : nullptr;
    }

    [[nodiscard]] bool CreateShadowMap() {
        using namespace Diligent;
        TextureDesc shadow_map_desc;
        shadow_map_desc.Name = "Voxelize Diligent directional shadow map";
        shadow_map_desc.Type = RESOURCE_DIM_TEX_2D;
        shadow_map_desc.Width = kShadowMapResolution;
        shadow_map_desc.Height = kShadowMapResolution;
        shadow_map_desc.Format = TEX_FORMAT_D32_FLOAT;
        shadow_map_desc.BindFlags = BIND_DEPTH_STENCIL | BIND_SHADER_RESOURCE;
        device->CreateTexture(shadow_map_desc, nullptr, &shadow_map);
        return shadow_map != nullptr &&
            shadow_map->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL) != nullptr &&
            shadow_map->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) != nullptr;
    }

    [[nodiscard]] core::Status CreatePipeline() {
        using namespace Diligent;

        ShaderCreateInfo shader_info;
        shader_info.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        shader_info.Desc.UseCombinedTextureSamplers = true;

        RefCntAutoPtr<IShader> vertex_shader;
        shader_info.Desc.ShaderType = SHADER_TYPE_VERTEX;
        shader_info.Desc.Name = "Voxelize Diligent vertex shader";
        shader_info.EntryPoint = "main";
        shader_info.Source = kVertexShader;
        device->CreateShader(shader_info, &vertex_shader);
        if (!vertex_shader) {
            return InitFailure("Diligent could not create the voxel vertex shader.");
        }

        RefCntAutoPtr<IShader> pixel_shader;
        shader_info.Desc.ShaderType = SHADER_TYPE_PIXEL;
        shader_info.Desc.Name = "Voxelize Diligent pixel shader";
        shader_info.Source = kPixelShader;
        device->CreateShader(shader_info, &pixel_shader);
        if (!pixel_shader) {
            return InitFailure("Diligent could not create the voxel pixel shader.");
        }

        GraphicsPipelineStateCreateInfo pipeline_info;
        pipeline_info.PSODesc.Name = "Voxelize Diligent voxel pipeline";
        pipeline_info.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
        pipeline_info.GraphicsPipeline.NumRenderTargets = 1;
        // The voxel pass targets the HDR scene texture and its D32 depth target.
        pipeline_info.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_RGBA16_FLOAT;
        pipeline_info.GraphicsPipeline.DSVFormat = TEX_FORMAT_D32_FLOAT;
        pipeline_info.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        pipeline_info.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_BACK;
        pipeline_info.GraphicsPipeline.DepthStencilDesc.DepthEnable = True;
        pipeline_info.pVS = vertex_shader;
        pipeline_info.pPS = pixel_shader;

        std::array<LayoutElement, 5> layout{
            LayoutElement{
                0, 0, 3, VT_FLOAT32, False,
                static_cast<Uint32>(offsetof(Vertex, position)),
                static_cast<Uint32>(sizeof(Vertex))},
            LayoutElement{
                1, 0, 3, VT_FLOAT32, False,
                static_cast<Uint32>(offsetof(Vertex, color)),
                static_cast<Uint32>(sizeof(Vertex))},
            LayoutElement{
                2, 0, 3, VT_FLOAT32, False,
                static_cast<Uint32>(offsetof(Vertex, normal)),
                static_cast<Uint32>(sizeof(Vertex))},
            LayoutElement{
                3, 0, 2, VT_FLOAT32, False,
                static_cast<Uint32>(offsetof(Vertex, uv)),
                static_cast<Uint32>(sizeof(Vertex))},
            LayoutElement{
                4, 0, 1, VT_UINT32, False,
                static_cast<Uint32>(offsetof(Vertex, material_id)),
                static_cast<Uint32>(sizeof(Vertex))},
        };
        pipeline_info.GraphicsPipeline.InputLayout.LayoutElements = layout.data();
        pipeline_info.GraphicsPipeline.InputLayout.NumElements = static_cast<Uint32>(layout.size());

        std::array<ShaderResourceVariableDesc, 3> variables{
            ShaderResourceVariableDesc{
                SHADER_TYPE_VERTEX,
                "SceneConstants",
                SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
            ShaderResourceVariableDesc{
                SHADER_TYPE_PIXEL,
                "SceneConstants",
                SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
            ShaderResourceVariableDesc{
                SHADER_TYPE_PIXEL,
                "ShadowMap",
                SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        };
        pipeline_info.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_STATIC;
        pipeline_info.PSODesc.ResourceLayout.Variables = variables.data();
        pipeline_info.PSODesc.ResourceLayout.NumVariables = static_cast<Uint32>(variables.size());

        device->CreateGraphicsPipelineState(pipeline_info, &pipeline);
        if (!pipeline) {
            return InitFailure("Diligent could not create the voxel graphics pipeline.");
        }

        BufferDesc constants_desc{
            "Voxelize Diligent scene constants",
            sizeof(SceneConstants),
            BIND_UNIFORM_BUFFER,
            USAGE_DYNAMIC,
            CPU_ACCESS_WRITE};
        device->CreateBuffer(constants_desc, nullptr, &constants);
        if (!constants) {
            return InitFailure("Diligent could not create the scene constant buffer.");
        }
        pipeline->CreateShaderResourceBinding(&scene_resources, true);
        if (!scene_resources) {
            return InitFailure("Diligent could not create the voxel scene resource binding.");
        }
        IShaderResourceVariable* constants_variable =
            scene_resources->GetVariableByName(SHADER_TYPE_VERTEX, "SceneConstants");
        if (constants_variable == nullptr) {
            return InitFailure("Diligent did not expose the vertex scene constant buffer binding.");
        }
        constants_variable->Set(constants);
        IShaderResourceVariable* pixel_constants_variable =
            scene_resources->GetVariableByName(SHADER_TYPE_PIXEL, "SceneConstants");
        if (pixel_constants_variable == nullptr) {
            return InitFailure("Diligent did not expose the pixel shader constant buffer binding.");
        }
        pixel_constants_variable->Set(constants);
        IShaderResourceVariable* shadow_map_variable =
            scene_resources->GetVariableByName(SHADER_TYPE_PIXEL, "ShadowMap");
        if (shadow_map_variable == nullptr) {
            return InitFailure("Diligent did not expose the pixel shadow map binding.");
        }
        shadow_map_variable->Set(shadow_map->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));

        RefCntAutoPtr<IShader> shadow_vertex_shader;
        shader_info.Desc.ShaderType = SHADER_TYPE_VERTEX;
        shader_info.Desc.Name = "Voxelize Diligent shadow vertex shader";
        shader_info.Source = kShadowVertexShader;
        device->CreateShader(shader_info, &shadow_vertex_shader);
        if (!shadow_vertex_shader) {
            return InitFailure("Diligent could not create the shadow vertex shader.");
        }
        RefCntAutoPtr<IShader> shadow_pixel_shader;
        shader_info.Desc.ShaderType = SHADER_TYPE_PIXEL;
        shader_info.Desc.Name = "Voxelize Diligent shadow pixel shader";
        shader_info.Source = kShadowPixelShader;
        device->CreateShader(shader_info, &shadow_pixel_shader);
        if (!shadow_pixel_shader) {
            return InitFailure("Diligent could not create the shadow pixel shader.");
        }

        GraphicsPipelineStateCreateInfo shadow_pipeline_info;
        shadow_pipeline_info.PSODesc.Name = "Voxelize Diligent directional shadow pipeline";
        shadow_pipeline_info.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
        shadow_pipeline_info.GraphicsPipeline.NumRenderTargets = 0;
        shadow_pipeline_info.GraphicsPipeline.DSVFormat = TEX_FORMAT_D32_FLOAT;
        shadow_pipeline_info.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        shadow_pipeline_info.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
        shadow_pipeline_info.GraphicsPipeline.DepthStencilDesc.DepthEnable = True;
        shadow_pipeline_info.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = True;
        shadow_pipeline_info.GraphicsPipeline.DepthStencilDesc.DepthFunc = COMPARISON_FUNC_LESS;
        shadow_pipeline_info.pVS = shadow_vertex_shader;
        shadow_pipeline_info.pPS = shadow_pixel_shader;
        const LayoutElement shadow_position_layout{
            0, 0, 3, VT_FLOAT32, False,
            static_cast<Uint32>(offsetof(Vertex, position)),
            static_cast<Uint32>(sizeof(Vertex))};
        shadow_pipeline_info.GraphicsPipeline.InputLayout.LayoutElements = &shadow_position_layout;
        shadow_pipeline_info.GraphicsPipeline.InputLayout.NumElements = 1;
        const ShaderResourceVariableDesc shadow_constants_variable{
            SHADER_TYPE_VERTEX,
            "ShadowConstants",
            SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE};
        shadow_pipeline_info.PSODesc.ResourceLayout.DefaultVariableType =
            SHADER_RESOURCE_VARIABLE_TYPE_STATIC;
        shadow_pipeline_info.PSODesc.ResourceLayout.Variables = &shadow_constants_variable;
        shadow_pipeline_info.PSODesc.ResourceLayout.NumVariables = 1;
        device->CreateGraphicsPipelineState(shadow_pipeline_info, &shadow_pipeline);
        if (!shadow_pipeline) {
            return InitFailure("Diligent could not create the directional shadow pipeline.");
        }

        BufferDesc shadow_constants_desc{
            "Voxelize Diligent shadow constants",
            sizeof(ShadowConstants),
            BIND_UNIFORM_BUFFER,
            USAGE_DYNAMIC,
            CPU_ACCESS_WRITE};
        device->CreateBuffer(shadow_constants_desc, nullptr, &shadow_constants);
        if (!shadow_constants) {
            return InitFailure("Diligent could not create the shadow constant buffer.");
        }
        shadow_pipeline->CreateShaderResourceBinding(&shadow_resources, true);
        if (!shadow_resources) {
            return InitFailure("Diligent could not create the shadow resource binding.");
        }
        IShaderResourceVariable* shadow_constants_binding =
            shadow_resources->GetVariableByName(SHADER_TYPE_VERTEX, "ShadowConstants");
        if (shadow_constants_binding == nullptr) {
            return InitFailure("Diligent did not expose the shadow constants binding.");
        }
        shadow_constants_binding->Set(shadow_constants);

        RefCntAutoPtr<IShader> composite_vertex_shader;
        shader_info.Desc.ShaderType = SHADER_TYPE_VERTEX;
        shader_info.Desc.Name = "Voxelize Diligent composite vertex shader";
        shader_info.Source = kCompositeVertexShader;
        device->CreateShader(shader_info, &composite_vertex_shader);
        if (!composite_vertex_shader) {
            return InitFailure("Diligent could not create the post-process vertex shader.");
        }

        RefCntAutoPtr<IShader> composite_pixel_shader;
        shader_info.Desc.ShaderType = SHADER_TYPE_PIXEL;
        shader_info.Desc.Name = "Voxelize Diligent composite pixel shader";
        shader_info.Source = kCompositePixelShader;
        device->CreateShader(shader_info, &composite_pixel_shader);
        if (!composite_pixel_shader) {
            return InitFailure("Diligent could not create the post-process pixel shader.");
        }

        GraphicsPipelineStateCreateInfo composite_info;
        composite_info.PSODesc.Name = "Voxelize Diligent HDR and bloom composite";
        composite_info.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
        composite_info.GraphicsPipeline.NumRenderTargets = 1;
        composite_info.GraphicsPipeline.RTVFormats[0] = swapchain->GetDesc().ColorBufferFormat;
        composite_info.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        composite_info.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
        composite_info.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
        composite_info.pVS = composite_vertex_shader;
        composite_info.pPS = composite_pixel_shader;
        const std::array<ShaderResourceVariableDesc, 2> composite_variables{
            ShaderResourceVariableDesc{
                SHADER_TYPE_PIXEL,
                "SceneColor",
                SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
            ShaderResourceVariableDesc{
                SHADER_TYPE_PIXEL,
                "BloomColor",
                SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        };
        composite_info.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
        composite_info.PSODesc.ResourceLayout.Variables = composite_variables.data();
        composite_info.PSODesc.ResourceLayout.NumVariables = static_cast<Uint32>(composite_variables.size());
        device->CreateGraphicsPipelineState(composite_info, &composite_pipeline);
        if (!composite_pipeline) {
            return InitFailure("Diligent could not create the HDR and bloom composite pipeline.");
        }
        composite_pipeline->CreateShaderResourceBinding(&composite_resources, true);
        if (!composite_resources) {
            return InitFailure("Diligent could not create the composite shader resource binding.");
        }

        postfx_context = std::make_unique<PostFXContext>(device, PostFXContext::CreateInfo{});
        bloom = std::make_unique<Bloom>(device, Bloom::CreateInfo{});
        bloom_settings.Intensity = 0.18F;
        bloom_settings.Threshold = 1.0F;
        bloom_settings.Radius = 0.7F;
        return core::Status::Ok();
    }

    [[nodiscard]] bool CreateSceneColorTarget() {
        using namespace Diligent;
        scene_color.Release();
        scene_depth.Release();
        motion_vectors.Release();
        TextureDesc scene_color_desc;
        scene_color_desc.Name = "Voxelize Diligent HDR scene color";
        scene_color_desc.Type = RESOURCE_DIM_TEX_2D;
        scene_color_desc.Width = width;
        scene_color_desc.Height = height;
        scene_color_desc.Format = TEX_FORMAT_RGBA16_FLOAT;
        scene_color_desc.BindFlags = BIND_RENDER_TARGET | BIND_SHADER_RESOURCE;
        device->CreateTexture(scene_color_desc, nullptr, &scene_color);
        if (!scene_color) {
            return false;
        }

        TextureDesc scene_depth_desc;
        scene_depth_desc.Name = "Voxelize Diligent scene depth";
        scene_depth_desc.Type = RESOURCE_DIM_TEX_2D;
        scene_depth_desc.Width = width;
        scene_depth_desc.Height = height;
        scene_depth_desc.Format = TEX_FORMAT_D32_FLOAT;
        scene_depth_desc.BindFlags = BIND_DEPTH_STENCIL | BIND_SHADER_RESOURCE;
        device->CreateTexture(scene_depth_desc, nullptr, &scene_depth);
        if (!scene_depth) {
            return false;
        }

        TextureDesc motion_vectors_desc;
        motion_vectors_desc.Name = "Voxelize Diligent zero motion vectors";
        motion_vectors_desc.Type = RESOURCE_DIM_TEX_2D;
        motion_vectors_desc.Width = width;
        motion_vectors_desc.Height = height;
        motion_vectors_desc.Format = TEX_FORMAT_RG16_FLOAT;
        motion_vectors_desc.BindFlags = BIND_RENDER_TARGET | BIND_SHADER_RESOURCE;
        device->CreateTexture(motion_vectors_desc, nullptr, &motion_vectors);
        return motion_vectors != nullptr;
    }

    [[nodiscard]] core::Status Initialize(SDL_Window* target_window, GpuPreference preference) {
        using namespace Diligent;
        renderer_identifier = AllocateRendererIdentifier();
        if (renderer_identifier == 0) {
            return InitFailure("No renderer resource identifiers remain.");
        }
        if (target_window == nullptr) {
            return InitFailure("Diligent renderer requires an SDL window.");
        }
        window = target_window;
#if defined(_WIN32)
        factory = GetEngineFactoryD3D12();
#else
        factory = GetEngineFactoryVk();
#endif
        if (factory == nullptr) {
#if defined(_WIN32)
            return InitFailure("Diligent Direct3D 12 factory is unavailable.");
#else
            return InitFailure("Diligent Vulkan factory is unavailable.");
#endif
        }
#if defined(_WIN32)
        if (!factory->LoadD3D12()) {
            return InitFailure("Diligent could not load the Direct3D 12 runtime.");
        }
#endif

        Uint32 adapter_count = 0;
        factory->EnumerateAdapters({}, adapter_count, nullptr);
        std::vector<GraphicsAdapterInfo> adapters(adapter_count);
        if (adapter_count > 0) {
            factory->EnumerateAdapters({}, adapter_count, adapters.data());
        }

        Uint32 selected_adapter = DEFAULT_ADAPTER_ID;
        const ADAPTER_TYPE requested_type = preference == GpuPreference::Integrated
            ? ADAPTER_TYPE_INTEGRATED
            : (preference == GpuPreference::Discrete ? ADAPTER_TYPE_DISCRETE : ADAPTER_TYPE_UNKNOWN);
        if (requested_type != ADAPTER_TYPE_UNKNOWN) {
            selected_adapter = adapter_count;
            for (Uint32 index = 0; index < adapter_count; ++index) {
                if (adapters[index].Type == requested_type) {
                    selected_adapter = index;
                    break;
                }
            }
            if (selected_adapter == adapter_count) {
                return InitFailure("Diligent did not find a GPU matching the requested adapter type.");
            }
        } else if (adapter_count > 0) {
            selected_adapter = 0;
        }

#if defined(_WIN32)
        EngineD3D12CreateInfo engine_info;
        engine_info.GraphicsAPIVersion = {11, 0};
#else
        EngineVkCreateInfo engine_info;
        engine_info.DeviceLocalMemoryReserveSize = 0;
        engine_info.HostVisibleMemoryReserveSize = 0;
        engine_info.DynamicHeapSize = 8U << 20U;
#endif
        engine_info.AdapterId = selected_adapter;
#if defined(_WIN32)
        factory->CreateDeviceAndContextsD3D12(engine_info, &device, &context);
#else
        factory->CreateDeviceAndContextsVk(engine_info, &device, &context);
#endif
        if (!device || !context) {
#if defined(_WIN32)
            return InitFailure("Diligent could not create a Direct3D 12 device and immediate context.");
#else
            return InitFailure("Diligent could not create a Vulkan device and immediate context.");
#endif
        }

        int drawable_width = 0;
        int drawable_height = 0;
        if (!SDL_GetWindowSizeInPixels(window, &drawable_width, &drawable_height) ||
            drawable_width <= 0 || drawable_height <= 0) {
            return InitFailure("Diligent window has no drawable pixel extent.");
        }
        SwapChainDesc swapchain_desc;
        swapchain_desc.Width = static_cast<Uint32>(drawable_width);
        swapchain_desc.Height = static_cast<Uint32>(drawable_height);
        width = swapchain_desc.Width;
        height = swapchain_desc.Height;

        NativeWindow native_window{};
        const SDL_PropertiesID properties = SDL_GetWindowProperties(window);
#if defined(_WIN32)
        native_window.hWnd = SDL_GetPointerProperty(
            properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
        if (native_window.hWnd == nullptr) {
            return InitFailure("SDL did not provide a Win32 window handle to Diligent.");
        }
#elif defined(__linux__)
        void* display = SDL_GetPointerProperty(
            properties, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
        const Sint64 window_id = SDL_GetNumberProperty(
            properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
        if (display == nullptr || window_id == 0) {
            return InitFailure("SDL did not provide an X11 window to Diligent.");
        }
        xcb_connection_t* connection = XGetXCBConnection(static_cast<Display*>(display));
        if (connection == nullptr || xcb_connection_has_error(connection) != 0) {
            return InitFailure("Diligent could not obtain SDL's XCB connection.");
        }
        native_window.WindowId = static_cast<Uint32>(window_id);
        native_window.pDisplay = display;
        native_window.pXCBConnection = connection;
#else
        return InitFailure("The Diligent renderer is not supported on this platform.");
#endif

#if defined(_WIN32)
        factory->CreateSwapChainD3D12(
            device, context, swapchain_desc, FullScreenModeDesc{}, native_window, &swapchain);
#else
        factory->CreateSwapChainVk(device, context, swapchain_desc, native_window, &swapchain);
#endif
        if (!swapchain) {
#if defined(_WIN32)
            return InitFailure("Diligent could not create a Direct3D 12 swapchain for the SDL window.");
#else
            return InitFailure("Diligent could not create a Vulkan swapchain for the SDL window.");
#endif
        }
        if (!CreateShadowMap()) {
            return InitFailure("Diligent could not create the directional shadow map.");
        }
        const core::Status pipeline_status = CreatePipeline();
        if (!pipeline_status) {
            return pipeline_status;
        }
        for (std::size_t slot = 0; slot < kGpuTimingFrames; ++slot) {
            QueryDesc query_desc;
            query_desc.Type = QUERY_TYPE_DURATION;
            query_desc.Name = "Voxelize GPU frame duration";
            device->CreateQuery(query_desc, &gpu_queries[slot]);
            if (!gpu_queries[slot]) {
                for (auto& query : gpu_queries) {
                    query.Release();
                }
                core::Log(core::LogLevel::Info, "Diligent GPU duration queries are unavailable.");
                break;
            }
        }
        initialized = true;

#if defined(_WIN32)
        std::string message = "Diligent Direct3D 12 adapter: ";
#else
        std::string message = "Diligent adapter: ";
#endif
        message += adapter_count > selected_adapter
            ? adapters[selected_adapter].Description
            : "default adapter";
        core::Log(core::LogLevel::Info, message);
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status CreateMesh(const geometry::MeshData& mesh, MeshHandle& handle) {
        using namespace Diligent;
        handle = {};
        if (!initialized) {
            return core::Status::Error(core::StatusCode::RuntimeError, "Diligent renderer is not initialized.");
        }
        if (!geometry::IsValidTriangleMesh(mesh)) {
            return core::Status::Error(core::StatusCode::InvalidArgument, "Diligent mesh data is invalid.");
        }

        const std::uint32_t slot_index = free_meshes.empty()
            ? static_cast<std::uint32_t>(meshes.size())
            : free_meshes.back();
        if (slot_index == MeshHandle::kInvalidIndex) {
            return core::Status::Error(core::StatusCode::RuntimeError, "Diligent mesh handle capacity is exhausted.");
        }
        const bool append_slot = free_meshes.empty();
        if (append_slot) {
            meshes.emplace_back();
        } else {
            free_meshes.pop_back();
        }
        MeshSlot& slot = meshes[slot_index];

        BufferDesc vertex_desc{
            "Voxelize Diligent mesh vertices",
            static_cast<Uint64>(mesh.vertices.size() * sizeof(Vertex)),
            BIND_VERTEX_BUFFER,
            USAGE_IMMUTABLE};
        BufferData vertex_data{mesh.vertices.data(), vertex_desc.Size};
        device->CreateBuffer(vertex_desc, &vertex_data, &slot.vertices);
        if (!slot.vertices) {
            slot.vertices.Release();
            if (append_slot) {
                meshes.pop_back();
            } else {
                free_meshes.push_back(slot_index);
            }
            return core::Status::Error(core::StatusCode::RuntimeError, "Diligent vertex-buffer creation failed.");
        }

        BufferDesc index_desc{
            "Voxelize Diligent mesh indices",
            static_cast<Uint64>(mesh.indices.size() * sizeof(std::uint32_t)),
            BIND_INDEX_BUFFER,
            USAGE_IMMUTABLE};
        BufferData index_data{mesh.indices.data(), index_desc.Size};
        device->CreateBuffer(index_desc, &index_data, &slot.indices);
        if (!slot.indices) {
            slot.vertices.Release();
            if (append_slot) {
                meshes.pop_back();
            } else {
                free_meshes.push_back(slot_index);
            }
            return core::Status::Error(core::StatusCode::RuntimeError, "Diligent index-buffer creation failed.");
        }

        slot.index_count = static_cast<std::uint32_t>(mesh.indices.size());
        slot.alive = true;
        handle = {renderer_identifier, slot_index, slot.generation};
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status DestroyMesh(MeshHandle handle) {
        MeshSlot* slot = FindMesh(handle);
        if (slot == nullptr) {
            return core::Status::Error(core::StatusCode::InvalidArgument, "Diligent mesh handle is stale or belongs to another renderer.");
        }
        slot->vertices.Release();
        slot->indices.Release();
        slot->index_count = 0;
        slot->alive = false;
        ++slot->generation;
        if (slot->generation == 0) {
            slot->generation = 1;
        }
        free_meshes.push_back(handle.index);
        return core::Status::Ok();
    }

    [[nodiscard]] core::Status Render(
        std::span<const MeshHandle> visible_meshes,
        const CameraState& camera) {
        using namespace Diligent;
        if (!initialized || !swapchain || !context) {
            return core::Status::Error(core::StatusCode::RuntimeError, "Diligent renderer is not initialized.");
        }

        const std::size_t timing_slot = gpu_timing_slot;
        (void)CollectGpuTiming(timing_slot);
        gpu_timing_recording = gpu_queries[timing_slot] && !gpu_query_pending[timing_slot];
        if (gpu_timing_recording) {
            context->BeginQuery(gpu_queries[timing_slot]);
        }

        int drawable_width = 0;
        int drawable_height = 0;
        if (!SDL_GetWindowSizeInPixels(window, &drawable_width, &drawable_height)) {
            return core::Status::Error(core::StatusCode::RuntimeError, "SDL could not query the Diligent window size.");
        }
        if (drawable_width <= 0 || drawable_height <= 0) {
            return core::Status::Ok();
        }
        if (static_cast<std::uint32_t>(drawable_width) != width ||
            static_cast<std::uint32_t>(drawable_height) != height) {
            width = static_cast<std::uint32_t>(drawable_width);
            height = static_cast<std::uint32_t>(drawable_height);
            swapchain->Resize(width, height);
            if (!CreateSceneColorTarget()) {
                return core::Status::Error(core::StatusCode::RuntimeError, "Diligent could not recreate the HDR scene target after resize.");
            }
        }

        if (!scene_color) {
            if (!CreateSceneColorTarget()) {
                return core::Status::Error(core::StatusCode::RuntimeError, "Diligent could not create the HDR scene target.");
            }
        }

        SceneConstants scene_constants;
        scene_constants.view_projection = CameraViewProjection(width, height, camera);
        scene_constants.camera_position = {
            camera.position[0], camera.position[1], camera.position[2], 1.0F};
        scene_constants.light_view_projection = DirectionalShadowViewProjection();

        const ShadowConstants shadow_constants_data{scene_constants.light_view_projection};
        void* mapped_shadow_constants = nullptr;
        context->MapBuffer(
            shadow_constants,
            MAP_WRITE,
            MAP_FLAG_DISCARD,
            mapped_shadow_constants);
        if (mapped_shadow_constants == nullptr) {
            return core::Status::Error(
                core::StatusCode::RuntimeError,
                "Diligent could not map the shadow constant buffer.");
        }
        std::memcpy(
            mapped_shadow_constants,
            &shadow_constants_data,
            sizeof(shadow_constants_data));
        context->UnmapBuffer(shadow_constants, MAP_WRITE);

        ITextureView* shadow_depth_target =
            shadow_map->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
        if (shadow_depth_target == nullptr) {
            return core::Status::Error(
                core::StatusCode::RuntimeError,
                "Diligent directional shadow depth target is unavailable.");
        }
        context->SetRenderTargets(
            0,
            nullptr,
            shadow_depth_target,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        const Viewport shadow_viewport{
            0.0F,
            0.0F,
            static_cast<float>(kShadowMapResolution),
            static_cast<float>(kShadowMapResolution),
            0.0F,
            1.0F};
        context->SetViewports(
            1,
            &shadow_viewport,
            kShadowMapResolution,
            kShadowMapResolution);
        context->ClearDepthStencil(
            shadow_depth_target,
            CLEAR_DEPTH_FLAG,
            1.0F,
            0,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->SetPipelineState(shadow_pipeline);
        context->CommitShaderResources(
            shadow_resources,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        for (const MeshHandle handle : visible_meshes) {
            MeshSlot* slot = FindMesh(handle);
            if (slot == nullptr) {
                return core::Status::Error(
                    core::StatusCode::InvalidArgument,
                    "Diligent shadow render list contains a stale mesh handle.");
            }
            IBuffer* vertex_buffer = slot->vertices;
            const Uint64 offset = 0;
            context->SetVertexBuffers(
                0,
                1,
                &vertex_buffer,
                &offset,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                SET_VERTEX_BUFFERS_FLAG_RESET);
            context->SetIndexBuffer(slot->indices, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            const DrawIndexedAttribs draw{slot->index_count, VT_UINT32, DRAW_FLAG_NONE};
            try {
                context->DrawIndexed(draw);
            } catch (const std::exception& error) {
                return core::Status::Error(
                    core::StatusCode::RuntimeError,
                    std::string("Diligent shadow draw failed: ") + error.what());
            } catch (...) {
                return core::Status::Error(
                    core::StatusCode::RuntimeError,
                    "Diligent shadow draw failed with an unknown exception.");
            }
        }
        context->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        void* mapped_constants = nullptr;
        context->MapBuffer(constants, MAP_WRITE, MAP_FLAG_DISCARD, mapped_constants);
        if (mapped_constants == nullptr) {
            return core::Status::Error(core::StatusCode::RuntimeError, "Diligent could not map the scene constant buffer.");
        }
        std::memcpy(mapped_constants, &scene_constants, sizeof(scene_constants));
        context->UnmapBuffer(constants, MAP_WRITE);

        ITextureView* render_target = scene_color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
        ITextureView* depth_target = scene_depth->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
        if (render_target == nullptr || depth_target == nullptr) {
            return core::Status::Error(core::StatusCode::RuntimeError, "Diligent swapchain attachments are unavailable.");
        }
        context->SetRenderTargets(1, &render_target, depth_target, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        const Viewport viewport{0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height), 0.0F, 1.0F};
        context->SetViewports(1, &viewport, width, height);
        constexpr float clear_color[4]{0.22F, 0.45F, 0.75F, 1.0F};
        context->ClearRenderTarget(render_target, clear_color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->ClearDepthStencil(
            depth_target,
            CLEAR_DEPTH_FLAG,
            1.0F,
            0,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ITextureView* motion_target = motion_vectors->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
        constexpr float zero_motion[4]{};
        context->SetRenderTargets(1, &motion_target, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->ClearRenderTarget(motion_target, zero_motion, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->SetRenderTargets(1, &render_target, depth_target, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->SetPipelineState(pipeline);
        context->CommitShaderResources(
            scene_resources,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        for (const MeshHandle handle : visible_meshes) {
            MeshSlot* slot = FindMesh(handle);
            if (slot == nullptr) {
                return core::Status::Error(core::StatusCode::InvalidArgument, "Diligent render list contains a stale mesh handle.");
            }
            IBuffer* vertex_buffer = slot->vertices;
            const Uint64 offset = 0;
            context->SetVertexBuffers(
                0,
                1,
                &vertex_buffer,
                &offset,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                SET_VERTEX_BUFFERS_FLAG_RESET);
            context->SetIndexBuffer(slot->indices, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            const DrawIndexedAttribs draw{slot->index_count, VT_UINT32, DRAW_FLAG_NONE};
            try {
                context->DrawIndexed(draw);
            } catch (const std::exception& error) {
                return core::Status::Error(
                    core::StatusCode::RuntimeError,
                    std::string("Diligent indexed draw failed: ") + error.what());
            } catch (...) {
                return core::Status::Error(
                    core::StatusCode::RuntimeError,
                    "Diligent indexed draw failed with an unknown exception.");
            }
        }
        context->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        PostFXContext::FrameDesc postfx_frame;
        postfx_frame.Index = frame_index++;
        postfx_frame.Width = width;
        postfx_frame.Height = height;
        postfx_frame.OutputWidth = width;
        postfx_frame.OutputHeight = height;
        postfx_context->PrepareResources(device, postfx_frame, PostFXContext::FEATURE_FLAG_NONE);
        bloom->PrepareResources(device, context, postfx_context.get(), Bloom::FEATURE_FLAG_NONE);

        HLSL::CameraAttribs fx_camera{};
        fx_camera.f4Position = float4{
            camera.position[0], camera.position[1], camera.position[2], 1.0F};
        fx_camera.f4ViewportSize = float4{
            static_cast<float>(width),
            static_cast<float>(height),
            1.0F / static_cast<float>(width),
            1.0F / static_cast<float>(height)};
        fx_camera.fNearPlaneZ = 0.1F;
        fx_camera.fFarPlaneZ = 250.0F;
        fx_camera.fHandness = 1.0F;
        fx_camera.uiFrameIndex = frame_index;
        fx_camera.mView = float4x4::Identity();
        fx_camera.mProj = float4x4::Identity();
        fx_camera.mViewProj = float4x4::Identity();
        fx_camera.mViewInv = float4x4::Identity();
        fx_camera.mProjInv = float4x4::Identity();
        fx_camera.mViewProjInv = float4x4::Identity();
        PostFXContext::RenderAttributes postfx_attributes;
        postfx_attributes.pDevice = device;
        postfx_attributes.pDeviceContext = context;
        postfx_attributes.pCurrDepthBufferSRV = scene_depth->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        postfx_attributes.pPrevDepthBufferSRV = postfx_attributes.pCurrDepthBufferSRV;
        postfx_attributes.pMotionVectorsSRV = motion_vectors->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        postfx_attributes.pCurrCamera = &fx_camera;
        postfx_attributes.pPrevCamera = &fx_camera;
        postfx_context->Execute(postfx_attributes);

        Bloom::RenderAttributes bloom_attributes;
        bloom_attributes.pDevice = device;
        bloom_attributes.pDeviceContext = context;
        bloom_attributes.pPostFXContext = postfx_context.get();
        bloom_attributes.pColorBufferSRV = scene_color->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        bloom_attributes.pBloomAttribs = &bloom_settings;
        bloom->Execute(bloom_attributes);

        ITextureView* backbuffer = swapchain->GetCurrentBackBufferRTV();
        if (backbuffer == nullptr || bloom->GetBloomTextureSRV() == nullptr) {
            return core::Status::Error(core::StatusCode::RuntimeError, "Diligent post-process output is unavailable.");
        }
        context->SetRenderTargets(1, &backbuffer, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->SetViewports(1, &viewport, width, height);
        IShaderResourceVariable* bloom_color_variable =
            composite_resources->GetVariableByName(SHADER_TYPE_PIXEL, "BloomColor");
        IShaderResourceVariable* scene_color_variable =
            composite_resources->GetVariableByName(SHADER_TYPE_PIXEL, "SceneColor");
        if (bloom_color_variable == nullptr || scene_color_variable == nullptr) {
            return core::Status::Error(core::StatusCode::RuntimeError, "Diligent composite pipeline has no bloom texture binding.");
        }
        scene_color_variable->Set(
            scene_color->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE),
            SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
        bloom_color_variable->Set(
            bloom->GetBloomTextureSRV(),
            SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
        context->SetPipelineState(composite_pipeline);
        context->CommitShaderResources(
            composite_resources,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->Draw(DrawAttribs{3, DRAW_FLAG_NONE});
        if (gpu_timing_recording) {
            context->EndQuery(gpu_queries[timing_slot]);
            gpu_query_pending[timing_slot] = true;
        }
        gpu_timing_slot = (gpu_timing_slot + 1) % kGpuTimingFrames;
        context->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        swapchain->Present();
        return core::Status::Ok();
    }

    void Shutdown() noexcept {
        if (context) {
            context->Flush();
        }
        for (auto& query : gpu_queries) {
            query.Release();
        }
        meshes.clear();
        free_meshes.clear();
        constants.Release();
        scene_resources.Release();
        bloom.reset();
        postfx_context.reset();
        composite_pipeline.Release();
        composite_resources.Release();
        scene_color.Release();
        scene_depth.Release();
        motion_vectors.Release();
        pipeline.Release();
        swapchain.Release();
        context.Release();
        device.Release();
        initialized = false;
    }
};

DiligentRenderer::DiligentRenderer() : impl_(std::make_unique<Impl>()) {}
DiligentRenderer::~DiligentRenderer() {
    if (impl_) {
        impl_->Shutdown();
    }
}

core::Status DiligentRenderer::Initialize(SDL_Window* window, GpuPreference gpu_preference) {
    return impl_->Initialize(window, gpu_preference);
}

core::Status DiligentRenderer::CreateMesh(const geometry::MeshData& mesh, MeshHandle& handle) {
    return impl_->CreateMesh(mesh, handle);
}

core::Status DiligentRenderer::DestroyMesh(MeshHandle handle) {
    return impl_->DestroyMesh(handle);
}

core::Status DiligentRenderer::Render(
    std::span<const MeshHandle> visible_meshes,
    const CameraState& camera) {
    return impl_->Render(visible_meshes, camera);
}

bool DiligentRenderer::GpuTimestampsAvailable() const noexcept {
    return impl_ != nullptr && impl_->gpu_queries[0] && impl_->gpu_queries[1];
}

core::Status DiligentRenderer::FinalizeGpuTimings() {
    if (impl_ == nullptr || !impl_->context) {
        return core::Status::Ok();
    }
    impl_->context->WaitForIdle();
    for (std::size_t slot = 0; slot < Impl::kGpuTimingFrames; ++slot) {
        const core::Status status = impl_->CollectGpuTiming(slot);
        if (!status) {
            return status;
        }
    }
    return core::Status::Ok();
}

core::FrameTimingSnapshot DiligentRenderer::GpuTimingSnapshot() const noexcept {
    return impl_ == nullptr ? core::FrameTimingSnapshot{} : impl_->gpu_frame_profiler.Snapshot();
}

} // namespace voxelize::renderer
