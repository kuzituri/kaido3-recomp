// GS-model vertex shader (LOAD SYSTEM DATA passes). Pixel coordinates of the target in, NDC out; the texture
// coordinates arrive already normalised. Binding convention as in sprite_vs.hlsl.

cbuffer GsParams : register(b0)
{
    // xy = scale (2/W, -2/H), zw = offset (-1, 1): maps pixels (top-left origin) to NDC.
    float4 xf;
};

// INA position, INB uv, INC colour, IND flags.
struct VSIn
{
    float2 pos   : INA;
    float2 uv    : INB;
    float4 col   : INC;
    float  flags : IND;
};

struct VSOut
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float4 col   : COLOR0;
    nointerpolation float flags : TEXCOORD1;
};

VSOut main(VSIn i)
{
    VSOut o;
    o.pos = float4(i.pos * xf.xy + xf.zw, 0.0, 1.0);
    o.uv = i.uv;
    o.col = i.col;
    o.flags = i.flags;
    return o;
}
