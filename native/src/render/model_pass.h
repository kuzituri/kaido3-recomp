#pragma once
// Draw list of one 3D model pass (native/docs/DESIGN.md 19.5). A scene builds it once at load (the vertex and index
// buffers are static, see render/model_gpu.h); the renderer draws it into `color` / `depth` either before the GS ops
// of the frame (Scene::model_pass, the dev scene) or in sequence with them (GsBatch::add_model, the GARAGE layer).
// Depth: D32_FLOAT, GREATER_OR_EQUAL (larger Z = nearer, GS convention), clear 0.
//
// Draw classes (GS state of the sub-part header, audit 11.2, garage_render.md 2.2):
//   blend  kOpaque  no blend                         (ABE = 0)
//          kNormal  ALPHA 0x44: Cs * As + Cd * (1 - As)
//          kAdd     ALPHA 0x48: Cd + Cs * As          (also env pass B, 0x8000000048)
//          kEnvDstAlpha  ALPHA 0x8000000058: Cd + Cs * Ad   (env pass A: strength = destination alpha)
//          kPremul  the shader multiplies by As itself, because As goes above 1.0 (flags[2], exhaust flame)
//   depth  kWrite       test GEQUAL, write           (TEST 0x50000 / alpha key)
//          kTestOnly    test GEQUAL, no write        (TEST 0x51001: colour only; the shadow)
//          kAlwaysWrite test ALWAYS, write           (the floor sprite: Z := 0 over its band)
// The destination alpha always receives As (the GS writes the source alpha), so env pass A can read it.
#include <cstdint>
#include <vector>

#include "render/gpu_types.h"

#include "render/sprite_batch.h"

enum class ModelBlend : uint8_t { kOpaque = 0, kNormal = 1, kAdd = 2, kEnvDstAlpha = 3, kPremul = 4, kSubtract = 5, kDstAlpha = 6, kSubScale = 7, kSubAlpha = 8, kCount = 9 };   // kSubtract: Cd - Cs; kDstAlpha: Cs * Ad (ALPHA 0x98); kSubScale: Cd * As - Cs; kSubAlpha: Cd - Cs * As (ALPHA 0x42)
enum class ModelDepth : uint8_t { kWrite = 0, kTestOnly = 1, kAlwaysWrite = 2, kCount = 3 };
enum class ModelCull : uint8_t { kBack = 0, kFront = 1, kNone = 2, kCount = 3 };

// Vertex uniforms (b0 space1) of model_vs.hlsl. The layout is the HLSL cbuffer; every member is a float4 or a
// row-major float4x4, so the C++ struct has the same 16-byte packing.
struct ModelVsUniform {
    float screen[16];       // object x view x projection, row-major (p * screen), mirror or upright
    float rot[16];          // upright object rotation (row-major): the normal of the lighting (audit 11.3)
    float mv[16];           // object x view of this pass (row-major): the reflection packet takes its 3x3 (audit 11.3)
    float light[2][4];      // light directions toward the light (world), xyz; w unused
    float amb[4];           // x = qw56 (ambient factor), y = 1: MAZIORA paint (rec+0 == -1), zw unused
    float mat[4];           // qw54: material rgba scalars (1.0 = unchanged); env draw: w unused
    float family[4];        // x = program family (0 lit normal, 1 lit x vcol, 2 unlit vcol), y = qw218 scale,
                            // z = 1: reflection packet (env draw, uv / rgb / a from the normal, audit 11.3), w = qw53.w
    float xyoff[4];         // xy = GS offset in pixels (1728, 1824), z = render scale (set by the renderer), w unused
    float target[4];        // xy = target size in pixels (640, 448), z = depth scale (1 / 2^24), w = pixel centre shift
    float lrace[4];         // x = 1: race lighting (colours in light[k][3] / light2[3], ambient lrace.y), 0: GARAGE lighting
    float light2[4];        // race: direction toward light 2 (xyz), colour (w)
    float fog[4];           // x = far, y = 255 / (far - near), z = 1 enables (as in CourseVsUniform)
    float taa[4];           // set by the renderer (TAA): xy = camera shift, z = 1: before is known
    float before[16];       // screen of the frame before
};

