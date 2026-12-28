// GS-model pixel shader. Colours are GS integers in float form (0..255, alpha 0x80 = 1.0). Output is
// straight colour in 0..1 and the GS blend factor As = A/128 as alpha; the pipeline states of
// native/src/render/renderer.cpp make the blend Cs*As + Cd*(1-As) (ALPHA_BLEND), Cs*0.5 (ALPHA_HALF) or
// Cs*0.5 + Cd (ALPHA_ADD).
//
// flags (float, exact small integers):
//   bit 0  textured: MODULATE out = min(255, floor(T * C / 128)) per colour channel, alpha likewise (tcc = RGBA)
//   bit 1  alpha test ATE with ALPHA > 0 (ATST GREATER, AREF 0): fragments with A == 0 are dropped
//   bit 2  GS FIX 0x40 colour factor: output alpha 0.5 (see the half blend states)
//   bit 3  field compose: outputs the field texel of row (y >> 1) for rows of parity bit 4, others dropped
//   bit 4  compose parity (0 = even output rows from the field passed as texture, 1 = odd rows)
//   bit 5  opaque copy: outputs the texel colour with alpha 1 (presents a rendered frame 1:1, mode select)
//   bit 6  GARAGE composite: vertical 3-tap filter of the 640 x 448 3D target, texel fetch at the pixel (GARAGE 3D layer)
//   bit 7  with bit 6: odd-field phase (fbp 140 recipe, rows y, y+1, y+2 with 15/32, 1/2, 1/32); clear = even recipe.
//          Set by --field-phase-odd (dev only); off by default.
//   bit 8  with bit 5: the picture has 5 bits per colour (the mirror of the race)
//   bit 9  only where nothing but the sky is drawn (depth 0): the sun
//   bits 10, 11: see gs_vs.hlsl
//
// Bindings: see sprite_vs.hlsl.

cbuffer GsParams : register(b0)
{
    float4 xf;   // see gs_vs.hlsl
    // Render scale (DESIGN.md 22): x = target pixels per logical pixel, y = the same of texture 0, z = of the depth texture.
    float4 rs;
};

Texture2D<float4> gsTex : register(t0);
SamplerState gsSamp : register(s0);
Texture2D<float> depthTex : register(t1);

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
    nointerpolation float flags : TEXCOORD1;
    nointerpolation float4 range : TEXCOORD2;   // least and greatest uv (DESIGN.md 24)
};

