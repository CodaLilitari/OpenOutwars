#version 450

/* SDL3 GPU API Scene Fragment Shader (compiled via glslc to SPIR-V).
 * SDL3 SPIR-V binding convention:
 *   set = 2: fragment samplers
 *   set = 3: fragment uniform buffers */

layout(location = 0) in vec2  v_uv;
layout(location = 1) in vec4  v_color;
layout(location = 2) in float v_view_dist;

layout(set = 2, binding = 0) uniform sampler2D u_tex;

layout(set = 3, binding = 0, std140) uniform SceneFragUBO {
    vec4  u_fog_color_range; /* xyz = fog_color, w = fog_range */
    vec4  u_sw_fog_d3d_end;  /* xyz = sw_fog_factor, w = d3d_fog_end */
    vec4  u_tex_viewport;    /* xy = tex_size, zw = viewport_size */
    ivec4 u_flags0;          /* x=use_tex, y=alpha_test, z=half_texel, w=fog_enabled */
    ivec4 u_flags1;          /* x=fog_mode, y=dither_16bit, z=0, w=0 */
};

layout(location = 0) out vec4 frag_color;

float bayer4x4(vec2 frag_xy) {
    int x = int(floor(frag_xy.x)) & 3;
    int y = int(floor(frag_xy.y)) & 3;
    int b0 = ((x & 1) << 1) | ((x ^ y) & 1);
    int b1 = (((x >> 1) & 1) << 1) | (((x ^ y) >> 1) & 1);
    return (float((b0 << 2) | b1) + 0.5) / 16.0 - 0.5;
}

void main() {
    vec4 texel = vec4(1.0);
    if (u_flags0.x != 0) {
        vec2 uv = v_uv;
        vec2 tex_size = u_tex_viewport.xy;
        if (u_flags0.z != 0 && tex_size.x > 1.0 && tex_size.y > 1.0) {
            vec2 span = (tex_size - vec2(1.0)) / tex_size;
            vec2 bias = vec2(0.5) / tex_size;
            uv = clamp(uv, 0.0, 1.0) * span + bias;
        }
        texel = texture(u_tex, uv);
        if (u_flags0.y != 0 && texel.a < 0.5) {
            discard;
        }
    }

    vec4 col = texel * v_color;
    if (u_flags0.w != 0) {
        if (u_flags1.x == 1) {
            vec3 rate = u_sw_fog_d3d_end.xyz * 0.5;
            vec3 f = clamp((v_view_dist * rate) / max(u_fog_color_range.w, 0.001), 0.0, 1.0);
            col.rgb = mix(col.rgb, u_fog_color_range.xyz, f);
        } else {
            float f = clamp(v_view_dist / max(u_sw_fog_d3d_end.w, 0.001), 0.0, 1.0);
            col.rgb = mix(col.rgb, u_fog_color_range.xyz, f);
        }
    }

    if (u_flags1.y != 0) {
        /* Flip Y into GL bottom-up phase so 4x4 Bayer dithering matches GL3. */
        vec2 dither_xy = vec2(gl_FragCoord.x, u_tex_viewport.w - gl_FragCoord.y);
        float d = bayer4x4(dither_xy);
        vec3 q = vec3(31.0, 63.0, 31.0);
        col.rgb = clamp(floor(col.rgb * q + d + 0.5) / q, 0.0, 1.0);
    }

    frag_color = col;
}
