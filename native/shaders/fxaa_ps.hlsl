// FXAA: finds edges by brightness, walks along the edge to both ends and moves the sample across it by the share the edge covers
// (the method of FXAA 3.11 quality by Timothy Lottes, written new).
#include "post.hlsli"
Texture2D<float4> src : register(t0);
SamplerState samp : register(s0);

float luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
float at(float2 uv) { return luma(src.SampleLevel(samp, uv, 0).rgb); }

float4 main(float4 pos : SV_Position) : SV_Target0
{
    const float2 px = post.xy, uv = pos.xy * px;
    const float4 mid = src.SampleLevel(samp, uv, 0);
    const float m = luma(mid.rgb);
    const float n = at(uv + float2(0, -px.y)), s = at(uv + float2(0, px.y)), w = at(uv + float2(-px.x, 0)), e = at(uv + float2(px.x, 0));
    const float hi = max(m, max(max(n, s), max(w, e))), lo = min(m, min(min(n, s), min(w, e))), range = hi - lo;
    if (range < max(0.0312, hi * 0.125)) return mid;
    const float nw = at(uv - px), se = at(uv + px), ne = at(uv + float2(px.x, -px.y)), sw = at(uv + float2(-px.x, px.y));

    const float eh = abs(nw + sw - 2.0 * w) + 2.0 * abs(n + s - 2.0 * m) + abs(ne + se - 2.0 * e);
    const float ev = abs(nw + ne - 2.0 * n) + 2.0 * abs(w + e - 2.0 * m) + abs(sw + se - 2.0 * s);
    const bool horz = eh >= ev;
    const float a = horz ? n : w, b = horz ? s : e;
    const float ga = abs(a - m), gb = abs(b - m);
    const float side = ga >= gb ? -1.0 : 1.0;            // across the edge
    const float edge = 0.5 * (m + (ga >= gb ? a : b));   // brightness on the edge
    const float stop = 0.25 * max(ga, gb);
    const float2 across = horz ? float2(0, px.y) : float2(px.x, 0), along = horz ? float2(px.x, 0) : float2(0, px.y);
    const float2 start = uv + across * (0.5 * side);

    static const float step_len[10] = {1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 4.0, 4.0, 8.0};
    float d1 = 0.0, d2 = 0.0, l1 = 0.0, l2 = 0.0;
    bool end1 = false, end2 = false;
    [loop] for (int i = 0; i < 10 && !(end1 && end2); ++i)
    {
        if (!end1) { d1 += step_len[i]; l1 = at(start - along * d1) - edge; end1 = abs(l1) >= stop; }
        if (!end2) { d2 += step_len[i]; l2 = at(start + along * d2) - edge; end2 = abs(l2) >= stop; }
    }
    const bool first = d1 < d2;
    const bool right_end = ((first ? l1 : l2) < 0.0) != (m - edge < 0.0);
    const float shift_edge = right_end ? 0.5 - min(d1, d2) / (d1 + d2) : 0.0;

    const float mean = (2.0 * (n + s + w + e) + nw + ne + sw + se) / 12.0;
    float sub = saturate(abs(mean - m) / range);
    sub = sub * sub * (3.0 - 2.0 * sub);
    const float shift = max(shift_edge, sub * sub * 0.75);
    return float4(src.SampleLevel(samp, uv + across * (shift * side), 0).rgb, mid.a);
}
