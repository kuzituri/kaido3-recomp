// Sprite vertex shader. Pixel coordinates in, NDC out.
// Binding convention for SDL_GPU: vertex uniform buffers are b0 in space1. For SPIR-V the same
// slot is set 1, binding 0 (SDL_gpu.h, SDL_CreateGPUPipeline: vertex uniforms in set 1).
#include "bindings.hlsli"

VS_UNIFORMS
cbuffer SpriteParams : REG_VS_UNIFORMS
{
    // xy = scale (2/W, -2/H), zw = offset (-1, 1): maps pixels (top-left origin) to NDC.
    float4 xf;
};

// SDL_GPU names every vertex input TEXCOORD<location> on D3D12: 0 = position, 1 = uv, 2 = colour,
// 3 = GS modulate factors (even row, odd row).
struct VSIn
{
    float2 pos : VIN0;
    float2 uv  : VIN1;
    float4 col : VIN2;
    float2 mod : VIN3;
};

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
    nointerpolation float2 mod : TEXCOORD1;
};

VSOut main(VSIn i)
{
    VSOut o;
    o.pos = float4(i.pos * xf.xy + xf.zw, 0.0, 1.0);
    o.uv = i.uv;
    o.col = i.col;
    o.mod = i.mod;
    return o;
}
