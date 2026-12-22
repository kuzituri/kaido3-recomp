#define ZGRID 16.0
// 3D model pixel shader (GARAGE car). The colour arrives as GS colour bytes (model_vs.hlsl). Output:
//   textured:   rgb = texel.rgb * col.rgb / 128, a = texel.a * col.a / 128   (GS MODULATE, 1.0 = 128)
//   untextured: rgb = col.rgb / 255,              a = col.a / 128           (Gouraud colour, As / 128)
// Output alpha is As / 128 so the blend states of the renderer (SRC_ALPHA) use the GS alpha directly (audit 11.3,
// garage_render.md 2.2). COLCLAMP = 1: the result is saturated.
//
// Fragment uniforms in space3 (set 3 for SPIR-V, the SDL_GPU convention for fragment uniform buffers).
#include "bindings.hlsli"

PS_UNIFORMS
cbuffer ModelPsParams : REG_PS_UNIFORMS
{
    float4 flags;              // x = textured (sample the texture), y = alpha-key AREF (0 = none),
                               // z = 1 / 2: blend kPremul for a texture with raw CLUT alpha (0..255, 128 = 1.0), w unused
    float4 fogc;               // FOGCOL rgb (0..255)
};

// Texture and sampler in space2 (set 2 for SPIR-V), as in gs_ps.hlsl.
TEXTURE_SLOT(0)
Texture2D<float4> modelTex : REG_T(0);
TEXTURE_SLOT(0)
SamplerState modelSamp : REG_S(0);

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
    noperspective float fogf : TEXCOORD1;
};

// GS fog: Cv = (F Cs + (255 - F) FOGCOL) / 256
float3 fogged(float3 c, float f)
{
    return f < 254.5 ? (c * 255.0 * f + fogc.rgb * (255.0 - f)) / (256.0 * 255.0) : c;
}

float4 shade(PSIn i)
{
    float4 c;
    if (flags.x > 0.5)
    {
        const float4 t = modelTex.Sample(modelSamp, i.uv);
        c.rgb = t.rgb * i.col.rgb / 128.0;
        c.a = t.a * i.col.a / 128.0;
        if (flags.z > 0.5)
        {
            // As may reach 255 / 128. 1: Cs As + Cd (1 - As), where a negative 1 - As counts as 0; 2: Cs As + Cd.
            if (flags.z > 1.5)
            {
                // Integer steps of the GS: many faint layers are added, and what each one loses is visible.
                const float e = 1.0 / 256.0;   // keeps exact products from falling to the integer below
                const float3 cs = floor(fogged(floor(min(t.rgb * 255.0 * i.col.rgb / 128.0, 255.0) + e) / 255.0, i.fogf) * 255.0 + e);
                const float av = floor(min(t.a * 255.0 * i.col.a / 128.0, 255.0) + e);
                return float4(saturate(floor(cs * av / 128.0 + e) / 255.0), 0.0);
            }
            const float as = min(t.a * 255.0 * i.col.a / 128.0, 255.0) / 128.0;
            c.rgb = fogged(min(c.rgb, 1.0), i.fogf) * as;
            c.a = as;
            return saturate(c);
        }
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
    c = saturate(c);
    c.rgb = fogged(c.rgb, i.fogf);
    return c;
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
