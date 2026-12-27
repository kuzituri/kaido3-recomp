#include "ui/gs_draw.h"

#include <cmath>

namespace {


}  // namespace

int32_t gs_q16(double x) { return static_cast<int32_t>(std::floor(x * 16.0)); }

void emit_draw(const GsDraw& d, GsBatch& out) {
    if (d.clear) {
        out.clear_target(*d.target);
        return;
    }
    GsBlend blend = GsBlend::kNormal;
    bool half = false;
    if (d.abe && d.alpha == kGsAlphaHalf) {
        blend = GsBlend::kHalfReplace;
        half = true;
    } else if (d.abe && d.alpha == kGsAlphaAdd) {
        blend = GsBlend::kHalfAdd;
        half = true;
    } else if (d.abe && d.alpha == kGsAlphaSub) {
        blend = GsBlend::kSub;
        half = true;
    }
    const GpuTexture* tex = d.tme ? d.tex : nullptr;
    const float flags = d.field_copy ? (field_phase_odd() ? 192.0f : 64.0f) + (d.field_copy_alpha ? 2048.0f : 0.0f)
                                     : (d.tme ? 1.0f : 0.0f) + (d.ate ? 2.0f : 0.0f) + (half ? 4.0f : 0.0f);
    // texel coordinates (already divided by 16) -> normalised for the op's texture
    auto texel_u = [&](double u) { return d.tme ? static_cast<float>(u / tex->w) : 0.0f; };
    auto texel_v = [&](double v) { return d.tme ? static_cast<float>(v / tex->h) : 0.0f; };

    if (d.prim == 4) {
        // sampled at integer GS coordinates, the offset keeps its fraction: + 0.5 for the target's pixel centres
        const double ofx = d.ofx / 16.0 - 0.5, ofy = d.ofy / 16.0 - 0.5;
        GsVertex t[3];
        for (int k = 0; k < 3; ++k) {
            const GsVtx& s = d.verts[k];
            const GsVtx& c = d.iip ? s : d.verts[2];
            t[k] = GsVertex{static_cast<float>(s.x / 16.0 - ofx), static_cast<float>(s.y / 16.0 - ofy),
                            texel_u(s.u / 16.0), texel_v(s.v / 16.0), static_cast<float>(c.r), static_cast<float>(c.g),
                            static_cast<float>(c.b), static_cast<float>(c.a), flags};
        }
        out.add_triangle(*d.target, tex, blend, t);
        return;
    }

    // Sprite: corners from the two vertices (the GS _sprite rule, the swap for flipped sprites is implicit in
    // the linear mapping), colour from the second vertex.
    const double ofx = d.ofx / 16.0, ofy = d.ofy / 16.0;
    const GsVtx& v0 = d.verts[0];
    const GsVtx& v1 = d.verts[1];
    const double ax = v0.x / 16.0 - ofx, bx = v1.x / 16.0 - ofx;
    const double ay = v0.y / 16.0 - ofy, by = v1.y / 16.0 - ofy;
    const double u0 = v0.u / 16.0, u1 = v1.u / 16.0, w0 = v0.v / 16.0, w1 = v1.v / 16.0;
    const float r = static_cast<float>(v1.r), g = static_cast<float>(v1.g), b = static_cast<float>(v1.b),
                a = static_cast<float>(v1.a);
    auto corner = [&](double px, double py, double u, double w) {
        return GsVertex{static_cast<float>(px + 0.5), static_cast<float>(py + 0.5), texel_u(u), texel_v(w), r, g, b, a,
                        flags};
    };
    const GsVertex tl = corner(ax, ay, u0, w0), bl = corner(ax, by, u0, w1);
    const GsVertex tr = corner(bx, ay, u1, w0), br = corner(bx, by, u1, w1);
    const GsVertex t1[3] = {tl, bl, tr};
    const GsVertex t2[3] = {tr, bl, br};
    out.add_triangle(*d.target, tex, blend, t1);
    out.add_triangle(*d.target, tex, blend, t2);
}
