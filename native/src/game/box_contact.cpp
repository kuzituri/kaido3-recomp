#include "game/box_contact.h"

#include <cmath>
#include <utility>

namespace game {
namespace {

using ee::V3;

struct Local {
    float v[3];
    unsigned out;   // bits 1, 2: beyond +x, -x; 4, 8: y; 16, 32: z
};

// Corner i of a box: bit 0 = -x, bit 1 = -y, bit 2 = -z.
V3 corner(const Obb& o, int i) {
    V3 p = o.c;
    for (int k = 0; k < 3; ++k) p = ee::add(p, ee::scale(o.ax[k], (i >> k & 1) != 0 ? -o.h[k] : o.h[k]));
    return p;
}

// A point in the frame of a box whose faces lie at -1 and 1.
Local to_box(const Obb& o, const V3& p) {
    Local l{};
    const V3 d = ee::sub(p, o.c);
    for (int k = 0; k < 3; ++k) {
        l.v[k] = ee::dot(d, o.ax[k]).v / o.h[k].v;
        if (l.v[k] > 1.0f) l.out |= 1u << (2 * k);
        else if (l.v[k] < -1.0f) l.out |= 2u << (2 * k);
    }
    return l;
}

// FUN_0015D890: the faces of `o` that have all of `other` outside.
unsigned faces_between(const Obb& o, const Obb& other) {
    unsigned out = 0;
    const V3 d = ee::sub(other.c, o.c);
    for (int k = 0; k < 3; ++k) {
        float r = 1.0f;
        for (int i = 0; i < 3; ++i) r += std::fabs(other.h[i].v * ee::dot(other.ax[i], o.ax[k]).v / o.h[k].v);
        const float c = ee::dot(d, o.ax[k]).v / o.h[k].v;
        if (c - r > 0.0f) out |= 1u << (2 * k);
        else if (c + r < 0.0f) out |= 2u << (2 * k);
    }
    return out;
}

// Normal of face f: 0..2 = +x, +y, +z, 3..5 = the opposite ones.
V3 face(const Obb& o, int f) { return f < 3 ? o.ax[f] : ee::neg(o.ax[f - 3]); }

// FUN_0015F8C0: corners of `a` through the faces of `b`. `time` is the earliest crossing found so far (1 = this frame).
void sweep_corners(const Obb& a_prev, const Obb& a, const Obb& b_prev, const Obb& b, float sign, float& time, BoxContact& out) {
    for (int i = 0; i < 8; ++i) {
        const Local p = to_box(b_prev, corner(a_prev, i)), q = to_box(b, corner(a, i));
        const unsigned through = p.out & ~q.out;
        if ((p.out & q.out) != 0 || through == 0) continue;
        float best = time;
        int hit = 0;
        for (int k = 0; k < 3; ++k) {
            const bool plus = (through >> (2 * k) & 1u) != 0, minus = (through >> (2 * k) & 2u) != 0;
            if (!plus && !minus) continue;
            const float way = plus ? p.v[k] - 1.0f : -(p.v[k] + 1.0f), speed = plus ? p.v[k] - q.v[k] : q.v[k] - p.v[k];
            if (!(way < best * speed)) continue;
            const float t = way / speed;
            bool inside = true;
            for (int m = 0; m < 3; ++m)
                if (m != k && !(std::fabs(t * (q.v[m] - p.v[m]) + p.v[m]) < 1.0f)) inside = false;
            if (!inside) continue;
            best = t;
            hit = plus ? k : k + 3;
        }
        if (!(best < time)) continue;
        time = best;
        const V3 n = face(b, hit), at = corner(a, i);
        out.point = at;
        out.normal = out.push = ee::scale(n, sign);
        out.depth = b.h[hit % 3].v - ee::dot(ee::sub(at, b.c), n).v;
    }
}

// FUN_0015F390: the corner of `a` that has the longest way out of `b` along `dir`.
void deepest_corner(const Obb& a, const Obb& b, const V3& dir, float sign, BoxContact& out) {
    float d[3];
    for (int k = 0; k < 3; ++k) d[k] = ee::dot(b.ax[k], dir).v / b.h[k].v;
    if (d[0] == 0.0f && d[1] == 0.0f && d[2] == 0.0f) return;
    float longest = 0.0f;
    int which = -1, exit = -1;
    for (int i = 0; i < 8; ++i) {
        const Local p = to_box(b, corner(a, i));
        if (p.out != 0) continue;
        float t = 3.4028235e+38f;
        int f = -1;
        for (int k = 0; k < 3; ++k) {
            if (d[k] == 0.0f) continue;
            const float way = d[k] > 0.0f ? 1.0f - p.v[k] : p.v[k] + 1.0f, speed = std::fabs(d[k]);
            if (way < t * speed) t = way / speed, f = d[k] > 0.0f ? k : k + 3;
        }
        if (t > longest) longest = t, which = i, exit = f;
    }
    if (which < 0 || exit < 0 || !(longest > out.depth)) return;
    out.point = corner(a, which);
    out.normal = ee::scale(face(b, exit), sign);
    out.push = ee::scale(dir, sign);
    out.depth = longest;
}

constexpr int kEdge[12][2] = {{0, 1}, {0, 2}, {0, 4}, {1, 3}, {1, 5}, {2, 3}, {2, 6}, {3, 7}, {4, 5}, {4, 6}, {5, 7}, {6, 7}};

// FUN_0015ED50: does edge e of `a` pass through a face of `b`?
bool edge_crosses(const Obb& a, const Obb& b, int e) {
    const Local p = to_box(b, corner(a, kEdge[e][0])), q = to_box(b, corner(a, kEdge[e][1]));
    if ((p.out & q.out) != 0) return false;
    const unsigned faces = p.out ^ q.out;
    for (int k = 0; k < 3; ++k) {
        for (int s = 0; s < 2; ++s) {
            if ((faces >> (2 * k + s) & 1u) == 0) continue;
            const float t = (p.v[k] - (s == 0 ? 1.0f : -1.0f)) / (p.v[k] - q.v[k]);
            bool inside = true;
            for (int m = 0; m < 3; ++m)
                if (m != k && !(std::fabs(t * (q.v[m] - p.v[m]) + p.v[m]) <= 1.0f)) inside = false;
            if (inside) return true;
        }
    }
    return false;
}

// Outward direction of an edge: the sum of the normals of its two faces.
V3 edge_normal(const Obb& o, int e) {
    V3 n{};
    const int along = kEdge[e][0] ^ kEdge[e][1];
    for (int k = 0; k < 3; ++k)
        if ((along >> k & 1) == 0) n = ee::add(n, (kEdge[e][0] >> k & 1) != 0 ? ee::neg(o.ax[k]) : o.ax[k]);
    return n;
}

// FUN_0015E900: two edges that cross.
void crossing_edges(const Obb& a, const Obb& b, const V3& dir, BoxContact& out) {
    float least = 100000.0f;
    BoxContact c;
    for (int i = 0; i < 12; ++i) {
        if (!edge_crosses(a, b, i)) continue;
        const V3 a0 = corner(a, kEdge[i][0]), a1 = corner(a, kEdge[i][1]), ea = ee::sub(a1, a0);
        for (int j = 0; j < 12; ++j) {
            if (!edge_crosses(b, a, j)) continue;
            const V3 b0 = corner(b, kEdge[j][0]), b1 = corner(b, kEdge[j][1]), eb = ee::sub(b1, b0);
            V3 n = ee::cross(ea, eb);
            const float len = std::sqrt(ee::dot(n, n).v);
            if (len == 0.0f) continue;
            n = ee::scale(n, 1.0f / len);
            if (ee::dot(n, edge_normal(b, j)).v < 0.0f) n = ee::neg(n);
            const float depth = ee::dot(ee::sub(b0, a0), n).v;
            if (depth < 0.001f) continue;
            const V3 mid = ee::scale(ee::sub(ee::add(a0, a1), ee::add(b0, b1)), 0.5f);
            const float far = ee::dot(mid, mid).v;
            if (ee::dot(ea, ea).v < far && ee::dot(eb, eb).v < far) continue;
            if (!(ee::dot(dir, n).v > 0.0f) || !(depth < least)) continue;
            least = depth;
            c.point = ee::scale(ee::add(b0, b1), 0.5f);
            c.normal = c.push = n;
            c.depth = depth;
        }
    }
    if (least < 100000.0f && least > out.depth) out = c;
}

}  // namespace

bool boxes_kept_apart(const Obb& a_prev, const Obb& a, const Obb& b_prev, const Obb& b) {
    return (faces_between(a_prev, b_prev) & faces_between(a, b)) != 0 || (faces_between(b_prev, a_prev) & faces_between(b, a)) != 0;
}

bool boxes_overlap(const Obb& a, const Obb& b) { return faces_between(a, b) == 0 && faces_between(b, a) == 0; }

bool swept_box_contact(const Obb& a_prev, const Obb& a, const Obb& b_prev, const Obb& b, BoxContact& out) {
    float time = 2.0f;
    sweep_corners(a_prev, a, b_prev, b, 1.0f, time, out);
    sweep_corners(b_prev, b, a_prev, a, -1.0f, time, out);
    return time < 1.01f;
}

bool deep_box_contact(const Obb& a, const Obb& b, const V3& dir, BoxContact& out) {
    out.depth = 0.0f;
    if (!boxes_overlap(a, b)) return false;
    deepest_corner(a, b, dir, 1.0f, out);
    deepest_corner(b, a, ee::neg(dir), -1.0f, out);
    if (out.depth <= 0.0f) crossing_edges(a, b, dir, out);
    return out.depth > 0.0f;
}

}  // namespace game
