#include "ui/gs_draw.h"

#include <algorithm>
#include <cmath>

namespace {

// Larger pictures (DESIGN.md 24). The game cuts bars and frames into pieces whose edges lie between pixels; at its own resolution the
// pixel centres decide, so they fit. Here every upright or level edge moves to where the pixels of the game begin and end.
constexpr float kLevel = 2.0f / 16.0f;  // the ends of an edge are converted one by one and can differ by the last bit
constexpr uint32_t kSnapX = 1, kSnapY = 2;

double pixel_edge(double e) { return std::ceil(e - 0.5); }

// Sets the movement of a triangle whose vertices are marked, with the uv that belongs to the new places. The halves of upright rectangles
// also keep uv within what the pixels of the game read, so nothing beside the picture in its texture comes in.
void move_to_pixel_edges(GsVertex* t) {
    const double ax = double(t[1].x) - t[0].x, ay = double(t[1].y) - t[0].y, bx = double(t[2].x) - t[0].x, by = double(t[2].y) - t[0].y;
    const double det = ax * by - ay * bx;
    if (det == 0.0) return;
    const double au = double(t[1].u) - t[0].u, av = double(t[1].v) - t[0].v, bu = double(t[2].u) - t[0].u, bv = double(t[2].v) - t[0].v;
    const double ux = (au * by - bu * ay) / det, uy = (bu * ax - au * bx) / det;  // uv per pixel to the right and down
    const double vx = (av * by - bv * ay) / det, vy = (bv * ax - av * bx) / det;
    double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
    int legs = 0;
    for (int k = 0; k < 3; ++k) {
        GsVertex& p = t[k];
        const GsVertex& q = t[(k + 1) % 3];
        const double x = (p.snap & kSnapX) ? pixel_edge(p.x) : p.x, y = (p.snap & kSnapY) ? pixel_edge(p.y) : p.y;
        const double dx = x - p.x, dy = y - p.y;
        p.dx = static_cast<float>(dx);
        p.dy = static_cast<float>(dy);
        p.du = static_cast<float>(dx * ux + dy * uy);
        p.dv = static_cast<float>(dx * vx + dy * vy);
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
        legs |= (std::fabs(p.x - q.x) <= kLevel ? 1 : 0) | (std::fabs(p.y - q.y) <= kLevel ? 2 : 0);
    }
    if (legs != 3) return;
    double lo[2] = {1e9, 1e9}, hi[2] = {-1e9, -1e9};
    for (int k = 0; k < 4; ++k) {  // the outermost pixel centres of the game
        const double x = ((k & 1) ? x1 - 0.5 : x0 + 0.5) - t[0].x, y = ((k & 2) ? y1 - 0.5 : y0 + 0.5) - t[0].y;
        const double uv[2] = {t[0].u + x * ux + y * uy, t[0].v + x * vx + y * vy};
        for (int c = 0; c < 2; ++c) {
            lo[c] = std::min(lo[c], uv[c]);
            hi[c] = std::max(hi[c], uv[c]);
        }
    }
    for (int k = 0; k < 3; ++k) {
        t[k].u_min = static_cast<float>(lo[0]);
        t[k].v_min = static_cast<float>(lo[1]);
        t[k].u_max = static_cast<float>(hi[0]);
        t[k].v_max = static_cast<float>(hi[1]);
    }
}

// Marks the last triangle of the batch. Its corners share their marks with the same corners of the triangles before it, so strips and fans
// with slanted parts stay joined.
void snap_last_triangle(GsBatch& out) {
    size_t n = 0;
    GsVertex* all = out.last_op_vertices(n);  // of the op of the last triangle
    GsVertex* t = all + n - 3;
    for (int k = 0; k < 3; ++k) {
        GsVertex &p = t[k], &q = t[(k + 1) % 3];
        uint32_t m = 0;
        if (std::fabs(p.x - q.x) <= kLevel) m |= kSnapX;
        if (std::fabs(p.y - q.y) <= kLevel) m |= kSnapY;
        if (m == (kSnapX | kSnapY)) continue;  // no length
        p.snap |= m;
        q.snap |= m;
    }
    constexpr size_t kBack = 16 * 3;  // triangles of one shape follow each other
    const size_t from = n > kBack + 3 ? n - 3 - kBack : 0;
    bool grew = true;
    size_t first = n - 3;
    while (grew) {
        grew = false;
        for (size_t a = first; a < n; ++a) {
            for (size_t s = from; s < n; ++s) {
                if (all[s].x != all[a].x || all[s].y != all[a].y || all[s].snap == all[a].snap) continue;
                all[s].snap = all[a].snap = all[s].snap | all[a].snap;
                first = std::min(first, s - s % 3);
                grew = true;
            }
        }
    }
    for (size_t s = first; s < n; s += 3) move_to_pixel_edges(all + s);
}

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
        if (d.target->w == 640) snap_last_triangle(out);  // not the course map of the race: its road is no upright shape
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
    const bool snap = !d.field_copy && d.target->w == 640;
    out.add_triangle(*d.target, tex, blend, t1);
    if (snap) snap_last_triangle(out);
    out.add_triangle(*d.target, tex, blend, t2);
    if (snap) snap_last_triangle(out);
}
