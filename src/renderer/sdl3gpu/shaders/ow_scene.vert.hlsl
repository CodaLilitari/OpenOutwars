/* SDL3 GPU API Scene Vertex Shader (HLSL SM 6.0 -> DXIL for D3D12).
 * SDL3 DXIL binding convention:
 *   - vertex inputs: TEXCOORD0..TEXCOORD3
 *   - vertex uniform buffers: register(b0, space1) */

cbuffer SceneVertUBO : register(b0, space1) {
    column_major float4x4 u_mvp;
    float2 u_viewport;
    int    u_is_screen_space;
    int    u_pad0;
    float4 u_lamp;
    float4 u_light;
};

struct VSInput {
    float4 a_pos       : TEXCOORD0;
    float2 a_uv        : TEXCOORD1;
    float4 a_color     : TEXCOORD2;
    float  a_view_dist : TEXCOORD3;
};

struct VSOutput {
    float4 position    : SV_Position;
    float2 v_uv        : TEXCOORD0;
    float4 v_color     : TEXCOORD1;
    float  v_view_dist : TEXCOORD2;
    float4 v_lamp      : TEXCOORD3;
};

VSOutput main(VSInput inp) {
    VSOutput o;
    o.v_uv = inp.a_uv;
    o.v_color = inp.a_color;
    o.v_view_dist = inp.a_view_dist;
    o.v_lamp = float4(0, 0, 0, 0);
    if (u_is_screen_space == 2) {
        float4 clip = mul(u_mvp, float4(inp.a_pos.xyz, 1.0));
        clip.z = inp.a_pos.w * clip.w;
        o.position = clip;
        o.v_lamp = float4((inp.a_pos.xyz - u_lamp.xyz) * u_light.x, u_light.y);
    } else if (u_is_screen_space != 0) {
        float nx = (inp.a_pos.x / max(u_viewport.x, 1.0)) * 2.0 - 1.0;
        float ny = 1.0 - (inp.a_pos.y / max(u_viewport.y, 1.0)) * 2.0;
        float nz = saturate(inp.a_pos.z);
        o.position = float4(nx, ny, nz, 1.0);
    } else {
        float4 clip = mul(u_mvp, float4(inp.a_pos.xyz, 1.0));
        /* Remap OpenGL [-1, +1] clip Z to D3D12/Vulkan [0, +1] clip Z. */
        clip.z = 0.5 * (clip.z + clip.w);
        o.position = clip;
    }
    return o;
}
