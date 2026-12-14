#version 450

/* SDL3 GPU API 2D Overlay / Movie Quad Fragment Shader.
 * SDL3 SPIR-V binding convention: fragment samplers use set = 2. */

layout(location = 0) in vec2 v_uv;
layout(set = 2, binding = 0) uniform sampler2D u_tex;

layout(location = 0) out vec4 frag_color;

void main() {
    frag_color = texture(u_tex, v_uv);
}
