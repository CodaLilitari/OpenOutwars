#ifndef OW_GL3_SHADERS_H
#define OW_GL3_SHADERS_H

/* OpenGL 3.3 Core / OpenGL ES 3.0 (WebGL 2) shared shaders.
 * Every shader body below compiles cleanly with BOTH:
 *   - "#version 330 core\n" (Desktop OpenGL 3.3 Core)
 *   - "#version 300 es\nprecision highp float;\nprecision highp int;\n" (ES 3.0 / WebGL 2)
 */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

static const char *const OW_GLSL_PREAMBLE_GL33 =
    "#version 330 core\n";

static const char *const OW_GLSL_PREAMBLE_ES30 =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n";

/* Scene Vertex Shader (world MVP or screen-space pixels) */
static const char *const OW_GLSL_SCENE_VERT_BODY =
    "layout(location = 0) in vec4 a_pos;\n"
    "layout(location = 1) in vec2 a_uv;\n"
    "layout(location = 2) in vec4 a_color;\n"
    "layout(location = 3) in float a_view_dist;\n"
    "\n"
    "uniform mat4 u_mvp;\n"
    "uniform vec2 u_viewport;\n"
    "uniform int  u_is_screen_space;\n"
    "\n"
    "out vec2  v_uv;\n"
    "out vec4  v_color;\n"
    "out float v_view_dist;\n"
    "\n"
    "void main() {\n"
    "    v_uv = a_uv;\n"
    "    v_color = a_color;\n"
    "    v_view_dist = a_view_dist;\n"
    "    if (u_is_screen_space != 0) {\n"
    "        float nx = (a_pos.x / max(u_viewport.x, 1.0)) * 2.0 - 1.0;\n"
    "        float ny = 1.0 - (a_pos.y / max(u_viewport.y, 1.0)) * 2.0;\n"
    "        float nz = clamp(a_pos.z, 0.0, 1.0) * 2.0 - 1.0;\n"
    "        gl_Position = vec4(nx, ny, nz, 1.0);\n"
    "    } else {\n"
    "        gl_Position = u_mvp * vec4(a_pos.xyz, 1.0);\n"
    "    }\n"
    "}\n";

/* Scene Fragment Shader:
 *  - Textured / untextured modulation
 *  - Half-texel UV inset option (Classic Direct3D flag_80==0 rule at 0x4D7BEC)
 *  - Colour-key / see_through alpha discard
 *  - Composable fog:
 *      u_fog_mode == 1: Classic Software per-channel RGB fog (0x52D41C..0x52D424)
 *      u_fog_mode == 2: Classic Direct3D scalar mean fog (0x52D2B4 / 0x4E7EA8)
 *  - Optional ordered 4x4 Bayer 16-bit RGB565 dithering (0x52D410 / 0x52D40C)
 */
static const char *const OW_GLSL_SCENE_FRAG_BODY =
    "in vec2  v_uv;\n"
    "in vec4  v_color;\n"
    "in float v_view_dist;\n"
    "\n"
    "uniform sampler2D u_tex;\n"
    "uniform int   u_use_tex;\n"
    "uniform int   u_alpha_test;\n"
    "uniform int   u_half_texel;\n"
    "uniform vec2  u_tex_size;\n"
    "\n"
    "uniform int   u_fog_enabled;\n"
    "uniform int   u_fog_mode;\n"
    "uniform vec3  u_fog_color;\n"
    "uniform float u_fog_range;\n"
    "uniform vec3  u_sw_fog_factor;\n"
    "uniform float u_d3d_fog_end;\n"
    "uniform int   u_dither_16bit;\n"
    "\n"
    "layout(location = 0) out vec4 frag_color;\n"
    "\n"
    "float bayer4x4(vec2 frag_xy) {\n"
    "    int x = int(floor(frag_xy.x)) & 3;\n"
    "    int y = int(floor(frag_xy.y)) & 3;\n"
    "    int b0 = ((x & 1) << 1) | ((x ^ y) & 1);\n"
    "    int b1 = (((x >> 1) & 1) << 1) | (((x ^ y) >> 1) & 1);\n"
    "    return (float((b0 << 2) | b1) + 0.5) / 16.0 - 0.5;\n"
    "}\n"
    "\n"
    "void main() {\n"
    "    vec4 texel = vec4(1.0);\n"
    "    if (u_use_tex != 0) {\n"
    "        vec2 uv = v_uv;\n"
    "        if (u_half_texel != 0 && u_tex_size.x > 1.0 && u_tex_size.y > 1.0) {\n"
    "            vec2 span = (u_tex_size - vec2(1.0)) / u_tex_size;\n"
    "            vec2 bias = vec2(0.5) / u_tex_size;\n"
    "            uv = clamp(uv, 0.0, 1.0) * span + bias;\n"
    "        }\n"
    "        texel = texture(u_tex, uv);\n"
    "        if (u_alpha_test != 0 && texel.a < 0.5) {\n"
    "            discard;\n"
    "        }\n"
    "    }\n"
    "    vec4 col = texel * v_color;\n"
    "    if (u_fog_enabled != 0) {\n"
    "        if (u_fog_mode == 1) {\n"
    "            vec3 rate = u_sw_fog_factor * 0.5;\n"
    "            vec3 f = clamp((v_view_dist * rate) / max(u_fog_range, 0.001), 0.0, 1.0);\n"
    "            col.rgb = mix(col.rgb, u_fog_color, f);\n"
    "        } else {\n"
    "            float f = clamp(v_view_dist / max(u_d3d_fog_end, 0.001), 0.0, 1.0);\n"
    "            col.rgb = mix(col.rgb, u_fog_color, f);\n"
    "        }\n"
    "    }\n"
    "    if (u_dither_16bit != 0) {\n"
    "        float d = bayer4x4(gl_FragCoord.xy);\n"
    "        vec3 q = vec3(31.0, 63.0, 31.0);\n"
    "        col.rgb = clamp(floor(col.rgb * q + d + 0.5) / q, 0.0, 1.0);\n"
    "    }\n"
    "    frag_color = col;\n"
    "}\n";

/* Fullscreen / Quad Blit Shader (for FBO present, 2D RGB565 overlay, and AVI movie quad) */
static const char *const OW_GLSL_BLIT_VERT_BODY =
    "layout(location = 0) in vec2 a_pos;\n"
    "layout(location = 1) in vec2 a_uv;\n"
    "out vec2 v_uv;\n"
    "void main() {\n"
    "    v_uv = a_uv;\n"
    "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
    "}\n";

static const char *const OW_GLSL_BLIT_FRAG_BODY =
    "in vec2 v_uv;\n"
    "uniform sampler2D u_tex;\n"
    "layout(location = 0) out vec4 frag_color;\n"
    "void main() {\n"
    "    frag_color = texture(u_tex, v_uv);\n"
    "}\n";

/* Test helper implemented in ow_gl3_backend.c: compiles & links both scene and
 * blit shader programs in the currently bound GL context using either GL 3.3
 * Core preamble (is_es3 == 0) or GLES 3.0 / WebGL 2 preamble (is_es3 != 0). */
int ow_gl3_validate_shaders_in_current_ctx(int is_es3, char *err_buf, size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_GL3_SHADERS_H */
