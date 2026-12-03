// Sprite pixel shader. Texture and sampler are in space2, as SDL_GPU expects. For SPIR-V, SDL_GPU
// wants set 2 with COMBINED image samplers (SDL_gpu.h, graphics pipeline resource sets), so the
// texture and sampler are declared as one combined pair at set 2, binding 0.
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
Texture2D<float4> spriteTex : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
SamplerState spriteSamp : register(s0, space2);

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
    nointerpolation float2 mod : TEXCOORD1;
};

float4 main(PSIn i) : SV_Target0
{
    // Texel channels as 8-bit integers, then the GS modulate out = min(255, (c * M) >> 7) with M
    // picked by the output row parity (SV_Position.y is row + 0.5; row 0 is even, as in compose_boot.py).
    // M = 128 leaves the texel unchanged. Straight (not premultiplied) alpha: src-alpha blend.
    const float4 t = spriteTex.Sample(spriteSamp, i.uv);
    const float M = (((uint)i.pos.y) & 1u) == 0u ? i.mod.x : i.mod.y;
    const float3 c = round(t.rgb * 255.0);
    const float3 m = min(255.0, floor(c * M / 128.0));
    return float4(m / 255.0 * i.col.rgb, t.a * i.col.a);
}
