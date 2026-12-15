#version 450

layout(set = 0, binding = 0) uniform sampler2D material_atlas;

layout(push_constant) uniform SceneConstants {
    mat4 view_projection;
    vec4 light_direction;
} scene;

layout(location = 0) in vec3 in_color;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) flat in uint in_material_id;
layout(location = 0) out vec4 out_color;

void main() {
    const float tile_size = 16.0;
    const vec2 atlas_size = vec2(80.0, 16.0);
    const uint last_material = 4u;
    float tile_x = float(min(in_material_id, last_material));
    vec2 atlas_texel = vec2(tile_x * tile_size + 0.5, 0.5) +
        clamp(in_uv, vec2(0.0), vec2(1.0)) * (tile_size - 1.0);
    vec3 albedo = texture(material_atlas, atlas_texel / atlas_size).rgb * in_color;
    vec3 normal = normalize(in_normal);
    vec3 light_direction = normalize(scene.light_direction.xyz);
    float diffuse = max(dot(normal, light_direction), 0.0);
    float illumination = 0.30 + diffuse * 0.70;
    out_color = vec4(albedo * illumination, 1.0);
}
