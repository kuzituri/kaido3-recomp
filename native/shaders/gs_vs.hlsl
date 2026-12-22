// GS-model vertex shader (LOAD SYSTEM DATA passes). Pixel coordinates of the target in, NDC out; the texture
// coordinates arrive already normalised. Binding convention as in sprite_vs.hlsl.
#include "bindings.hlsli"

VS_UNIFORMS
cbuffer GsParams : REG_VS_UNIFORMS
{
    // xy = scale (2/W, -2/H), zw = offset (-1, 1): maps pixels (top-left origin) to NDC.
    float4 xf;
};

// SDL_GPU names vertex inputs TEXCOORD<location> on D3D12: 0 = position, 1 = uv, 2 = colour, 3 = flags.
struct VSIn
{
    float2 pos   : VIN0;
    float2 uv    : VIN1;
    float4 col   : VIN2;
    float  flags : VIN3;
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
