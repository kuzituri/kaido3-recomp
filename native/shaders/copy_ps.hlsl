// MSAA: a picture copied into every sample of the multisampled target.
#include "post.hlsli"
Texture2D<float4> src : register(t0);

float4 main(float4 pos : SV_Position) : SV_Target0
{
    return src.Load(int3(pos.xy, 0));
}
