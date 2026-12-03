// Sprite vertex shader. Pixel coordinates in, NDC out.
// Binding convention for SDL_GPU: vertex uniform buffers are b0 in space1. For SPIR-V the same
// slot is set 1, binding 0 (SDL_gpu.h, SDL_CreateGPUPipeline: vertex uniforms in set 1).
[[vk::binding(0, 1)]]
cbuffer SpriteParams : register(b0, space1)
{
    // xy = scale (2/W, -2/H), zw = offset (-1, 1): maps pixels (top-left origin) to NDC.
    float4 xf;
};

// SDL_GPU names every vertex input TEXCOORD<location> on D3D12: 0 = position, 1 = uv, 2 = colour,
// 3 = GS modulate factors (even row, odd row).
struct VSIn
{
    float2 pos : TEXCOORD0;
    float2 uv  : TEXCOORD1;
    float4 col : TEXCOORD2;
    float2 mod : TEXCOORD3;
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
