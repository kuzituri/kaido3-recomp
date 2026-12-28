// GS-model vertex shader (LOAD SYSTEM DATA passes). Pixel coordinates of the target in, NDC out; the texture
// coordinates arrive already normalised. Binding convention as in sprite_vs.hlsl.

cbuffer GsParams : register(b0)
{
    // xy = scale (2/W, -2/H), zw = offset (-1, 1): maps pixels (top-left origin) to NDC.
    float4 xf;
    // Render scale (DESIGN.md 22): x = target pixels per logical pixel, y = the same of texture 0, z = of the depth texture.
    float4 rs;
};

// Lens flares (flags bit 10): `a` holds the pixel of the sun, x + 16 + 1024 (y + 16). The share of the 16 x 16 pixels around it on which nothing
// but the sky is drawn (depth 0) is the strength; with bit 11 the size, measured from the sun, shrinks with it as well.
Texture2D<float> depthTex : register(t1);

float sky_share(int2 sun)
{
    int n = 0;
    for (int y = -8; y < 8; ++y)
        for (int x = -8; x < 8; ++x)
        {
            const int2 p = sun + int2(x, y);
            if (all(p >= 0) && p.x < 640 && p.y < 448 && depthTex.Load(int3(int2((p + 0.5) * rs.z), 0)) <= 0.0) ++n;
        }
    return n / 256.0;
}

// INA position, INB uv, INC colour, IND flags.
struct VSIn
{
    float2 pos   : INA;
    float2 uv    : INB;
    float4 col   : INC;
    float  flags : IND;
    float4 snap  : INE;   // above render scale 1: added to pos and uv
    float4 range : INF;   // above render scale 1: least and greatest uv
};

struct VSOut
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float4 col   : COLOR0;
    nointerpolation float flags : TEXCOORD1;
    nointerpolation float4 range : TEXCOORD2;
};

VSOut main(VSIn i)
{
    VSOut o;
    float2 pos = i.pos;
    o.uv = i.uv;
    o.range = float4(-1e9, -1e9, 1e9, 1e9);
    if (rs.x > 1.0)
    {
        pos += i.snap.xy;
        o.uv += i.snap.zw;
        o.range = i.range;
    }
    o.col = i.col;
    const uint f = (uint)(i.flags + 0.5);
    if ((f & 1024u) != 0u)
    {
        const int at = (int)(i.col.a + 0.5);
        const int2 sun = int2(at & 1023, at >> 10) - 16;
        const float v = sky_share(sun);
        o.col.a = floor(128.0 * v);
        if ((f & 2048u) != 0u)
        {
            o.col.a = v > 0.0 ? 128.0 : 0.0;
            pos = sun + 0.5 + (pos - sun - 0.5) * v;
        }
    }
    o.pos = float4(pos * xf.xy + xf.zw, 0.0, 1.0);
    o.flags = i.flags;
    return o;
}
