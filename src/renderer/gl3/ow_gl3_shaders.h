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
    "uniform vec3 u_lamp;\n"
    "uniform vec2 u_light;\n"
    "\n"
    "out vec2  v_uv;\n"
    "out vec4  v_color;\n"
    "out float v_view_dist;\n"
    "out vec4 v_lamp;\n"
    "\n"
    "void main() {\n"
    "    v_uv = a_uv;\n"
    "    v_color = a_color;\n"
    "    v_view_dist = a_view_dist;\n"
    "    v_lamp = vec4(0.0);\n"
    "    if (u_is_screen_space == 2) {\n"
    "        vec4 clip = u_mvp * vec4(a_pos.xyz, 1.0);\n"
    "        clip.z = (2.0 * a_pos.w - 1.0) * clip.w;\n"
    "        gl_Position = clip;\n"
    "        v_lamp = vec4((a_pos.xyz - u_lamp.xyz) * u_light.x, u_light.y);\n"
    "    } else if (u_is_screen_space != 0) {\n"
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
 *      u_fog_mode == 3: collected picture, per-face haze and radial lamp (ow_tiles.c, ow_textures.c)
 *  - Optional ordered 4x4 Bayer 16-bit RGB565 dithering (0x52D410 / 0x52D40C)
 */
static const char *const OW_GLSL_FOOTPRINT =
    "// Use the principal axes of the UV footprint to place up to 16 trilinear\n"
    "// samples. Use the same tap pattern on all three backends.\n"
    "vec4 surface(sampler2D tex, vec2 uv, vec2 size) {\n"
    "    vec2 x = dFdx(uv) * size, y = dFdy(uv) * size;\n"
    "    float a = x.x*x.x + y.x*y.x;\n"
    "    float b = x.x*x.y + y.x*y.y;\n"
    "    float c = x.y*x.y + y.y*y.y;\n"
    "    float major2 = 0.5 * (a + c + length(vec2(a - c, 2.0*b)));\n"
    "    if (major2 <= 1.0) return textureLod(tex, uv, 0.0);\n"
    "\n"
    "    float major = sqrt(major2);\n"
    "    float minor = abs(x.x*y.y - x.y*y.x) / major;\n"
    "    float width = max(max(minor, 1.0), major / 16.0);\n"
    "    float lod = log2(width);\n"
    "    float last = floor(log2(min(size.x, size.y)) + 1e-6);\n"
    "    vec2 delta;\n"
    "    int taps;\n"
    "    if (lod >= last) {\n"
    "        // The final populated mip is a single row or column. Average\n"
    "        // along the remaining axis without accessing unfilled levels.\n"
    "        vec2 dims = floor(size * exp2(-last) + 1e-6);\n"
    "        if (max(dims.x, dims.y) <= 1.0) return textureLod(tex, uv, last);\n"
    "        delta = dims.x > 1.0 ? vec2(min(1.0, sqrt(a) / size.x), 0.0)\n"
    "                            : vec2(0.0, min(1.0, sqrt(c) / size.y));\n"
    "        taps = int(clamp(ceil(dot(delta, dims)), 1.0, 16.0));\n"
    "        lod = last;\n"
    "    } else {\n"
    "        float extent = sqrt(max(major2 - width*width, 0.0));\n"
    "        if (extent < 0.01*width) return textureLod(tex, uv, lod);\n"
    "        vec2 axis = a >= c ? vec2(major2 - c, b) : vec2(b, major2 - a);\n"
    "        delta = axis * (extent / max(length(axis), 1e-12)) / size;\n"
    "        taps = int(clamp(ceil(major / width), 1.0, 16.0));\n"
    "    }\n"
    "\n"
    "    vec4 color = vec4(0.0);\n"
    "    for (int i = 0; i < taps; i++) {\n"
    "        vec2 pos = uv + delta * ((float(i) + 0.5) / float(taps) - 0.5);\n"
    "        color += textureLod(tex, pos, lod);\n"
    "    }\n"
    "    return color / float(taps);\n"
    "}\n";

static const char *const OW_GLSL_SCENE_FRAG_BODY =
    "in vec2  v_uv;\n"
    "in vec4  v_color;\n"
    "in float v_view_dist;\n"
    "in vec4 v_lamp;\n"
    "\n"
    "uniform sampler2D u_tex;\n"
    "uniform int   u_use_tex; // 0 off, 1 native, 2 anisotropic\n"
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
    "        texel = u_use_tex == 2 ? surface(u_tex, uv, u_tex_size) : texture(u_tex, uv);\n"
    "        if (u_fog_mode == 3 && u_alpha_test == 0) {\n"
    "            // Only magnified, opaque texels. Leave mip and cutout edges alone.\n"
    "            vec2 t = uv * u_tex_size;\n"
    "            float span = max(length(dFdx(t)), length(dFdy(t)));\n"
    "            if (span < 1.0) {\n"
    "                vec2 h = vec2(0.8, 0.0) / u_tex_size;\n"
    "                vec2 v = vec2(0.0, 0.8) / u_tex_size;\n"
    "                vec3 avg = 0.25 * (textureLod(u_tex, uv - h, 0.0).rgb + textureLod(u_tex, uv + h, 0.0).rgb +\n"
    "                                   textureLod(u_tex, uv - v, 0.0).rgb + textureLod(u_tex, uv + v, 0.0).rgb);\n"
    "                vec3 edge = clamp((texel.rgb - avg) * 0.43, -0.042, 0.042);\n"
    "                texel.rgb = clamp(texel.rgb + edge * (1.0 - smoothstep(0.35, 1.0, span)), 0.0, 1.0);\n"
    "            }\n"
    "        }\n"
    "        if (u_alpha_test >= 2) {\n"
    "            // Use MSAA sample coverage for filtered cutouts. The original\n"
    "            // indexed holes contribute transparent black, PNGs use straight RGB.\n"
    "            if (texel.a < 0.01) discard;\n"
    "            if (u_alpha_test == 2) texel.rgb /= texel.a;\n"
    "            texel.a = smoothstep(0.07, 0.93, texel.a);\n"
    "        } else if (u_alpha_test != 0 && texel.a < 0.5) {\n"
    "            discard;\n"
    "        }\n"
    "    }\n"
    "    vec4 col = texel * v_color;\n"
    "    if (u_fog_mode == 3) {\n"
    "        // Lift shadow detail gently without raising black or tinting the fog.\n"
    "        float high = max(col.r, max(col.g, col.b));\n"
    "        float dark = 1.0 - high;\n"
    "        if (u_use_tex != 0) col.rgb *= 1.0 + 0.86 * dark * dark * dark / (1.0 + 3.0 * high);\n"
    "        float glow = max(1.0 - dot(v_lamp.xyz, v_lamp.xyz), 0.0) * v_lamp.w;\n"
    "        float level = min(v_view_dist, 1.0) - glow;\n"
    "        float boost = 1.0 + 1.5 * (1.0 - cos(3.14159265 * clamp(-level, 0.0, 1.0)));\n"
    "        float fog = clamp(level * (16.0 / 15.0), 0.0, 1.0);\n"
    "        vec3 haze = 1.0 - exp(-u_sw_fog_factor * fog);\n"
    "        haze = mix(haze, vec3(1.0), smoothstep(0.9375, 1.0, fog));\n"
    "        col.rgb = mix(min(col.rgb * boost, vec3(1.0)), u_fog_color, haze);\n"
    "    } else if (u_fog_enabled != 0) {\n"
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
