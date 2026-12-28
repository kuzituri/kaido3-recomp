// TAA: this frame, whose camera is moved by a part of a pixel, joined with the picture of the frames before. That picture is read where
// the pixel was (movement written by the *_taa_ps shaders) and held within the colours around the pixel, so that nothing trails behind.
#include "post.hlsli"
Texture2D<float4> cur : register(t0);
Texture2D<float4> old : register(t1);
Texture2D<float2> move : register(t2);   // logical pixels to the position in the frame before; 10000 = not known
SamplerState samp : register(s0);

// Catmull-Rom with 5 bilinear reads (corners left out).
float3 history(float2 p)
{
    const float2 c = floor(p - 0.5) + 0.5, f = p - c;
    const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f), w12 = w1 + w2;
    const float2 p0 = (c - 1.0) * post.xy, p3 = (c + 2.0) * post.xy, p12 = (c + w2 / w12) * post.xy;
    float4 s = float4(old.SampleLevel(samp, p12, 0).rgb, 1.0) * (w12.x * w12.y);
    s += float4(old.SampleLevel(samp, float2(p12.x, p0.y), 0).rgb, 1.0) * (w12.x * w0.y);
    s += float4(old.SampleLevel(samp, float2(p12.x, p3.y), 0).rgb, 1.0) * (w12.x * w3.y);
    s += float4(old.SampleLevel(samp, float2(p0.x, p12.y), 0).rgb, 1.0) * (w0.x * w12.y);
    s += float4(old.SampleLevel(samp, float2(p3.x, p12.y), 0).rgb, 1.0) * (w3.x * w12.y);
    return max(s.rgb / s.a, 0.0);
}

float4 main(float4 pos : SV_Position) : SV_Target0
{
    const int2 p = int2(pos.xy), last = int2(round(1.0 / post.xy)) - 1;
    const float4 c = cur.Load(int3(p, 0));
    float3 lo = c.rgb, hi = c.rgb, m1 = 0.0, m2 = 0.0;
    float2 v = 0.0;
    float len = -1.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            const int3 q = int3(clamp(p + int2(x, y), int2(0, 0), last), 0);
            const float3 t = cur.Load(q).rgb;
            lo = min(lo, t);
            hi = max(hi, t);
            m1 += t;
            m2 += t * t;
            const float2 mv = move.Load(q);   // the largest movement around, so that the edge of a moving object moves with it
            const float l = dot(mv, mv);
            if (mv.x < 5000.0 && l > len) { len = l; v = mv; }
        }
    const float2 at = pos.xy + v * post.z, uv = at * post.xy;
    if (post.w < 0.5 || len < 0.0 || any(uv < 0.0) || any(uv > 1.0)) return c;
    m1 /= 9.0;
    const float3 dev = 1.25 * sqrt(max(m2 / 9.0 - m1 * m1, 0.0));
    const float3 h = clamp(history(at), max(lo, m1 - dev), min(hi, m1 + dev));
    return float4(lerp(h, c.rgb, 0.1), c.a);
}
