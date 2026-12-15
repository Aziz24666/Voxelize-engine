#version 450

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_color;
layout(location = 2) in vec3 in_normal;
layout(location = 3) in vec2 in_uv;
layout(location = 4) in uint in_material_id;

layout(push_constant) uniform SceneConstants {
    mat4 view_projection;
    vec4 light_direction;
} scene;

layout(location = 0) out vec3 out_color;
layout(location = 1) out vec3 out_normal;
layout(location = 2) out vec2 out_uv;
layout(location = 3) flat out uint out_material_id;

void main() {
    gl_Position = scene.view_projection * vec4(in_position, 1.0);
    out_color = in_color;
    out_normal = in_normal;
    out_uv = in_uv;
    out_material_id = in_material_id;
}
