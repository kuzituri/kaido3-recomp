#pragma once
// Sub-part header -> per-draw material and GS state (port of native/tools/model_material.py decode_sub; spec FORMATS.md
// 10.8). Everything derived from the disc header is fact; the run-time inputs the EE adds (paint records, window fade,
// shadow override) are the PaintTable / fade / runtime rows below.
#include <cstdint>

#include "formats/car_setup.h"
#include "formats/model_pkg.h"

namespace carmat {

struct SubMat {
    uint32_t flags = 0, mask = 0, vi09 = 0;
    bool alpha_stage = false;      // alpha stage (drawn after the opaque stage of the object)
    float qw54[4] = {1, 1, 1, 1};  // material rgba scalars
    float qw53w = 0.0f;            // reflection strength
    float qw56 = 1.0f;             // ambient factor (FUN_00178C60 sets 1.0 everywhere)
    float disc_qw56 = 1.0f;        // disc header +0x10 of the sub-part (the value the 2576 wheel parts take as qw56)
    uint32_t prim = 0;             // GIF PRIM, low 11 bits (+0x48)
    uint64_t alpha_reg = 0;        // ALPHA_1 (+0x50)
    uint64_t clamp_tmpl = 0;       // CLAMP_1 template (+0x58)
    uint64_t test_reg = 0;         // TEST_1 (+0x60)
    uint32_t draw_flags = 0;       // +0x40
    uint8_t bank = 0;
    uint16_t block = 0;
    bool textured = false;         // PRIM TME
    bool mmag_linear = false;      // +0x40 bit 0x800000
    bool fbmsk_alpha = false;      // +0x40 bit 0x8000000: the alpha byte of the frame is not written
};

// Paint slots of the car: slot mask -> paint record (FUN_0017C970 looks up the first matching entry). Order and rule of
// native/tools/model_material.py PAINT (dict order: records 0..8, then the 0x20 alias of the lamp record).
struct PaintTable {
    static constexpr int kN = 10;
    uint32_t bit[kN] = {};
    carsetup::Paint rec[kN];
    static PaintTable from_setup(const carsetup::CarSetup& s);
};

struct Runtime {
    float fade = 0.0f;              // FUN_00181C00 window fade f (0 in the GARAGE upright pass)
    bool mirror_lod_alpha = false;  // the LOD1 table of the mirror pass: its FUN_00181C00 f is 1.0 (window alpha 1.0)
    uint32_t toc = 0;               // for the shadow override (2479 mesh 0 sub 0)
};

SubMat decode_sub(const modelpkg::Mesh& mesh, size_t sub, const PaintTable& paint, const Runtime& rt);

}  // namespace carmat
