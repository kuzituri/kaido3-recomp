// Race course vertex shader (TEST COURSE start view, native/docs/scenes/race_start.md 9..13; C++ side scenes/race_course.cpp).
// The course VU1 matrix has clip.z = 0 and clip.w = view depth, so no depth comes from the matrix: the depth written is
// n / w (n = 0.5, the near plane of the prototype). Larger = nearer, so the pass uses GREATER (strict: the first drawn
// fragment keeps a tie, as native/tools/course_render.py does). SV_Position.z = (n / w) * w = n, which also makes the
// hardware clip at w = n with attributes interpolated linearly in object space (the prototype's clip_near).
//   screen px = target / 2 + (clip.xy / clip.w - 2048) + 0.5 + (0, oy)   (+0.5: a GS pixel is sampled at its integer
//   coordinate, native/docs/pcsx2_compare.md; oy = -0.5 for the vsync whose XYOFFSET y has a fraction)
// Vertex layout is the ModelVertex of render/model_gpu.h (40 bytes); only pos, uv and the colour bytes are read.

cbuffer CourseVsParams : register(b0)
{
    row_major float4x4 mvp;    // [x y z 1] * mvp = clip (columns: x, y, 0, w)
    float4 scr;                // x, y = target size, z = oy, w = near
    float4 fog;                // x = far (c), y = k = float32(255 / (far - near)), z = 1: fog on, w = 1: full vertex colours (objects without a picture of the sky)
    row_major float4x4 light;  // object -> beam of the headlights (x across, y up, z ahead); light[0][3] = 1: on;
                               // light[1][3] = far plane (view depth, 0 = none, negative = triangles that reach beyond it are left out,
                               // or beyond the near plane or light[2][3], light[3][3] px from the middle when these are not 0)
    row_major float4x4 light2; // the same beam of the other car; [0][3] = 1: on, [1][3] = its strength
    float4 rs;                 // x = render scale (the 1/16 grid gets finer with it)
#ifdef TAA
    float4 taa;                // xy = camera shift in logical pixels, z = 1: `before` is known
    row_major float4x4 before; // `mvp` of the frame before
#endif
};

struct VSIn
{
    float3 pos : INA;
    float2 uv  : INB;
    float3 nrm : INC;
    float4 col : IND;
};

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    noperspective float4 col : COLOR0;       // GS colour = vertex byte / 2 (0..127.5), or the byte itself; alpha 1.0 = 0x80
    noperspective float fogf : TEXCOORD1;   // GS fog F byte (VU1 program 0x748: per vertex, linear in screen space)
    float2 luv : TEXCOORD2;                 // picture of the headlight beam
    noperspective float lamp : TEXCOORD3;   // its strength, 0..1
    float ahead : TEXCOORD4;                // distance to the far plane, negative = beyond
    float2 luv2 : TEXCOORD5;                // beam of the other car
    noperspective float lamp2 : TEXCOORD6;
#ifdef TAA
    float3 now : TEXCOORD7;                 // see model_vs.hlsl
    float3 was : TEXCOORD8;
#endif
};

VSOut main(VSIn i)
{
    const float4 p = mul(float4(i.pos, 1.0), mvp);
    float w = p.w;
    if (abs(w) < 1e-6) w = 1e-6;
    // VU1 FTOI4 truncates X/W, Y/W: the vertices sit on the GS 1/16 sub-pixel grid (floor), race_start.md 16.3
    float px = scr.x * 0.5 + floor((p.x / w) * 16.0 * rs.x) / (16.0 * rs.x) - 2048.0 + 0.5;
    float py = scr.y * 0.5 + floor((p.y / w) * 16.0 * rs.x) / (16.0 * rs.x) - 2048.0 + 0.5 + scr.z;
#ifdef TAA
    const float2 px0 = float2(px, py);
    px += taa.x;
    py += taa.y;
#endif
    const float2 ndc = float2(px * 2.0 / scr.x - 1.0, 1.0 - py * 2.0 / scr.y);
    VSOut o;
    o.pos = float4(ndc * w, scr.w, w);       // z / w = near / w
    o.uv = i.uv;
#ifdef TAA
    const float4 pb = mul(float4(i.pos, 1.0), before);
    const float2 gb = floor(pb.xy / pb.w * 16.0 * rs.x) / (16.0 * rs.x);
    o.now = float3(px0 * w, w);
    o.was = taa.z > 0.5 && pb.w > 0.0 ? float3((scr.xy * 0.5 + gb - 2048.0 + 0.5 + float2(0.0, scr.z)) * pb.w, pb.w) : float3(0.0, 0.0, -1.0);
#endif
    o.col = float4(round(i.col.rgb * 255.0) * (fog.w > 0.5 ? 1.0 : 0.5), i.col.a * 255.0 / 256.0);
    // F = min(k (c - w), 255), FTOI4, GS F = bits 4..11 (race_start.md 16.1). The game leaves out objects past the end of the fog; F < 0
    // on the rest of a larger object is held at 0 here.
    const float fv = clamp(fog.y * (fog.x - p.w), 0.0, 255.0);
    const int fi = ((int)(fv * 16.0)) & 0xFFFF;
    o.fogf = fog.z > 0.5 ? (float)((fi >> 4) & 0xFF) : 255.0;
    // Headlights (VU1 program of the course objects, 0x1E10): the picture lies over the ground ahead of the car, weaker far above or below it.
    o.luv = float2(0.0, 0.0);
    o.lamp = 0.0;
    if (light[0][3] > 0.5)
    {
        const float3 b = i.pos.x * light[0].xyz + i.pos.y * light[1].xyz + i.pos.z * light[2].xyz + light[3].xyz;
        o.luv = float2(0.05 * b.x + 0.5, 0.05 * b.z);
        o.lamp = floor(min(1000.0 / max(b.y * b.y, 1e-6), 128.0)) / 128.0;
    }
    o.luv2 = float2(0.0, 0.0);
    o.lamp2 = 0.0;
    if (light2[0][3] > 0.5)
    {
        const float3 b2 = i.pos.x * light2[0].xyz + i.pos.y * light2[1].xyz + i.pos.z * light2[2].xyz + light2[3].xyz;
        o.luv2 = float2(0.05 * b2.x + 0.5, 0.05 * b2.z);
        o.lamp2 = floor(min(1000.0 / max(b2.y * b2.y, 1e-6), 128.0)) / 128.0 * light2[1][3];
    }
    // One VU1 program cuts the triangles at the draw distance (the pixel shader drops what lies beyond), the other leaves out every triangle
    // with a corner beyond it or outside the drawing area: a position without a value does that here.
    o.ahead = light[1][3] > 0.0 ? light[1][3] - p.w : 1.0;
    const float2 guard = float2(light[2][3], light[3][3]);
    const bool outside = guard.x > 0.0 && (p.w < scr.w || any(abs(p.xy - 2048.0 * p.w) > guard * p.w));
    if (light[1][3] < 0.0 && (p.w > -light[1][3] || outside)) o.pos = asfloat(0x7FC00000u).xxxx;
    return o;
}