float4 main(PSIn i) : SV_Target0
{
    const uint f = (uint)(i.flags + 0.5);
    if ((f & 512u) != 0u && depthTex.Load(int3(floor(i.pos.xy * (rs.z / rs.x)), 0)) > 0.0) discard;

    if ((f & 32u) != 0u)
    {
        const float3 t = gsTex.Sample(gsSamp, i.uv).rgb;
        return float4((f & 256u) != 0u ? floor(round(t * 255.0) / 8.0) * 8.0 / 255.0 : t, 1.0);
    }

    if ((f & 64u) != 0u)
    {
        // The oracle's composite (garage_render.md 1, 8): two bilinear passes 0.5 Cs + 0.5 Cs one line lower. For the
        // sample position of a field row r (v = 2r + 1/16, bilinear centre -0.5, second pass one line lower) the weights on
        // the 3D target rows (2r - 1, 2r, 2r + 1) are (7/32, 1/2, 9/32). Derived from the recipe numbers, not fitted.
        // Flag 128 (with 64): odd-field phase, the fbp 140 recipe (v0 = 9/16): output row y = 15/32 A(y) + 1/2 A(y+1)
        // + 1/32 A(y+2), rows clamped to 0..447. Default (128 clear) is the even recipe above.
        // Above render scale 1 the three rows are rows of the larger picture, so the filter blurs less.
        const int2 p = int2(floor(i.pos.xy * (rs.y / rs.x)));
        const int ymax = (int)(448.0 * rs.y + 0.5) - 1;
        if ((f & 2048u) != 0u)
        {
            // A picture with clear parts (the course map of the races): the same three rows, each counts by its alpha.
            const float3 w = (f & 128u) != 0u ? float3(15.0, 16.0, 1.0) / 32.0 : float3(7.0, 16.0, 9.0) / 32.0;
            const int y0 = (f & 128u) != 0u ? p.y : p.y - 1;
            const float4 m0 = gsTex.Load(int3(p.x, max(y0, 0), 0));
            const float4 m1 = gsTex.Load(int3(p.x, y0 + 1, 0));
            const float4 m2 = gsTex.Load(int3(p.x, y0 + 2, 0));
            const float3 k = w * float3(m0.a, m1.a, m2.a);
            const float sum = k.x + k.y + k.z;
            if (sum <= 0.0) discard;
            return float4((m0.rgb * k.x + m1.rgb * k.y + m2.rgb * k.z) / sum, sum * (127.0 / 128.0));
        }
        if ((f & 128u) != 0u)
        {
            const float3 o0 = gsTex.Load(int3(p.x, p.y, 0)).rgb;
            const float3 o1 = gsTex.Load(int3(p.x, min(p.y + 1, ymax), 0)).rgb;
            const float3 o2 = gsTex.Load(int3(p.x, min(p.y + 2, ymax), 0)).rgb;
            return float4(o0 * (15.0 / 32.0) + o1 * 0.5 + o2 * (1.0 / 32.0), 1.0);
        }
        const float3 c0 = gsTex.Load(int3(p.x, max(p.y - 1, 0), 0)).rgb;
        const float3 c1 = gsTex.Load(int3(p.x, p.y, 0)).rgb;
        const float3 c2 = gsTex.Load(int3(p.x, min(p.y + 1, ymax), 0)).rgb;
        return float4(c0 * (7.0 / 32.0) + c1 * 0.5 + c2 * (9.0 / 32.0), 1.0);
    }

    if ((f & 8u) != 0u)
    {
        // Presented frame: the 224-row field keeps the texel of row (y >> 1); the other parity is dropped.
        if (rs.x > 1.0)
        {
            // Larger target: the rows of the two fields blend into each other instead of alternating. The even op is drawn first and
            // covers everything, the odd op lies over it with the bilinear weight of its rows.
            const float yl = i.pos.y / rs.x - 0.5, r0 = floor(yl), fr = yl - r0;
            const bool mine = ((uint)(r0 + 2.0) & 1u) == ((f >> 4) & 1u);
            const float r = clamp(mine ? r0 : r0 + 1.0, 0.0, 447.0);
            const float3 t = gsTex.Sample(gsSamp, float2(i.pos.x / rs.x / 640.0, (floor(r * 0.5) + 0.5) / 224.0)).rgb;
            return float4(t, ((f >> 4) & 1u) != 0u ? (mine ? 1.0 - fr : fr) : 1.0);
        }
        const uint row = (uint)floor(i.pos.y);
        if ((row & 1u) != ((f >> 4) & 1u)) discard;
        const float2 uv = float2((floor(i.pos.x) + 0.5) / 640.0, ((float)(row >> 1) + 0.5) / 224.0);
        return float4(gsTex.Sample(gsSamp, uv).rgb, 1.0);
    }

    float3 c = i.col.rgb;
    float  a = i.col.a;
    if ((f & 1u) != 0u)
    {
        // Texel channels as 8-bit integers, then the GS MODULATE (tcc = 1, tfx = 0).
        const float4 t = round(gsTex.Sample(gsSamp, clamp(i.uv, i.range.xy, i.range.zw)) * 255.0);
        c = min(255.0, floor(t.rgb * c / 128.0));
        a = min(255.0, floor(t.a * a / 128.0));
    }
    if ((f & 2u) != 0u && a <= 0.0) discard;
    const float as = (f & 4u) != 0u ? 0.5 : a / 128.0;
    // The GS blend floors its result ((Cs - Cd) * A >> 7) + Cd, the render target rounds to nearest. For a
    // partly transparent source the offset -0.5 / As on the colour gives -0.5 on the blended result, so the
    // rounding lands on the GS value (black fade and opaque sources are unaffected).
    if (as > 0.0 && as < 1.0) c = max(c - 0.5 / as, 0.0);
    return float4(c / 255.0, as);
}
