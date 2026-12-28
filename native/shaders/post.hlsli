// Full-target passes of the anti-aliasing (DESIGN.md 23). One triangle covers the target; the pixel shaders use SV_Position only.
// Bindings: see sprite_vs.hlsl.
cbuffer PostParams : register(b0)
{
    float4 post;   // xy = 1 / size of the target in pixels, z = render scale, w = 1: there is a picture of the frame before
};
