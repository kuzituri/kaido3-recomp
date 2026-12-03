// Sprite pixel shader. Texture and sampler are in space2, as SDL_GPU expects.
Texture2D<float4> spriteTex : register(t0, space2);
SamplerState spriteSamp : register(s0, space2);

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};

float4 main(PSIn i) : SV_Target0
{
    // Straight (not premultiplied) alpha: the blend is src-alpha / one-minus-src-alpha.
    return spriteTex.Sample(spriteSamp, i.uv) * i.col;
}
