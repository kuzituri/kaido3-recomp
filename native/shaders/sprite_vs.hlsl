// Sprite vertex shader. Pixel coordinates in, NDC out.
// Binding convention of all shaders here: everything in space0, vertex uniforms b0, pixel uniforms b1, textures t0 / t1 and samplers
// s0 / s1. The SPIR-V bindings come from the -fvk-*-shift options of compile_shaders.ps1 (NVRHI's default VulkanBindingOffsets: t 0,
// s 128, b 256). NVRHI's D3D12 input layout uses the semantic index for array elements only, so each vertex input has its own name.

cbuffer SpriteParams : register(b0)
{
    // xy = scale (2/W, -2/H), zw = offset (-1, 1): maps pixels (top-left origin) to NDC.
    float4 xf;
};

// INA position, INB uv, INC colour, IND GS modulate factors (even row, odd row).
struct VSIn
{
    float2 pos : INA;
    float2 uv  : INB;
    float4 col : INC;
    float2 mod : IND;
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
