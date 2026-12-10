#define ZGRID 16.0
// 3D model pixel shader (GARAGE car). The colour arrives as GS colour bytes (model_vs.hlsl). Output:
//   textured:   rgb = texel.rgb * col.rgb / 128, a = texel.a * col.a / 128   (GS MODULATE, 1.0 = 128)
//   untextured: rgb = col.rgb / 255,              a = col.a / 128           (Gouraud colour, As / 128)
// Output alpha is As / 128 so the blend states of the renderer (SRC_ALPHA) use the GS alpha directly (audit 11.3,
// garage_render.md 2.2). COLCLAMP = 1: the result is saturated.
//
// Fragment uniforms in space3 (set 3 for SPIR-V, the SDL_GPU convention for fragment uniform buffers).
[[vk::binding(0, 3)]]
cbuffer ModelPsParams : register(b0, space3)
{
    float4 flags;              // x = textured (sample the texture), y = alpha-key AREF (0 = none), zw unused
};

// Texture and sampler in space2 (set 2 for SPIR-V), as in gs_ps.hlsl.
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
Texture2D<float4> modelTex : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
SamplerState modelSamp : register(s0, space2);

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};

float4 shade(PSIn i)
{
    float4 c;
    if (flags.x > 0.5)
    {
        const float4 t = modelTex.Sample(modelSamp, i.uv);
        c.rgb = t.rgb * i.col.rgb / 128.0;
        c.a = t.a * i.col.a / 128.0;
        // Alpha key (TEST ATST GREATER AREF, AFAIL KEEP): GS alpha = (At * Av) >> 7 with At = 0..128 (a texel of 255 is 128).
        if (flags.y > 0.5)
        {
            const float at = round(t.a * 128.0);
            if (!(floor(at * i.col.a / 128.0) > flags.y)) discard;
        }
    }
    else
    {
        c.rgb = i.col.rgb / 255.0;
        c.a = i.col.a / 128.0;
        if (flags.y > 0.5 && !(floor(i.col.a) > flags.y)) discard;
    }
    return saturate(c);
}

struct PSOut
{
    float4 col : SV_Target0;
    float depth : SV_Depth;
};

// The GS stores an integer Z per pixel (ZBUF PSMZ16S, ZTST GEQUAL): the vertex Z (16 * zi / 2^24, exact) is interpolated and
// truncated to the GS grid, so equal-Z pixels tie like the GS (later draw wins).
#define Z_UNIT (ZGRID / 16777216.0)
PSOut main(PSIn i)
{
    PSOut o;
    o.depth = floor(i.pos.z * (16777216.0 / ZGRID) + 0.004) * Z_UNIT;
    o.col = shade(i);
    return o;
}
