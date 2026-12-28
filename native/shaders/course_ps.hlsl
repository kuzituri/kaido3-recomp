// Race course pixel shader: the GS texture path of the course objects, as native/tools/course_render.py (--rules) does it.
//   texel taps: GS bilinear (TEX1 linear, no mipmaps) in the TEX0 atlas of size tw x th. Each of the 4 neighbours is
//   wrapped by CLAMP_1 (0 repeat, 1 clamp, 2 region clamp [min, max], 3 region repeat (x & min) | max), then the atlas texel
//   is moved to the picture by the atlas offset (offu, offv) and clamped to the picture. The picture is a plain RGBA8 texture.
//   colour: texel * col / 128 (col = vertex byte / 2), fog Cv = (F Cs + (255 - F) FOGCOL) / 256 with the per-vertex F byte of the VU1 program.
//   alpha test (TEST ATE, AREF 0x40): drop when the filtered alpha, a whole number, is not above 64 (the texels hold the alpha of the GS).
//   The result is floored to a byte (the prototype truncates to uint8).

cbuffer CoursePsParams : register(b1)
{
    float4 flags;   // x = textured, y = alpha test: 0 off, else the limit in texel units, z = fog, w = road filter (--road-filter)
    float4 pic;     // atlas tw, th, picture pw, ph
    float4 wrap;    // ws, wt, offu, offv
    float4 clmp;    // minu, maxu, minv, maxv
    float4 blend;   // x: 0 opaque, 1 Cs As + Cd (1 - As), 2 only Cs As (the blend state adds or subtracts it)
    float4 fogc;    // FOGCOL rgb (0..255)
    float4 tsize;   // texture w, h, first row of the glow picture, side of the glow picture
    float4 glowu;   // glow map: u = dot(glowu.xyz, (px, py, 1)), w = 1 enables, 2 = with the mirrored car
    float4 glowv;   // v = dot(glowv.xyz, (px, py, 1)), w = its colour without a sun (r + 256 g + 65536 b)
    float4 rs;      // x = render scale: target pixels per logical pixel
};

Texture2D<float4> courseTex : register(t0);
SamplerState courseSamp : register(s0);
Texture2D<float4> lampTex : register(t1);   // beam of the headlights, 64 x 64, raw alpha
Texture2D<float4> carTex : register(t2);    // the car mirrored in the wet road, black on white, on the pixels of the 128 x 128 glow map

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    noperspective float4 col : COLOR0;
    noperspective float fogf : TEXCOORD1;
    float2 luv : TEXCOORD2;
    noperspective float lamp : TEXCOORD3;
    float ahead : TEXCOORD4;
    float2 luv2 : TEXCOORD5;
    noperspective float lamp2 : TEXCOORD6;
#ifdef TAA
    float3 now : TEXCOORD7;
    float3 was : TEXCOORD8;
#endif
};

#ifdef TAA
float2 movement(float3 now, float3 was)
{
    return was.z > 0.0 ? was.xy / was.z - now.xy / now.z : float2(10000.0, 0.0);
}
#endif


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
    return courseTex.SampleLevel(courseSamp, (float2(xa, ya) + 0.5) / tsize.xy, 0);
}

float3 glow_tap(int x, int y)
{
    const int m = (int)tsize.w - 1;
    return courseTex.SampleLevel(courseSamp, (float2(clamp(x, 0, m), clamp(y, 0, m) + (int)tsize.z) + 0.5) / tsize.xy, 0).rgb;
}

// Sun glow on the road (race_start.md 27): the game draws a stretched glow picture into a 128 x 128 16-bit map and adds the map to the
// frame with Cd + Cs * Ad / 128 right after the road, whose texture alpha is still in the frame. Returns 0..1.
float3 sun_glow(float2 px)
{
    const float2 uv = float2(dot(glowu.xyz, float3(px, 1.0)), dot(glowv.xyz, float3(px, 1.0)));
    const float3 grey = floor(fmod(glowv.w / float3(1.0, 256.0, 65536.0), 256.0)) / 255.0;
    if (any(uv < 0.0) || any(uv > tsize.ww)) return grey;
    const float2 f = uv - 0.5, fl = floor(f), a = f - fl;
    const int x = (int)fl.x, y = (int)fl.y;
    const float3 c = lerp(lerp(glow_tap(x, y), glow_tap(x + 1, y), a.x), lerp(glow_tap(x, y + 1), glow_tap(x + 1, y + 1), a.x), a.y);
    return grey + max(c - 3.5 / 255.0, 0.0);   // the 16-bit map drops the low 3 bits: 3.5 on average
}

