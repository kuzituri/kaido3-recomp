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

// Paint slots of the car (slot mask bit -> record). Slots 0x1/2/4/8 come from the car record (CarSetup); the others are
// constants of the traced GARAGE car. TODO(oracle_3d_audit 13): the source of slots 0x200 / 0x40 / 0x80 / 0x100 (car
// description at ctx+0x7C..+0xBA) is not decoded; values of FORMATS 10.8.2.
struct PaintTable {
    carsetup::Paint slot[10];   // index: 0 = 0x1, 1 = 0x2, 2 = 0x4, 3 = 0x8, 4 = 0x200, 5 = 0x40, 6 = 0x80, 7 = 0x100
    static PaintTable from_setup(const carsetup::CarSetup& s);
};

struct Runtime {
    float fade = 0.0f;              // FUN_00181C00 window fade f (0 in the GARAGE)
    bool mirror_lod_alpha = false;  // the table drawn without the fade (LOD1 package of the mirror pass)
    uint32_t toc = 0;               // for the shadow override (2479 mesh 0 sub 0)
};

SubMat decode_sub(const modelpkg::Mesh& mesh, size_t sub, const PaintTable& paint, const Runtime& rt);

}  // namespace carmat