// Fragment uniforms (b0 space3) of model_ps.hlsl.
struct ModelPsUniform {
    float flags[4];         // x = textured (sample the texture), y = alpha-key AREF (0 = no test; GS alpha > AREF passes),
                            // z = kinds of kPremul, w = 1: the output is fogc
    float fogc[4];          // FOGCOL rgb (0..255)
};

// Race course program (shaders/course_vs.hlsl, course_ps.hlsl; ModelDraw::program == 1). Same 40-byte vertex buffers.
struct CourseVsUniform {
    float mvp[16];          // row-major, [x y z 1] * mvp = clip (x, y, 0, w)
    float scr[4];           // x, y = target size, z = oy, w = near plane (depth = near / w)
    float fog[4];           // VU1 fog (race_start.md 16.1): x = far (c), y = k = float32(255 / (far - near)), z = 1 enables
    float light[16];        // object -> beam of the headlights, row-major; [3] = 1 enables (race_courses.md 7); [7] = far plane, 0 = none (race_courses.md)
    float light2[16];       // the beam of the other car, [3] = 1 enables, [7] = strength
    float rs[4];            // x = render scale (set by the renderer)
    float taa[4];           // as in ModelVsUniform
    float before[16];       // mvp of the frame before
};
struct CoursePsUniform {
    float flags[4];         // x = textured, y = alpha test (filtered GS alpha above this, 0 = none), z = fog, w = road filter
    float pic[4];           // atlas tw, th, picture pw, ph
    float wrap[4];          // CLAMP_1 ws, wt (0 repeat, 1 clamp, 2 region clamp, 3 region repeat), atlas offset u, v
    float clmp[4];          // MINU, MAXU, MINV, MAXV
    float blend[4];         // x: 0 opaque, 1 Cs As + Cd (1 - As), 2 only Cs As (added or subtracted by the blend state)
    float fogc[4];          // FOGCOL rgb (0..255)
    float tsize[4];         // x, y = size of the texture (the picture, plus the glow picture below it for the road types),
                            // z = first row of the glow picture, w = its side
    float glowu[4];         // sun glow of the road (race_start.md 27): u = x px + y py + z (texels, px / py = target pixels); w = 1 enables
    float glowv[4];         // v = x px + y py + z
    float rs[4];            // x = render scale (set by the renderer)
};

// One draw: a triangle-list range of a vertex / index buffer pair, with its own texture and GS state.
struct ModelDraw {
    GpuBufferObj* vb = nullptr;      // vertex buffer (40-byte vertices)
    GpuBufferObj* ib = nullptr;      // index buffer (uint32)
    uint32_t first_index = 0;
    uint32_t index_count = 0;
    GpuTextureObj* tex = nullptr;    // nullptr = untextured (the renderer binds a white texel)
    ModelBlend blend = ModelBlend::kOpaque;
    ModelDepth depth = ModelDepth::kWrite;
    ModelCull cull = ModelCull::kBack;   // upright: back faces culled, mirror pass: front faces (audit 11.7)
    uint8_t sampler = 0;                  // bit 0: magnification linear (else nearest), bit 1: repeat (else clamp)
    bool keep_alpha = false;              // RGB-only write mask (NORMAL cutting sheet pass preserves destination alpha)
    bool fogged = false;                  // PRIM.FGE of the packet: the race view fills vs.fog / ps.fogc
    ModelVsUniform vs{};
    ModelPsUniform ps{};
    // program 1 = race course: no blend; kWrite = depth GREATER + write, kAlwaysWrite = no depth test and no write
    // (the sky). blend is ignored. The uniforms are cvs / cps instead of vs / ps.
    uint8_t program = 0;
    GpuTextureObj* light = nullptr;  // picture of the headlight beam (program 1)
    GpuTextureObj* mask = nullptr;   // the car mirrored in the wet road, black on white (program 1, cps.glowu[3] = 2)
    CourseVsUniform cvs{};
    CoursePsUniform cps{};
};

struct ModelPass {
    const GpuTexture* color = nullptr;   // RGBA8 render target
    const GpuTexture* depth = nullptr;   // D32_FLOAT depth target
    bool clear_color = true;             // else the colour contents are kept (the backdrop is already in it)
    bool clear_depth = true;             // else the depth contents are kept (a second pass of the same frame)
    float clear_rgba[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    std::vector<ModelDraw> draws;        // draw order as appended (the scene chooses)
};
