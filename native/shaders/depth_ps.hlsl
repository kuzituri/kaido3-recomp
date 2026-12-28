// MSAA: sample 0 of the multisampled depth, for the shaders that read the depth (sun, lens flares).
#include "post.hlsli"
Texture2DMS<float> src : register(t0);

float main(float4 pos : SV_Position) : SV_Depth
{
    return src.Load(int2(pos.xy), 0);
}
