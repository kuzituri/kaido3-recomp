// Sprite pixel shader. Bindings: see sprite_vs.hlsl.

cbuffer SpriteParams : register(b0)
{
    float4 xf;   // see sprite_vs.hlsl
    // Render scale (DESIGN.md 22): x = target pixels per logical pixel, y = the same of texture 0, z = of the depth texture.
    float4 rs;
};

Texture2D<float4> spriteTex : register(t0);
SamplerState spriteSamp : register(s0);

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
    const float M = (((uint)(i.pos.y / rs.x)) & 1u) == 0u ? i.mod.x : i.mod.y;
    const float3 c = round(t.rgb * 255.0);
    const float3 m = min(255.0, floor(c * M / 128.0));
    return float4(m / 255.0 * i.col.rgb, t.a * i.col.a);
}
