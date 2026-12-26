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
    uint32_t place = 0;   // header +0x08 (parking areas: 0x08...... = the sky dome)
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
    bool carbon = false;           // second layer (header +0x70): carbon weave or cutting sheet
    uint8_t carbon_bank = 0;
    uint16_t carbon_block = 0;
    bool sheet_luster = false;     // second layer writes texel alpha (LUSTER); false keeps destination alpha (NORMAL)
    bool env_ref = false;          // the header names the picture that is reflected (header +0x70)
    uint8_t env_bank = 0;
    uint16_t env_block = 0;
    bool env_dst_alpha = false;   // reflection with the strength of the destination alpha (class A), else qw53.w (class B)
    bool maziora = false;         // FUN_00178500 state bit 8: MAZIORA normal-driven colour in model_vs.hlsl
};

// Paint slots of the car: slot mask -> paint record (FUN_0017C970 looks up the first matching entry). Order and rule of
// native/tools/model_material.py PAINT. Masks 0x10 (bonnet) and 0x20 (boot lid) come first and count only for carbon parts (FUN_00178500).
struct PaintTable {
    static constexpr int kN = 10;
    uint32_t carbon = 0;           // masks of the carbon parts (0x10 bonnet, 0x20 boot lid)
    bool sheet_bonnet = false;     // side 0 has a cutting sheet
    bool sheet_sides = false;      // side 1 has a cutting sheet
    bool luster_bonnet = false;    // side 0 luster flag
    bool luster_sides = false;     // side 1 luster flag
    bool maziora = false;          // rec+0 == -1: MAZIORA body paint
    uint32_t bit[kN] = {};
    carsetup::Paint rec[kN];
    static PaintTable from_setup(const carsetup::CarSetup& s);
};

// FUN_00178500: body paint mask bits and meshes that receive body paints.
constexpr uint32_t kBodyPaints = 0x23F;
bool is_painted(uint32_t mesh);

struct Runtime {
    float fade = 0.0f;              // FUN_00181C00 window fade f (0 in the GARAGE upright pass)
    bool mirror_lod_alpha = false;  // the LOD1 table of the mirror pass: its FUN_00181C00 f is 1.0 (window alpha 1.0)
    bool body = false;              // a body package: only some meshes take the body paint (is_painted)
    bool shared = false;            // the shared package of a car: its mesh 0 sub 0 is the ground shadow
};

SubMat decode_sub(const modelpkg::Mesh& mesh, size_t sub, const PaintTable& paint, const Runtime& rt);

}  // namespace carmat