float car_tap(int x, int y) { return carTex.Load(int3(clamp(x, 0, 127), clamp(y, 0, 127), 0)).r; }

// In the wet the game draws the car, black and mirrored in the road, over the glow map: 0 = the car, 1 = nothing in the way.
float beside_car(float2 px)
{
    const float2 p = px * float2(0.2, 128.0 / 448.0) - 0.5, fl = floor(p), a = p - fl;
    const int x = (int)fl.x, y = (int)fl.y;
    return lerp(lerp(car_tap(x, y), car_tap(x + 1, y), a.x), lerp(car_tap(x, y + 1), car_tap(x + 1, y + 1), a.x), a.y);
}

float lamp_tap(int x, int y) { return lampTex.Load(int3(clamp(x, 0, 63), clamp(y, 0, 63), 0)).a; }

// The game writes the beam into the alpha of the frame and draws the object over it with Cs + Cs * Ad / 128. Returns Ad / 128.
float headlights(float2 uv, float level)
{
    const float2 p = clamp(uv, -1.0, 2.0) * 64.0 - 0.5, fl = floor(p), a = p - fl;
    const int x = (int)fl.x, y = (int)fl.y;
    const float t = lerp(lerp(lamp_tap(x, y), lamp_tap(x + 1, y), a.x), lerp(lamp_tap(x, y + 1), lamp_tap(x + 1, y + 1), a.x), a.y);
    return floor(t * 255.0 * level) / 128.0;
}

float4 bilerp_uv(float2 uv_px)
{
    uv_px = floor(uv_px * 16.0) / 16.0;   // the GS filters with 4 bits below the texel
    const float fu = uv_px.x - 0.5;
    const float fv = uv_px.y - 0.5;
    const float flu = floor(fu), flv = floor(fv);
    const float ax = fu - flu, ay = fv - flv;
    const int x0 = (int)flu, y0 = (int)flv;
    return tap(x0, y0) * ((1.0 - ax) * (1.0 - ay)) + tap(x0 + 1, y0) * (ax * (1.0 - ay)) +
           tap(x0, y0 + 1) * ((1.0 - ax) * ay) + tap(x0 + 1, y0 + 1) * (ax * ay);
}

#ifdef TAA
float4 shade(PSIn i)
#else
float4 main(PSIn i) : SV_Target0
#endif
{
    if (i.ahead < 0.0) discard;   // beyond the draw distance
    float3 c;
    float ta = 0.0;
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
        t.a *= i.col.a;
        if (flags.y > 0.5 && !(t.a * 255.0 > flags.y)) discard;
        c = saturate(t.rgb * i.col.rgb / 128.0);
        ta = t.a;
    }
    else
    {
        c = saturate(i.col.rgb / 255.0);
        ta = i.col.a * 128.0 / 255.0;
    }
    if (flags.z > 0.5)
    {
        // GS fog: Cv = (F Cs + (255 - F) FOGCOL) / 256 (F = interpolated per-vertex byte)
        const float f = i.fogf;
        c = (c * 255.0 * f + fogc.rgb * (255.0 - f)) / (256.0 * 255.0);
    }
    const float beam = (i.lamp > 0.0 ? headlights(i.luv, i.lamp) : 0.0) + (i.lamp2 > 0.0 ? headlights(i.luv2, i.lamp2) : 0.0);
    if (beam > 0.0) c = saturate(c + c * beam);   // the sum of both cars is a GUESS
    if (glowu.w > 0.5)
    {
        float3 g = sun_glow(i.pos.xy / rs.x);
        if (glowu.w > 1.5) g *= beside_car(i.pos.xy / rs.x);
        c = saturate(c + g * (floor(ta * 255.0 + 1e-3) / 128.0));   // road pictures keep the raw GS alpha (128 = 1.0)
    }
    c = floor(c * 255.0 + 1e-3) / 255.0;
    if (blend.x > 0.5)
    {
        const float as = floor(ta * 255.0 + 1e-3) / 128.0;   // up to 2 when it adds or takes away
        return blend.x > 1.5 ? float4(c * as, 0.0) : float4(c, 1.0) * min(1.0, as);
    }
    return float4(c, 1.0);
}

#ifdef TAA
struct PSOut
{
    float4 col : SV_Target0;
    float2 move : SV_Target1;
};

PSOut main(PSIn i)
{
    PSOut o;
    o.col = shade(i);
    o.move = movement(i.now, i.was);
    return o;
}
#endif
