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
    float4 col : COLOR0;       // GS colour = vertex byte / 2 (0..127.5), or the byte itself
    noperspective float fogf : TEXCOORD1;   // GS fog F byte (VU1 program 0x748: per vertex, linear in screen space)
};

VSOut main(VSIn i)
{
    const float4 p = mul(float4(i.pos, 1.0), mvp);
    float w = p.w;
    if (abs(w) < 1e-6) w = 1e-6;
    // VU1 FTOI4 truncates X/W, Y/W: the vertices sit on the GS 1/16 sub-pixel grid (floor), race_start.md 16.3
    const float px = scr.x * 0.5 + floor((p.x / w) * 16.0) / 16.0 - 2048.0 + 0.5;
    const float py = scr.y * 0.5 + floor((p.y / w) * 16.0) / 16.0 - 2048.0 + 0.5 + scr.z;
    const float2 ndc = float2(px * 2.0 / scr.x - 1.0, 1.0 - py * 2.0 / scr.y);
    VSOut o;
    o.pos = float4(ndc * w, scr.w, w);       // z / w = near / w
    o.uv = i.uv;
    o.col = float4(round(i.col.rgb * 255.0) * (fog.w > 0.5 ? 1.0 : 0.5), 1.0);
    // F = min(k (c - w), 255), FTOI4, GS F = bits 4..11 (race_start.md 16.1). The game leaves out objects past the end of the fog; F < 0
    // on the rest of a larger object is held at 0 here.
    const float fv = clamp(fog.y * (fog.x - p.w), 0.0, 255.0);
    const int fi = ((int)(fv * 16.0)) & 0xFFFF;
    o.fogf = fog.z > 0.5 ? (float)((fi >> 4) & 0xFF) : 255.0;
    return o;
}
