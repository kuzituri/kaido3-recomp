// Race course vertex shader (TEST COURSE start view, native/docs/scenes/race_start.md 9..13; C++ side scenes/race_course.cpp).
// The course VU1 matrix has clip.z = 0 and clip.w = view depth, so no depth comes from the matrix: the depth written is
// n / w (n = 0.5, the near plane of the prototype). Larger = nearer, so the pass uses GREATER (strict: the first drawn
// fragment keeps a tie, as native/tools/course_render.py does). SV_Position.z = (n / w) * w = n, which also makes the
// hardware clip at w = n with attributes interpolated linearly in object space (the prototype's clip_near).
//   screen px = target / 2 + (clip.xy / clip.w - 2048) + (0, oy)      (no XYOFFSET half pixel, no 1/16 grid: oy = 0)
// Vertex layout is the ModelVertex of render/model_gpu.h (40 bytes); only pos, uv and the colour bytes are read.
[[vk::binding(0, 1)]]
cbuffer CourseVsParams : register(b0, space1)
{
    row_major float4x4 mvp;    // [x y z 1] * mvp = clip (columns: x, y, 0, w)
    float4 scr;                // x, y = target size, z = oy, w = near
};

struct VSIn
{
    float3 pos : TEXCOORD0;
    float2 uv  : TEXCOORD1;
    float3 nrm : TEXCOORD2;
    float4 col : TEXCOORD3;
};

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;       // GS colour = vertex byte / 2 (0..127.5)
    float  w   : TEXCOORD1;    // view depth (fog, perspective-correct)
};

VSOut main(VSIn i)
{
    const float4 p = mul(float4(i.pos, 1.0), mvp);
    float w = p.w;
    if (abs(w) < 1e-6) w = 1e-6;
    const float px = scr.x * 0.5 + (p.x / w - 2048.0);
    const float py = scr.y * 0.5 + (p.y / w - 2048.0) + scr.z;
    const float2 ndc = float2(px * 2.0 / scr.x - 1.0, 1.0 - py * 2.0 / scr.y);
    VSOut o;
    o.pos = float4(ndc * w, scr.w, w);       // z / w = near / w
    o.uv = i.uv;
    o.col = float4(round(i.col.rgb * 255.0) * 0.5, 1.0);
    o.w = w;
    return o;
}
