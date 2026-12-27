#version 450

/* SDL3 GPU API Scene Fragment Shader (compiled via glslc to SPIR-V).
 * SDL3 SPIR-V binding convention:
 *   set = 2: fragment samplers
 *   set = 3: fragment uniform buffers */

layout(location = 0) in vec2  v_uv;
layout(location = 1) in vec4  v_color;
layout(location = 2) in float v_view_dist;
layout(location = 3) in vec4 v_lamp;

layout(set = 2, binding = 0) uniform sampler2D u_tex;

layout(set = 3, binding = 0, std140) uniform SceneFragUBO {
    vec4  u_fog_color_range; /* xyz = fog_color, w = fog_range */
    vec4  u_sw_fog_d3d_end;  /* xyz = sw_fog_factor, w = d3d_fog_end */
    vec4  u_tex_viewport;    /* xy = tex_size, zw = viewport_size */
    ivec4 u_flags0;          /* x=texture (0 off, 1 native, 2 anisotropic), y=alpha_test, z=half_texel, w=fog_enabled */
    ivec4 u_flags1;          /* x=fog_mode, y=dither_16bit, z=0, w=0 */
};

layout(location = 0) out vec4 frag_color;

// Use the principal axes of the UV footprint to place up to 16 trilinear
// samples. Use the same tap pattern on all three backends.
vec4 surface(sampler2D tex, vec2 uv, vec2 size) {
    vec2 x = dFdx(uv) * size, y = dFdy(uv) * size;
    float a = x.x*x.x + y.x*y.x;
    float b = x.x*x.y + y.x*y.y;
    float c = x.y*x.y + y.y*y.y;
    float major2 = 0.5 * (a + c + length(vec2(a - c, 2.0*b)));
    if (major2 <= 1.0) return textureLod(tex, uv, 0.0);

    float major = sqrt(major2);
    float minor = abs(x.x*y.y - x.y*y.x) / major;
    float width = max(max(minor, 1.0), major / 16.0);
    float lod = log2(width);
    float last = floor(log2(min(size.x, size.y)) + 1e-6);
    vec2 delta;
    int taps;
    if (lod >= last) {
        // The final populated mip is a single row or column. Average
        // along the remaining axis without accessing unfilled levels.
        vec2 dims = floor(size * exp2(-last) + 1e-6);
        if (max(dims.x, dims.y) <= 1.0) return textureLod(tex, uv, last);
        delta = dims.x > 1.0 ? vec2(min(1.0, sqrt(a) / size.x), 0.0)
                            : vec2(0.0, min(1.0, sqrt(c) / size.y));
        taps = int(clamp(ceil(dot(delta, dims)), 1.0, 16.0));
        lod = last;
    } else {
        float extent = sqrt(max(major2 - width*width, 0.0));
        if (extent < 0.01*width) return textureLod(tex, uv, lod);
        vec2 axis = a >= c ? vec2(major2 - c, b) : vec2(b, major2 - a);
        delta = axis * (extent / max(length(axis), 1e-12)) / size;
        taps = int(clamp(ceil(major / width), 1.0, 16.0));
    }

    vec4 color = vec4(0.0);
    for (int i = 0; i < taps; i++) {
        vec2 pos = uv + delta * ((float(i) + 0.5) / float(taps) - 0.5);
        color += textureLod(tex, pos, lod);
    }
    return color / float(taps);
}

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
        texel = u_flags0.x == 2 ? surface(u_tex, uv, tex_size) : texture(u_tex, uv);
        if (u_flags1.x == 3 && u_flags0.y == 0) {
            // Only magnified, opaque texels. Leave mip and cutout edges alone.
            vec2 t = uv * tex_size;
            float span = max(length(dFdx(t)), length(dFdy(t)));
            if (span < 1.0) {
                vec2 h = vec2(0.8, 0.0) / tex_size;
                vec2 v = vec2(0.0, 0.8) / tex_size;
                vec3 avg = 0.25 * (textureLod(u_tex, uv - h, 0.0).rgb + textureLod(u_tex, uv + h, 0.0).rgb +
                                   textureLod(u_tex, uv - v, 0.0).rgb + textureLod(u_tex, uv + v, 0.0).rgb);
                vec3 edge = clamp((texel.rgb - avg) * 0.43, -0.042, 0.042);
                texel.rgb = clamp(texel.rgb + edge * (1.0 - smoothstep(0.35, 1.0, span)), 0.0, 1.0);
            }
        }
        if (u_flags0.y >= 2) {
            // Use MSAA sample coverage for filtered cutouts. The original
            // indexed holes contribute transparent black, PNGs use straight RGB.
            if (texel.a < 0.01) discard;
            if (u_flags0.y == 2) texel.rgb /= texel.a;
            texel.a = smoothstep(0.07, 0.93, texel.a);
        } else if (u_flags0.y != 0 && texel.a < 0.5) {
            discard;
        }
    }

    vec4 col = texel * v_color;
    if (u_flags1.x == 3) {
        // Lift shadow detail gently without raising black or tinting the fog.
        float high = max(col.r, max(col.g, col.b));
        float dark = 1.0 - high;
        if (u_flags0.x != 0) col.rgb *= 1.0 + 0.86 * dark * dark * dark / (1.0 + 3.0 * high);
        float glow = max(1.0 - dot(v_lamp.xyz, v_lamp.xyz), 0.0) * v_lamp.w;
        float level = min(v_view_dist, 1.0) - glow;
        float boost = 1.0 + 1.5 * (1.0 - cos(3.14159265 * clamp(-level, 0.0, 1.0)));
        float fog = clamp(level * (16.0 / 15.0), 0.0, 1.0);
        vec3 haze = 1.0 - exp(-u_sw_fog_d3d_end.xyz * fog);
        haze = mix(haze, vec3(1.0), smoothstep(0.9375, 1.0, fog));
        col.rgb = mix(min(col.rgb * boost, vec3(1.0)), u_fog_color_range.xyz, haze);
    } else if (u_flags0.w != 0) {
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
