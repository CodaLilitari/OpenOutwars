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
    int4   u_flags0;          /* x=use_tex, y=alpha_test, z=half_texel, w=fog_enabled */
    int4   u_flags1;          /* x=fog_mode, y=dither_16bit, z=0, w=0 */
};

struct PSInput {
    float4 position    : SV_Position;
    float2 v_uv        : TEXCOORD0;
    float4 v_color     : TEXCOORD1;
    float  v_view_dist : TEXCOORD2;
};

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
        texel = u_tex.Sample(u_samp, uv);
        if (u_flags0.y != 0 && texel.a < 0.5) {
            discard;
        }
    }

    float4 col = texel * inp.v_color;
    if (u_flags0.w != 0) {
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
