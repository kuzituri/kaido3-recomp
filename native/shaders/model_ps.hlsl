#define ZGRID 16.0
// 3D model pixel shader (GARAGE car). The colour arrives as GS colour bytes (model_vs.hlsl). Output:
//   textured:   rgb = texel.rgb * col.rgb / 128, a = texel.a * col.a / 128   (GS MODULATE, 1.0 = 128)
//   untextured: rgb = col.rgb / 255,              a = col.a / 128           (Gouraud colour, As / 128)
// Output alpha is As / 128 so the blend states of the renderer (SRC_ALPHA) use the GS alpha directly (audit 11.3,
// garage_render.md 2.2). COLCLAMP = 1: the result is saturated.
//
// Bindings: see sprite_vs.hlsl.

cbuffer ModelPsParams : register(b1)
{
    float4 flags;              // x = textured (sample the texture), y = alpha-key AREF (0 = none),
                               // z = 1 / 2: blend kPremul for a texture with raw CLUT alpha (0..255, 128 = 1.0), w = 1: fogc itself
    float4 fogc;               // FOGCOL rgb (0..255); flags.w: the output, 1.0 = 255
};

Texture2D<float4> modelTex : register(t0);
SamplerState modelSamp : register(s0);

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    noperspective float4 col : COLOR0;
    noperspective float fogf : TEXCOORD1;
#ifdef TAA
    float3 now : TEXCOORD5;
    float3 was : TEXCOORD6;
#endif
};

#ifdef TAA
float2 movement(float3 now, float3 was)
{
    return was.z > 0.0 ? was.xy / was.z - now.xy / now.z : float2(10000.0, 0.0);
}
#endif


// GS fog: Cv = (F Cs + (255 - F) FOGCOL) / 256
float3 fogged(float3 c, float f)
{
    return f < 254.5 ? (c * 255.0 * f + fogc.rgb * (255.0 - f)) / (256.0 * 255.0) : c;
}

// The GS keeps whole bytes and drops the fraction after every step (the offset keeps exact products).
float3 gs_byte(float3 c)
{
    return floor(c * 255.0 + 1.0 / 256.0) / 255.0;
}

float4 shade(PSIn i)
{
    if (flags.w > 0.5) return fogc;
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
            const float as = floor(min(t.a * 255.0 * i.col.a / 128.0, 255.0) + 1.0 / 256.0) / 128.0;
            // Cd + floor((Cs - Cd) As): the target rounds to the nearest byte, so half a step less gives the floor.
            c.rgb = gs_byte(fogged(gs_byte(min(c.rgb, 1.0)), i.fogf)) * as - 0.498 / 255.0;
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
    c.rgb = gs_byte(fogged(gs_byte(c.rgb), i.fogf));
    return c;
}

struct PSOut
{
    float4 col : SV_Target0;
#ifdef TAA
    float2 move : SV_Target1;
#endif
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
#ifdef TAA
    o.move = movement(i.now, i.was);
#endif
    return o;
}
