#pragma once
// GS draw records of the LOAD SYSTEM DATA model and their conversion to GPU triangles.
// The record mirrors the draw dict of native/tools/compose_load.py (base()): PRIM 4 = one triangle (3 vertices),
// PRIM 6 = sprite (2 corner vertices). Coordinates are GS 1/16 units; the offset ofx/ofy is the XYOFFSET.
// emit_draw() applies the rasteriser rules of the Python model:
//   * both: the offset is applied exactly (ofs / 16) and a GS pixel is sampled at its integer coordinate, so the
//     position moves by +0.5 (PCSX2's software renderer, native/docs/pcsx2_compare.md);
//   * triangles: flat colour = the third vertex unless iip (Gouraud); texel = v / 16, sampled with the texture's
//     normalised size;
//   * sprites: the pixel centres X + 0.5 cover the GS pixels X in [ceil(a), ceil(b)); texture coordinate linear
//     between the corners (the GS _sprite rule).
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
    bool field_copy = false;  // sprite of the full-height stage: vertical filter of the field copy, texel fetch at the pixel (tex = 640 x 448)
    bool field_copy_alpha = false; // with field_copy: tex lies at the origin of the screen and its alpha counts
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
inline constexpr int64_t kGsAlphaSub = (int64_t(0x40) << 32) | 0x62;

// --field-phase-odd (dev): draw the picture of the other field. Its lines lie one frame line lower, so everything the
// game draws into a field moves up by one line and everything in the full-height stage by half a line. Default false.
inline bool& field_phase_odd() {
    static bool v = false;
    return v;
}

// Vertical emitter offset of the progressive picture (frame lines) for items emitted with an XYOFFSET without fraction.
// -0.5 is the game's own half pixel and cancels the +0.5 of the sampling rule.
inline double prog_dy(bool field_stage) {
    return -0.5 - (field_phase_odd() ? (field_stage ? 1.0 : 0.5) : 0.0);
}

// floor(x * 16) as the GS emitter's float -> 1/16 conversion (compose_load2.q16).
int32_t gs_q16(double x);

// Converts one draw record to GPU triangles appended to `out`.
void emit_draw(const GsDraw& d, GsBatch& out);
