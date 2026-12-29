/* SDL3 GPU API Scene Pixel Shader (HLSL SM 6.0 -> DXIL for D3D12).
 * SDL3 DXIL binding convention:
 *   - pixel textures/samplers: register(t0, space2) / register(s0, space2)
 *   - pixel uniform buffers:   register(b0, space3) */

Texture2D    u_tex  : register(t0, space2);
SamplerState u_samp : register(s0, space2);

cbuffer SceneFragUBO : register(b0, space3) {
    float4 u_fog_color_range; /* xyz = fog_color, w = fog_range */
    float4 u_sw_fog_d3d_end;  /* xyz = sw_fog_factor, w = d3d_fog_end */
    float4 u_tex_viewport;    /* xy = tex_size, zw = viewport_size */
    int4   u_flags0;          /* x=texture (0 off, 1 native, 2 anisotropic), y=alpha_test, z=half_texel, w=fog_enabled */
    int4   u_flags1;          /* x=fog_mode, y=dither_16bit, z=0, w=0 */
};

struct PSInput {
    float4 position    : SV_Position;
    float2 v_uv        : TEXCOORD0;
    float4 v_color     : TEXCOORD1;
    float  v_view_dist : TEXCOORD2;
    float4 v_lamp      : TEXCOORD3;
};

// Use the principal axes of the UV footprint to place up to 16 trilinear
// samples. Use the same tap pattern on all three backends.
float4 surface(float2 uv, float2 size) {
    float2 x = ddx(uv) * size, y = ddy(uv) * size;
    float a = x.x*x.x + y.x*y.x;
    float b = x.x*x.y + y.x*y.y;
    float c = x.y*x.y + y.y*y.y;
    float major2 = 0.5 * (a + c + length(float2(a - c, 2.0*b)));
    if (major2 <= 1.0) return u_tex.SampleLevel(u_samp, uv, 0.0);

    float major = sqrt(major2);
    float minor = abs(x.x*y.y - x.y*y.x) / major;
    float width = max(max(minor, 1.0), major / 16.0);
    float lod = log2(width);
    float last = floor(log2(min(size.x, size.y)) + 1e-6);
    float2 delta;
    int taps;
    if (lod >= last) {
        // The final populated mip is a single row or column. Average
        // along the remaining axis without accessing unfilled levels.
        float2 dims = floor(size * exp2(-last) + 1e-6);
        if (max(dims.x, dims.y) <= 1.0) return u_tex.SampleLevel(u_samp, uv, last);
        delta = dims.x > 1.0 ? float2(min(1.0, sqrt(a) / size.x), 0.0)
                            : float2(0.0, min(1.0, sqrt(c) / size.y));
        taps = int(clamp(ceil(dot(delta, dims)), 1.0, 16.0));
        lod = last;
    } else {
        float extent = sqrt(max(major2 - width*width, 0.0));
        if (extent < 0.01*width) return u_tex.SampleLevel(u_samp, uv, lod);
        float2 axis = a >= c ? float2(major2 - c, b) : float2(b, major2 - a);
        delta = axis * (extent / max(length(axis), 1e-12)) / size;
        taps = int(clamp(ceil(major / width), 1.0, 16.0));
    }

    float4 color = float4(0.0, 0.0, 0.0, 0.0);
    for (int i = 0; i < taps; i++) {
        float2 pos = uv + delta * ((float(i) + 0.5) / float(taps) - 0.5);
        color += u_tex.SampleLevel(u_samp, pos, lod);
    }
    return color / float(taps);
}

float bayer4x4(float2 frag_xy) {
    int x = ((int)floor(frag_xy.x)) & 3;
    int y = ((int)floor(frag_xy.y)) & 3;
    int b0 = ((x & 1) << 1) | ((x ^ y) & 1);
    int b1 = (((x >> 1) & 1) << 1) | (((x ^ y) >> 1) & 1);
    return ((float)((b0 << 2) | b1) + 0.5) / 16.0 - 0.5;
}

float4 main(PSInput inp) : SV_Target0 {
    float4 texel = float4(1.0, 1.0, 1.0, 1.0);
    if (u_flags0.x != 0) {
        float2 uv = inp.v_uv;
        float2 tex_size = u_tex_viewport.xy;
        if (u_flags0.z != 0 && tex_size.x > 1.0 && tex_size.y > 1.0) {
            float2 span = (tex_size - float2(1.0, 1.0)) / tex_size;
            float2 bias = float2(0.5, 0.5) / tex_size;
            uv = saturate(uv) * span + bias;
        }
        texel = u_flags0.x == 2 ? surface(uv, tex_size) : u_tex.Sample(u_samp, uv);
        if (u_flags1.x == 3 && u_flags0.y == 0) {
            // Only magnified, opaque texels. Leave mip and cutout edges alone.
            float2 t = uv * tex_size;
            float span = max(length(ddx(t)), length(ddy(t)));
            if (span < 1.0) {
                float2 h = float2(0.8, 0.0) / tex_size;
                float2 v = float2(0.0, 0.8) / tex_size;
                float3 avg = 0.25 * (u_tex.SampleLevel(u_samp, uv - h, 0.0).rgb + u_tex.SampleLevel(u_samp, uv + h, 0.0).rgb +
                                   u_tex.SampleLevel(u_samp, uv - v, 0.0).rgb + u_tex.SampleLevel(u_samp, uv + v, 0.0).rgb);
                float3 edge = clamp((texel.rgb - avg) * 0.43, -0.042, 0.042);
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

    float4 col = texel * inp.v_color;
    if (u_flags1.x == 3) {
        // Lift shadow detail gently without raising black or tinting the fog.
        float high = max(col.r, max(col.g, col.b));
        float dark = 1.0 - high;
        if (u_flags0.x != 0) col.rgb *= 1.0 + 0.86 * dark * dark * dark / (1.0 + 3.0 * high);
        float glow = max(1.0 - dot(inp.v_lamp.xyz, inp.v_lamp.xyz), 0.0) * inp.v_lamp.w;
        float level = min(inp.v_view_dist, 1.0) - glow;
        float boost = 1.0 + 1.5 * (1.0 - cos(3.14159265 * clamp(-level, 0.0, 1.0)));
        float fog = clamp(level * (16.0 / 15.0), 0.0, 1.0);
        float3 haze = 1.0 - exp(-u_sw_fog_d3d_end.xyz * fog);
        haze = lerp(haze, float3(1.0, 1.0, 1.0), smoothstep(0.9375, 1.0, fog));
        col.rgb = lerp(min(col.rgb * boost, float3(1.0, 1.0, 1.0)), u_fog_color_range.xyz, haze);
    } else if (u_flags0.w != 0) {
        if (u_flags1.x == 1) {
            float3 rate = u_sw_fog_d3d_end.xyz * 0.5;
            float3 f = saturate((inp.v_view_dist * rate) / max(u_fog_color_range.w, 0.001));
            col.rgb = lerp(col.rgb, u_fog_color_range.xyz, f);
        } else {
            float f = saturate(inp.v_view_dist / max(u_sw_fog_d3d_end.w, 0.001));
            col.rgb = lerp(col.rgb, u_fog_color_range.xyz, f);
        }
    }

    if (u_flags1.y != 0) {
        /* Flip Y into GL bottom-up phase so 4x4 Bayer dithering matches GL3 & Vulkan. */
        float2 dither_xy = float2(inp.position.x, u_tex_viewport.w - inp.position.y);
        float d = bayer4x4(dither_xy);
        float3 q = float3(31.0, 63.0, 31.0);
        col.rgb = saturate(floor(col.rgb * q + d + 0.5) / q);
    }

    return col;
}
