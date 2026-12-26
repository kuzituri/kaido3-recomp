#include "formats/car_material.h"

#include <algorithm>
#include <cstring>

namespace carmat {
namespace {

uint32_t u32(const std::vector<uint8_t>& h, size_t o) {
    return static_cast<uint32_t>(h[o]) | (static_cast<uint32_t>(h[o + 1]) << 8) | (static_cast<uint32_t>(h[o + 2]) << 16) |
           (static_cast<uint32_t>(h[o + 3]) << 24);
}
uint64_t u64(const std::vector<uint8_t>& h, size_t o) { return u32(h, o) | (static_cast<uint64_t>(u32(h, o + 4)) << 32); }
float f32(const std::vector<uint8_t>& h, size_t o) {
    const uint32_t v = u32(h, o);
    float f;
    std::memcpy(&f, &v, sizeof f);
    return f;
}

// FUN_001A2D60 (once per sub-part at load).
uint32_t load_flags(uint32_t flags) {
    if (flags & 0x400) return flags & 0xFFFFFFFAu;
    if (flags & 0x100) return flags | 1u;
    return flags;
}

bool is_transparent(uint32_t flags) {
    if (flags & 0x2000000) return false;
    return (flags & 0x4000000) != 0 || (flags & 0x100000) != 0;
}

}  // namespace

// FUN_00178500: the slots of the body package that take the body paints: the body, roof, bonnet, boot, side and wing meshes. The others keep
// the colour of the header even where a sub-part has a paint mask (the tail lamps of the Audi RS6, mesh 14).
bool is_painted(uint32_t mesh) {
    return mesh == 0 || (mesh >= 4 && mesh <= 6) || mesh == 0x33 || mesh == 0x34 || mesh == 0x37 || mesh == 0x38 || mesh >= 0x100;
}

// Paint slot masks of the records (FUN_00185EB0 order, model_material.py SLOT_OF_RECORD).
PaintTable PaintTable::from_setup(const carsetup::CarSetup& s) {
    static constexpr uint32_t kRecordSlot[9] = {0x1, 0x2, 0x4, 0x8, 0x10, 0x40, 0x80, 0x100, 0x200};
    PaintTable t;
    t.carbon = (s.carbon_bonnet ? 0x10u : 0u) | (s.carbon_boot ? 0x20u : 0u);
    t.sheet_bonnet = s.sheet_bonnet;
    t.sheet_sides = s.sheet_sides;
    t.luster_bonnet = s.luster_bonnet;
    t.luster_sides = s.luster_sides;
    t.maziora = s.maziora;
    t.bit[0] = t.carbon;
    t.rec[0] = s.paint[4];
    for (int i = 0; i < 9; ++i) {
        if (i == 4) continue;
        t.bit[i + 1] = kRecordSlot[i];
        t.rec[i + 1] = s.paint[i];
    }
    return t;
}

SubMat decode_sub(const modelpkg::Mesh& mesh, size_t si, const PaintTable& paint, const Runtime& rt) {
    SubMat s;
    const modelpkg::SubPart& sp = mesh.subs[si];
    const std::vector<uint8_t>& h = sp.header;
    s.flags = u32(h, 0);
    const uint32_t lf = load_flags(s.flags);
    s.vi09 = (lf & 0xFFFF) | 0x800;
    s.mask = u32(h, 4);
    s.place = u32(h, 8);
    s.alpha_stage = is_transparent(lf);
    float rgb[3] = {f32(h, 0x20), f32(h, 0x24), f32(h, 0x28)};
    float alpha = f32(h, 0x2C);
    float refl = f32(h, 0x0C);
    const uint32_t paints = rt.body && !is_painted(mesh.index) ? s.mask & ~kBodyPaints : s.mask;
    for (int i = 0; i < PaintTable::kN; ++i) {
        if (!(paints & paint.bit[i])) continue;
        const carsetup::Paint& pv = paint.rec[i];
        if (!(s.mask & 0x400)) {
            for (int k = 0; k < 3; ++k) rgb[k] = pv.rgb[k];
        }
        if (!(s.mask & 0x1000)) alpha = pv.alpha;
        if (!(s.mask & 0x800)) refl = pv.refl;
        // FUN_00178500: MAZIORA applies to body slot masks 0x1..0x8 (excluding carbon bonnet/boot matched at i == 0)
        // when the sub-part uses the reflective-paint program (state bit 0x400).
        if (paint.maziora && (paint.bit[i] & 0xFu) != 0 && (s.vi09 & 0x400u) != 0) s.maziora = true;
        break;
    }
    // Window tints (FUN_00181C00 case 0x16): alpha = 1 - (1 - f) * k with f = 0 in the upright pass and f = 1 in the
    // mirror pass (LOD1 table). model_material.py FADE_A / FADE_B.
    const float fade = rt.mirror_lod_alpha ? 1.0f : rt.fade;
    if (s.mask & 0x40) {
        alpha = 1.0f - (1.0f - fade) * 0.3333333f;
    } else if (s.mask & 0x80) {
        alpha = 1.0f - (1.0f - fade) * 0.1372549f;
    }
    // Ground shadow quad (shared package, mesh 0, sub 0): FUN_00182FB0 (P = car draw object) ORs 0x18 into the flags (vi09 0x81B),
    // sets rgb 1.0 and alpha = max(P+0x49C, min(P+0x4A0, 0.114*P+0x1A4 + 0.587*P+0x1A0 + 0.29*P+0x1A8)), in that
    // float order (mula/madda/madd). Inputs (oracle_3d_audit 13.2, FACT): FUN_003658D0 stores the code constant
    // float [0x3CADE8] = 0.8 to P+0x49C and P+0x4A0 (0x365abc / 0x365ac8, unconditional); FUN_00184980 zeroes
    // P+0x1A0..0x1A8 when it initialises the object, and nothing writes them in the GARAGE.
    if (rt.shared && mesh.index == 0 && si == 0) {
        s.vi09 |= 0x8;
        for (int k = 0; k < 3; ++k) rgb[k] = 1.0f;
        constexpr float kFloor = 0.8f;  // P+0x49C
        constexpr float kCeil = 0.8f;   // P+0x4A0
        const float c[3] = {0.0f, 0.0f, 0.0f};  // P+0x1A0, +0x1A4, +0x1A8
        const float luma = (0.114f * c[1] + 0.587f * c[0]) + 0.29f * c[2];
        alpha = std::max(kFloor, std::min(kCeil, luma));
    }
    for (int k = 0; k < 3; ++k) s.qw54[k] = rgb[k];
    s.qw54[3] = alpha;
    s.qw53w = refl;
    s.prim = u32(h, 0x48) & 0x7FF;
    s.alpha_reg = u64(h, 0x50);
    s.clamp_tmpl = u64(h, 0x58);
    s.test_reg = u64(h, 0x60);
    // FUN_001A2D60 (load fix-up): draw flags & 0x200000 -> TEST_1 low halfword = (TEST & 0xF00F) | 0x400, i.e. AREF is
    // forced to 0x40 (mesh 8 glass: 0x5080d -> 0x5040d). model_material.py decode_sub.
    if (u32(h, 0x40) & 0x200000) s.test_reg = (s.test_reg & ~0xFFFFull) | ((s.test_reg & 0xF00Full) | 0x400ull);
    s.draw_flags = u32(h, 0x40);
    s.mmag_linear = (s.draw_flags & 0x800000) != 0;
    s.fbmsk_alpha = (s.draw_flags & 0x8000000) != 0;
    s.disc_qw56 = f32(h, 0x10);    // kept apart from qw56: the default 1.0 stays for every package but the wheel parts
    s.bank = h[0x45];
    s.block = static_cast<uint16_t>(h[0x46] | (h[0x47] << 8));
    s.textured = (s.prim & 0x10) != 0;
    // FUN_00178C60 gives every reflecting sub of the body slots its class by the paint mask alone (header +8: 4 = A, 2 = B). An untextured
    // sub without a mask reflects at full strength (the canards of the Mazda FC3S). Other packages: the rule read from their draws.
    s.env_dst_alpha = rt.body ? (s.mask & 0x3C0) == 0 : s.textured && s.qw53w == 0.0f;
    if (s.flags & 0x80) {
        if (s.mask & 0x20) {
            if (paint.carbon & 0x20) {
                s.carbon = true;
                s.carbon_bank = h[0x75];
                s.carbon_block = static_cast<uint16_t>(h[0x76] | (h[0x77] << 8));
                s.sheet_luster = false;
            }
        } else if (s.mask & 0x10) {
            if (paint.sheet_bonnet || (paint.carbon & 0x10)) {
                s.carbon = true;
                s.carbon_bank = h[0x75];
                s.carbon_block = static_cast<uint16_t>(h[0x76] | (h[0x77] << 8));
                s.sheet_luster = paint.sheet_bonnet && paint.luster_bonnet;
            }
        } else if ((s.mask & 0x7) && paint.sheet_sides) {
            s.carbon = true;
            s.carbon_bank = h[0x75];
            s.carbon_block = static_cast<uint16_t>(h[0x76] | (h[0x77] << 8));
            s.sheet_luster = paint.luster_sides;
        }
    }
    if (s.flags & 0x80000) {   // FUN_00199F50
        s.env_ref = true;
        s.env_bank = h[0x75];
        s.env_block = static_cast<uint16_t>(h[0x76] | (h[0x77] << 8));
    }
    return s;
}

}  // namespace carmat
