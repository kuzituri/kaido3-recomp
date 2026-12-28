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
    float4 t = spriteTex.Sample(spriteSamp, i.uv);
    if (rs.w > 0.5)
    {
        // Onto the window: a picture with more pixels than its place is averaged, not only read at one point (SSAA).
        float2 size;
        spriteTex.GetDimensions(size.x, size.y);
        const float2 dx = ddx(i.uv), dy = ddy(i.uv);
        const int n = clamp((int)ceil(max(length(dx * size), length(dy * size)) * 0.5 - 0.05), 1, 6);
        if (n > 1)
        {
            t = 0.0;
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x)
                    t += spriteTex.SampleLevel(spriteSamp, i.uv + dx * ((x + 0.5) / n - 0.5) + dy * ((y + 0.5) / n - 0.5), 0);
            t /= n * n;
        }
    }
    const float M = (((uint)(i.pos.y / rs.x)) & 1u) == 0u ? i.mod.x : i.mod.y;
    const float3 c = round(t.rgb * 255.0);
    const float3 m = min(255.0, floor(c * M / 128.0));
    return float4(m / 255.0 * i.col.rgb, t.a * i.col.a);
}
