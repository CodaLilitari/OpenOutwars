/* SDL3 GPU API 2D Overlay / Movie Quad Vertex Shader (HLSL SM 6.0 -> DXIL). */

struct VSInput {
    float2 a_pos : TEXCOORD0;
    float2 a_uv  : TEXCOORD1;
};

struct VSOutput {
    float4 position : SV_Position;
    float2 v_uv     : TEXCOORD0;
};

VSOutput main(VSInput inp) {
    VSOutput o;
    o.v_uv = inp.a_uv;
    o.position = float4(inp.a_pos, 0.0, 1.0);
    return o;
}
