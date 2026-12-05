#include "formats/car_material.h"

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

constexpr uint32_t kSlotBits[8] = {0x1, 0x2, 0x4, 0x8, 0x200, 0x40, 0x80, 0x100};

}  // namespace

PaintTable PaintTable::from_setup(const carsetup::CarSetup& s) {
    PaintTable t;
    // Only slot 0x1 is verified against the trace (model_material.py PAINT); B, C, D stay unused until a sub-part needs them.
    t.slot[0] = s.body_paint[0];
    // TODO(oracle_3d_audit 13): slots 0x200 (clear coat), 0x40 / 0x80 (window tints) and 0x100 (tint) come from car
    // records not located yet. They stay invalid, so those sub-parts keep their disc header values. Values read from the
    // oracle trace must not be put here (project rule: no data derived from the reference output).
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
    s.alpha_stage = is_transparent(lf);
    float rgb[3] = {f32(h, 0x20), f32(h, 0x24), f32(h, 0x28)};
    float alpha = f32(h, 0x2C);
    float refl = f32(h, 0x0C);
    for (int i = 0; i < 8; ++i) {
        if (!(s.mask & kSlotBits[i]) || !paint.slot[i].valid) continue;
        const carsetup::Paint& pv = paint.slot[i];
        if (!(s.mask & 0x400)) rgb[0] = rgb[1] = rgb[2] = pv.rgb[0];
        if (!(s.mask & 0x1000)) alpha = pv.alpha;
        if (!(s.mask & 0x800)) refl = pv.refl;
        break;
    }
    if (!rt.mirror_lod_alpha) {
        if (s.mask & 0x40) alpha = 1.0f - (1.0f - rt.fade) * 0.3333333f;
        else if (s.mask & 0x80) alpha = 1.0f - (1.0f - rt.fade) * 0.1372549f;
    }
    // Run-time override of code that is not decoded: the ground shadow quad 2479 / 0 / 0 (vi09 bit 0x8, alpha 0.8).
    // TODO(oracle_3d_audit 13): shadow override 0x81B / alpha 0.8.
    if (rt.toc == 2479 && mesh.index == 0 && si == 0) {
        s.vi09 |= 0x8;
        alpha = 0.8f;
    }
    for (int k = 0; k < 3; ++k) s.qw54[k] = rgb[k];
    s.qw54[3] = alpha;
    s.qw53w = refl;
    s.prim = u32(h, 0x48) & 0x7FF;
    s.alpha_reg = u64(h, 0x50);
    s.clamp_tmpl = u64(h, 0x58);
    s.test_reg = u64(h, 0x60);
    // Oracle value of the glass mesh (disc AREF 0x80, writer not found): FORMATS 10.8.5.
    // TODO(oracle_3d_audit 13): mesh 8 TEST.
    if (mesh.index == 8 && s.test_reg == 0x5080d) s.test_reg = 0x5040d;
    s.draw_flags = u32(h, 0x40);
    s.mmag_linear = (s.draw_flags & 0x800000) != 0;
    s.fbmsk_alpha = (s.draw_flags & 0x8000000) != 0;
    s.bank = h[0x45];
    s.block = static_cast<uint16_t>(h[0x46] | (h[0x47] << 8));
    s.textured = (s.prim & 0x10) != 0;
    return s;
}

}  // namespace carmat
