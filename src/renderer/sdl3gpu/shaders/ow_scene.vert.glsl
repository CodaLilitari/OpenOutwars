#version 450

/* SDL3 GPU API Scene Vertex Shader (compiled via glslc to SPIR-V).
 * SDL3 SPIR-V binding convention: vertex uniform buffers use set = 1. */

layout(location = 0) in vec4  a_pos;
layout(location = 1) in vec2  a_uv;
layout(location = 2) in vec4  a_color;
layout(location = 3) in float a_view_dist;

layout(set = 1, binding = 0, std140) uniform SceneVertUBO {
    mat4 u_mvp;
    vec2 u_viewport;
    int  u_is_screen_space;
    int  u_pad0;
    vec4 u_lamp;
    vec4 u_light;
};

layout(location = 0) out vec2  v_uv;
layout(location = 1) out vec4  v_color;
layout(location = 2) out float v_view_dist;
layout(location = 3) out vec4 v_lamp;

void main() {
    v_uv = a_uv;
    v_color = a_color;
    v_view_dist = a_view_dist;
    v_lamp = vec4(0.0);
    if (u_is_screen_space == 2) {
        vec4 clip = u_mvp * vec4(a_pos.xyz, 1.0);
        clip.z = a_pos.w * clip.w;
        gl_Position = clip;
        v_lamp = vec4((a_pos.xyz - u_lamp.xyz) * u_light.x, u_light.y);
    } else if (u_is_screen_space != 0) {
        float nx = (a_pos.x / max(u_viewport.x, 1.0)) * 2.0 - 1.0;
        float ny = 1.0 - (a_pos.y / max(u_viewport.y, 1.0)) * 2.0;
        float nz = clamp(a_pos.z, 0.0, 1.0);
        gl_Position = vec4(nx, ny, nz, 1.0);
    } else {
        vec4 clip = u_mvp * vec4(a_pos.xyz, 1.0);
        /* Remap OpenGL [-1, +1] clip Z to Vulkan/D3D12 [0, +1] clip Z for
         * exact depth-buffer parity with the OpenGL 3.3 Core backend. */
        clip.z = 0.5 * (clip.z + clip.w);
        gl_Position = clip;
    }
}
