#pragma once
// GS draw records of the LOAD SYSTEM DATA model and their conversion to GPU triangles.
// The record mirrors the draw dict of native/tools/compose_load.py (base()): PRIM 4 = one triangle (3 vertices),
// PRIM 6 = sprite (2 corner vertices). Coordinates are GS 1/16 units; the offset ofx/ofy is the XYOFFSET.
// emit_draw() applies the rasteriser rules of the Python model:
//   * triangles: vertex position = v / 16 - (ofs >> 4)  (the offset's half pixel is dropped), flat colour = the
//     third vertex unless iip (Gouraud); texel = v / 16, sampled with the texture's normalised size;
//   * sprites: corners (ofs / 16 applied exactly) shifted by +0.5 so that the pixel centres X + 0.5 cover the
//     GS pixels X in [ceil(a), ceil(b)); texture coordinate linear between the corners (the GS _sprite rule).
#include <cstdint>
#include <vector>

#include "render/gs_batch.h"

struct GsVtx {
    int32_t x = 0, y = 0;  // 1/16 pixel
    int32_t u = 0, v = 0;  // 1/16 texel
    int32_t r = 0, g = 0, b = 0, a = 0;
};

struct GsDraw {
    int prim = 4;             // 4 triangle, 6 sprite
    bool tme = false;         // textured
    bool abe = false;         // alpha blending (ALPHA register below)
    int64_t alpha = 0x44;     // ALPHA register: 0x44 = ALPHA_BLEND, see gs_draw.cpp for ALPHA_HALF / ALPHA_ADD
    bool iip = false;         // Gouraud shading
    bool ate = false;         // alpha test (ATST GREATER, AREF 0): drops A == 0
    bool clear = false;       // clears the whole target (the Python CLEAR0 / FCLEAR strips)
    int32_t ofx = 0, ofy = 0; // XYOFFSET, 1/16 pixel
    const GpuTexture* target = nullptr;
    const GpuTexture* tex = nullptr;
    std::vector<GsVtx> verts;
};

// GS ALPHA register values of the UI passes (compose_load.py): ALPHA_BLEND = (Cs-Cd)*As + Cd, ALPHA_HALF = Cs/2,
// ALPHA_ADD = Cs/2 + Cd. The 2-tap average of GLOW40 is ALPHA_HALF then ALPHA_ADD.
inline constexpr int64_t kGsAlphaBlend = 0x44;
inline constexpr int64_t kGsAlphaHalf = (int64_t(0x40) << 32) | 0xA8;
inline constexpr int64_t kGsAlphaAdd = (int64_t(0x40) << 32) | 0x68;

// floor(x * 16) as the GS emitter's float -> 1/16 conversion (compose_load2.q16).
int32_t gs_q16(double x);

// Converts one draw record to GPU triangles appended to `out`.
void emit_draw(const GsDraw& d, GsBatch& out);
