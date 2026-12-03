// Movie pixel shader: the exact GS field-copy model (native/docs/scenes/title.md section 4; the same
// model as native/tools/compose_title.py, bit-exact against the oracle for 00_OP and 01_TITLE).
// Output pixel (x, y) of the 640x448 target. Picture A (texture 0) feeds the EVEN output rows and picture B
// (texture 1) the ODD rows; the caller binds the same picture to both when the two fields agree, and a black
// picture where a field is not shown.
//
//   T(x, r)   = picture(x + 1, r) for x + 1 < 640 and 0 <= r < 448, else 0      (one column shift, no blur)
//   fr        = 9 on even rows, 1 on odd rows (4-bit bilinear fraction of the field copy)
//   pass(d)   = (T(x, y+d) * (16 - fr) + T(x, y+d+1) * fr + 8) >> 4              d = 0, 1
//   out       = (pass(0) >> 1) + (pass(1) >> 1)
//
// All arithmetic is integer on the 0..255 values (texels are fetched with Load, so there is no filtering;
// round(texel * 255) recovers the exact byte). The result is written back as value / 255 into an UNORM target.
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

// Byte values of picture texel (sx, sy) from A or B; zero outside the picture (column 640 and rows outside).
int3 tap(bool useB, int sx, int sy)
{
    if (sx >= kW || sy < 0 || sy >= kH) return int3(0, 0, 0);
    const float4 t = useB ? movB.Load(int3(sx, sy, 0)) : movA.Load(int3(sx, sy, 0));
    return (int3)round(t.rgb * 255.0);
}

float4 main(PSIn i) : SV_Target0
{
    const int x = (int)floor(i.pos.x);
    const int y = (int)floor(i.pos.y);
    const bool useB = (y & 1) == 1;
    const int fr = useB ? 1 : 9;
    int3 acc = int3(0, 0, 0);
    [unroll]
    for (int d = 0; d < 2; ++d)
    {
        const int3 p0 = tap(useB, x + 1, y + d);
        const int3 p1 = tap(useB, x + 1, y + d + 1);
        const int3 v = (p0 * (16 - fr) + p1 * fr + 8) >> 4;
        acc += v >> 1;
    }
    return float4(clamp(acc, 0, 255) / 255.0, 1.0);
}
