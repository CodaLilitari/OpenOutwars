/* SDL3 GPU API 2D Overlay / Movie Quad Pixel Shader (HLSL SM 6.0 -> DXIL). */

Texture2D    u_tex  : register(t0, space2);
SamplerState u_samp : register(s0, space2);

struct PSInput {
    float4 position : SV_Position;
    float2 v_uv     : TEXCOORD0;
};

float4 main(PSInput inp) : SV_Target0 {
    return u_tex.Sample(u_samp, inp.v_uv);
}
