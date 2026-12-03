// Opening-movie pixel shader (native/docs/scenes/opening_movie.md sections 2 and 4).
// Output pixel (x, y) of the 640x448 target: picture A (picture k) and picture B (picture k+1) are RGBA8
// textures holding the RGB of the decoded pictures. On odd vsyncs (mod.x = 1) the rows with odd y read
// picture B, the others picture A; the even vsyncs read A only. The fixed 4x4 kernel and bias of
// compose_movie.py are applied to the 0..255 values of the selected picture, then rounded and clamped.
// Pictures are read with Load (integer texel coordinates, clamped to the picture), so no filtering.
// Texture and sampler pairs are in space2, as SDL_GPU expects (see sprite_ps.hlsl): A at slot 0, B at 1.
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
Texture2D<float4> movA : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
SamplerState movSampA : register(s0, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
Texture2D<float4> movB : register(t1, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
SamplerState movSampB : register(s1, space2);

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
    nointerpolation float2 mod : TEXCOORD1;
};

static const int kW = 640;
static const int kH = 448;

// Kernel rows dy = -1..2 (first index dy + 1), columns dx = -1..2 (second index dx + 1).
static const float kK[4][4] = {
    { -0.002, -0.020, -0.008, -0.009 },
    {  0.042,  0.030,  0.392,  0.049 },
    { -0.075, -0.018,  0.428, -0.081 },
    {  0.031,  0.010,  0.191,  0.038 },
};
static const float kBias = -0.302;

float4 main(PSIn i) : SV_Target0
{
    const int x = (int)floor(i.pos.x);
    const int y = (int)floor(i.pos.y);
    const bool useB = (i.mod.x > 0.5) && ((y & 1) == 1);
    float3 acc = float3(kBias, kBias, kBias);
    [unroll]
    for (int dy = -1; dy <= 2; ++dy)
    {
        [unroll]
        for (int dx = -1; dx <= 2; ++dx)
        {
            const int sx = clamp(x + dx, 0, kW - 1);
            const int sy = clamp(y + dy, 0, kH - 1);
            const float3 a = movA.Load(int3(sx, sy, 0)).rgb;
            const float3 b = movB.Load(int3(sx, sy, 0)).rgb;
            const float3 s = round((useB ? b : a) * 255.0);
            acc += kK[dy + 1][dx + 1] * s;
        }
    }
    const float3 v = clamp(floor(acc + 0.5), 0.0, 255.0);
    return float4(v / 255.0, 1.0);
}
