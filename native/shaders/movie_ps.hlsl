// Movie pixel shader: the exact GS field-copy model (native/docs/scenes/title.md section 4; the same
// model as native/tools/compose_title.py but for the position of the samples).
// Output pixel (x, y) of the 640x448 target. Picture A (texture 0) feeds the EVEN output rows and picture B
// (texture 1) the ODD rows; the caller binds the same picture to both when the two fields agree, and a black
// picture where a field is not shown.
//
//   T(x, r)   = picture(x, r) inside the picture, else 0
//   first     = y - 1 and fr = 9 on even rows, y and 1 on odd rows (fr: 4-bit bilinear fraction of the field copy)
//   pass(d)   = (T(x, first+d) * (16 - fr) + T(x, first+d+1) * fr + 8) >> 4              d = 0, 1
//   out       = (pass(0) >> 1) + (pass(1) >> 1)
//
// Position of the samples as PCSX2 draws them (kaido_theater.md, "Films"); the oracle is one column further and, on even
// rows, one row lower.
//
// All arithmetic is integer on the 0..255 values (texels are fetched with Load, so there is no filtering;
// round(texel * 255) recovers the exact byte). The result is written back as value / 255 into an UNORM target.
// Bindings (see sprite_vs.hlsl): A at t0 / s0, B at t1 / s1.

cbuffer SpriteParams : register(b0)
{
    float4 xf;   // see sprite_vs.hlsl
    // Render scale (DESIGN.md 22): x = target pixels per logical pixel, y = the same of texture 0, z = of the depth texture.
    float4 rs;
};

Texture2D<float4> movA : register(t0);
SamplerState movSampA : register(s0);
Texture2D<float4> movB : register(t1);
SamplerState movSampB : register(s1);

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
    nointerpolation float2 mod : TEXCOORD1;
};

static const int kW = 640;
static const int kH = 448;

// Byte values of picture texel (sx, sy) from A or B; zero outside the picture.
int3 tap(bool useB, int sx, int sy)
{
    if (sx >= kW || sy < 0 || sy >= kH) return int3(0, 0, 0);
    const float4 t = useB ? movB.Load(int3(sx, sy, 0)) : movA.Load(int3(sx, sy, 0));
    return (int3)round(t.rgb * 255.0);
}

float3 field_copy(int x, int y)
{
    const bool useB = (y & 1) == 1;
    const int fr = useB ? 1 : 9;
    const int first = useB ? y : y - 1;
    int3 acc = int3(0, 0, 0);
    [unroll]
    for (int d = 0; d < 2; ++d)
    {
        const int3 p0 = tap(useB, x, first + d);
        const int3 p1 = tap(useB, x, first + d + 1);
        const int3 v = (p0 * (16 - fr) + p1 * fr + 8) >> 4;
        acc += v >> 1;
    }
    return clamp(acc, 0, 255) / 255.0;
}

float4 main(PSIn i) : SV_Target0
{
    if (rs.x <= 1.0) return float4(field_copy((int)floor(i.pos.x), (int)floor(i.pos.y)), 1.0);
    // Larger target: the 640 x 448 picture, enlarged bilinearly.
    const float2 p = i.pos.xy / rs.x - 0.5, fl = floor(p), a = p - fl;
    const int2 p0 = clamp(int2(fl), int2(0, 0), int2(kW - 1, kH - 1)), p1 = clamp(int2(fl) + 1, int2(0, 0), int2(kW - 1, kH - 1));
    return float4(lerp(lerp(field_copy(p0.x, p0.y), field_copy(p1.x, p0.y), a.x),
                       lerp(field_copy(p0.x, p1.y), field_copy(p1.x, p1.y), a.x), a.y), 1.0);
}
