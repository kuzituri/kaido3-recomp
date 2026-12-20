#include "formats/tyre_rewrite.h"

#include <vector>

namespace tyre {
namespace {

uint32_t le32(const std::vector<uint8_t>& h, size_t o) {
    return static_cast<uint32_t>(h[o]) | (static_cast<uint32_t>(h[o + 1]) << 8) | (static_cast<uint32_t>(h[o + 2]) << 16) |
           (static_cast<uint32_t>(h[o + 3]) << 24);
}

// Per-vertex flag u16 array of a sub-part (sequential over all batches). Empty when the sub-part has no extended header.
std::vector<uint16_t> flag_array(const modelpkg::SubPart& sp) {
    std::vector<uint16_t> f;
    if ((sp.flags & 0x10000) == 0 || sp.header.size() < 0xB0) return f;
    const uint32_t bytes = le32(sp.header, 0xA0);
    const size_t n = bytes / 2;
    if (0xB0 + n * 2 > sp.header.size()) return f;
    f.resize(n);
    for (size_t i = 0; i < n; ++i) f[i] = static_cast<uint16_t>(sp.header[0xB0 + 2 * i] | (sp.header[0xB0 + 2 * i + 1] << 8));
    return f;
}

struct Coeffs {
    double W, rim, f19, f18, f27, f20, f24, f21, f22, p0, p2;
};

Coeffs coeffs(const carsetup::TyreParams& P) {
    Coeffs c;
    c.W = static_cast<double>(P.width_m) * 1000.0;
    c.rim = static_cast<double>(P.rim_in) * 2.54;
    c.f19 = ((c.W - 135.0) / 2.0) / 1000.0;
    c.f18 = (((static_cast<double>(P.rim_width_in) - 4.0) / 2.0) * 2.54) / 100.0;
    c.f27 = c.rim + (((c.W / 10.0) * P.aspect * 100.0) / 100.0) * 2.0;
    c.f20 = c.f27 - 4.0;
    c.f24 = c.rim - 8.0;
    c.f21 = c.rim - 2.0;
    c.f22 = c.rim + 4.0;
    c.p0 = P.rim_in;
    c.p2 = P.rim_width_in;
    return c;
}

// FUN_0017d2b0 on one vertex. variant 0 = rim model (reference 13 in), 1 = tyre model (10 in).
void rewrite_vertex(float pos[3], uint16_t fl, const Coeffs& c, int side, int variant) {
    double x = pos[0], y = pos[1], z = pos[2];
    if (fl & 2) z = side == 1 ? z + c.f19 : z - c.f19;
    if (fl & 4) z *= c.W / 135.0;
    if (fl & 8) z = side == 1 ? z + c.f18 : z - c.f18;
    if (fl & 0x10) z *= c.p2 / 4.0;
    double s = 1.0;
    const bool v0 = variant == 0;
    if (fl & 0x20) s *= c.f27 / (v0 ? 50.57 : 42.95);
    if (fl & 0x40) s *= c.f20 / (v0 ? 46.57 : 38.95);
    if (fl & 0x80) s *= c.f24 / (v0 ? 25.02 : 17.4);
    if (fl & 0x100) s *= c.f21 / (v0 ? 31.02 : 23.4);
    if (fl & 0x200) s *= c.p0 / (v0 ? 13.0 : 10.0);
    if (fl & 0x400) s *= c.f22 / (v0 ? 37.02 : 29.4);
    pos[0] = static_cast<float>(x * s);
    pos[1] = static_cast<float>(y * s);
    pos[2] = static_cast<float>(z);
}

void rewrite_sub(modelpkg::SubPart& sp, const Coeffs& c, int side, int variant) {
    const std::vector<uint16_t> flags = flag_array(sp);
    size_t k = 0;
    for (modelpkg::Batch& b : sp.batches) {
        for (modelpkg::Vertex& v : b.verts) {
            const uint16_t fl = k < flags.size() ? flags[k] : 0;
            ++k;
            rewrite_vertex(v.pos, fl, c, side, variant);
        }
    }
}

}  // namespace

void rewrite_tyre_mesh(modelpkg::Package& pkg, size_t mesh_list_pos, const carsetup::TyreParams& p, int side) {
    if (mesh_list_pos >= pkg.model.meshes.size()) return;
    const Coeffs c = coeffs(p);
    for (modelpkg::SubPart& sp : pkg.model.meshes[mesh_list_pos].subs) rewrite_sub(sp, c, side, 1);
}

void rewrite_rim(modelpkg::Package& pkg, const carsetup::TyreParams& p) {
    if (pkg.model.meshes.size() < 2) return;
    const Coeffs c = coeffs(p);
    const double t = (static_cast<double>(p.rim_in) - 13.0) / 7.0;
    modelpkg::Mesh& m0 = pkg.model.meshes[0];
    const modelpkg::Mesh& m1 = pkg.model.meshes[1];
    for (size_t si = 0; si < m0.subs.size() && si < m1.subs.size(); ++si) {
        modelpkg::SubPart& s0 = m0.subs[si];
        const modelpkg::SubPart& s1 = m1.subs[si];
        std::vector<modelpkg::Vertex*> a;
        std::vector<const modelpkg::Vertex*> b;
        for (modelpkg::Batch& bt : s0.batches)
            for (modelpkg::Vertex& v : bt.verts) a.push_back(&v);
        for (const modelpkg::Batch& bt : s1.batches)
            for (const modelpkg::Vertex& v : bt.verts) b.push_back(&v);
        const size_t n = a.size() < b.size() ? a.size() : b.size();
        for (size_t i = 0; i < n; ++i)
            for (int k = 0; k < 3; ++k)
                a[i]->pos[k] = static_cast<float>(a[i]->pos[k] * (1.0 - t) + static_cast<double>(b[i]->pos[k]) * t);
        rewrite_sub(s0, c, 0, 0);
    }
    // Also resize the race-mode wheel face / spin-blur meshes (meshes 2..10, e.g. TOC 2582 meshes 2/3/4)
    // which carry the same per-vertex rim-diameter / rim-width rewrite flags as mesh 0.
    for (size_t mi = 2; mi < pkg.model.meshes.size(); ++mi) {
        for (modelpkg::SubPart& sp : pkg.model.meshes[mi].subs) {
            rewrite_sub(sp, c, 0, 0);
        }
    }
}

}  // namespace tyre
