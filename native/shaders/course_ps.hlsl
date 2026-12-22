// Race course pixel shader: the GS texture path of the course objects, as native/tools/course_render.py (--rules) does it.
//   texel taps: GS bilinear (TEX1 linear, no mipmaps) in the TEX0 atlas of size tw x th. Each of the 4 neighbours is
//   wrapped by CLAMP_1 (0 repeat, 1 clamp, 2 region clamp [min, max], 3 region repeat (x & min) | max), then the atlas texel
//   is moved to the picture by the atlas offset (offu, offv) and clamped to the picture. The picture is a plain RGBA8 texture.
//   colour: texel * col / 128 (col = vertex byte / 2), fog Cv = (F Cs + (255 - F) FOGCOL) / 256 with the per-vertex F byte of the VU1 program.
//   alpha test (TEST ATE): drop when the filtered alpha <= 128 / 255 (the texel alpha is min(255, raw * 2)).
//   The result is floored to a byte (the prototype truncates to uint8).
#include "bindings.hlsli"

PS_UNIFORMS
cbuffer CoursePsParams : REG_PS_UNIFORMS
{
    float4 flags;   // x = textured, y = alpha test, z = fog, w = road filter (--road-filter)
    float4 pic;     // atlas tw, th, picture pw, ph
    float4 wrap;    // ws, wt, offu, offv
    float4 clmp;    // minu, maxu, minv, maxv
    float4 fogp;    // A, B
    float4 fogc;    // FOGCOL rgb (0..255)
};

TEXTURE_SLOT(0)
Texture2D<float4> courseTex : REG_T(0);
TEXTURE_SLOT(0)
SamplerState courseSamp : REG_S(0);

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
    noperspective float fogf : TEXCOORD1;
};

int wrap_coord(int x, int mode, int size, int mn, int mx)
{
    if (mode == 0) return ((x % size) + size) % size;
    if (mode == 1) return clamp(x, 0, size - 1);
    if (mode == 2) return clamp(x, mn, mx);
    return (x & mn) | mx;
}

float4 tap(int x, int y)
{
    const int tw = (int)pic.x, th = (int)pic.y, pw = (int)pic.z, ph = (int)pic.w;
    const int xa = clamp(wrap_coord(x, (int)wrap.x, tw, (int)clmp.x, (int)clmp.y) - (int)wrap.z, 0, pw - 1);
    const int ya = clamp(wrap_coord(y, (int)wrap.y, th, (int)clmp.z, (int)clmp.w) - (int)wrap.w, 0, ph - 1);
    return courseTex.SampleLevel(courseSamp, (float2(xa, ya) + 0.5) / pic.zw, 0);
}

float4 bilerp_uv(float2 uv_px)
{
    const float fu = uv_px.x - 0.5;
    const float fv = uv_px.y - 0.5;
    const float flu = floor(fu), flv = floor(fv);
    const float ax = fu - flu, ay = fv - flv;
    const int x0 = (int)flu, y0 = (int)flv;
    return tap(x0, y0) * ((1.0 - ax) * (1.0 - ay)) + tap(x0 + 1, y0) * (ax * (1.0 - ay)) +
           tap(x0, y0 + 1) * ((1.0 - ax) * ay) + tap(x0 + 1, y0 + 1) * (ax * ay);
}

float4 main(PSIn i) : SV_Target0
{
    float3 c;
    if (flags.x > 0.5)
    {
        const float2 uv_px = i.uv * pic.xy;
        const float2 dx = ddx(uv_px);
        const float2 dy = ddy(uv_px);
        const float foot = max(length(dx), length(dy));
        float4 t;
        if (flags.w > 0.5 && flags.y < 0.5 && foot > 1.5)
        {
            // Atlas-safe 4-tap footprint filter for opaque ground/road textures at grazing angles,
            // not in the game (off by default), eliminating high-frequency mip-0 aliasing/shimmering without bleeding across atlas regions.
            const float2 sx = clamp(dx, -16.0, 16.0) * 0.25;
            const float2 sy = clamp(dy, -16.0, 16.0) * 0.25;
            t = 0.25 * (bilerp_uv(uv_px - sx - sy) + bilerp_uv(uv_px + sx - sy) +
                        bilerp_uv(uv_px - sx + sy) + bilerp_uv(uv_px + sx + sy));
        }
        else
        {
            t = bilerp_uv(uv_px);
        }
        if (flags.y > 0.5 && !(t.a * 255.0 > 128.0)) discard;
        c = saturate(t.rgb * i.col.rgb / 128.0);
    }
    else
    {
        c = saturate(i.col.rgb / 255.0);
    }
    if (flags.z > 0.5)
    {
        // GS fog: Cv = (F Cs + (255 - F) FOGCOL) / 256 (F = interpolated per-vertex byte)
        const float f = i.fogf;
        c = (c * 255.0 * f + fogc.rgb * (255.0 - f)) / (256.0 * 255.0);
    }
    c = floor(c * 255.0 + 1e-3) / 255.0;
    return float4(c, 1.0);
}
