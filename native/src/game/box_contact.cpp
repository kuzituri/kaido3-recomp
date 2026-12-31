#include "game/box_contact.h"


#include <utility>

namespace game {
namespace {

using ee::V3;

using ee::F;
using Local = BoxPair::Local;
using Relation = BoxPair::Relation;

// Corner i of a box: bit 0 = -x, bit 1 = -y, bit 2 = -z.
const V3& corner(const Obb& o, int i) { return o.corners[i]; }

F& at(V3& v, int k) { return k == 0 ? v.x : k == 1 ? v.y : v.z; }

void set_out(Local& l) {
    l.out = 0;
    for (int k = 0; k < 3; ++k) {
        if (l.v[k] > F(1.0f)) l.out |= 1u << (2 * k);
        else if (l.v[k] < F(-1.0f)) l.out |= 2u << (2 * k);
    }
}

// FUN_0015A280: the centre of `other` in the frame of `o`, whose faces lie at -1 and 1.
void place_centre(const Obb& o, const Obb& other, Relation& r) {
    for (int k = 0; k < 3; ++k) r.centre[k] = (F(1.0f) / o.half[k]) * (ee::dot(other.c, o.ax[k]) - o.plane[k]) + F(1.0f);
}

// FUN_0015D890: the faces of the frame that have all of the other box outside.
void set_faces(Relation& r) {
    r.faces = 0;
    for (int k = 0; k < 3; ++k) {
        const F reach = ee::fabs(r.half[2][k]) + ee::fabs(r.half[0][k]) + ee::fabs(r.half[1][k]) + F(1.0f);
        if (r.centre[k] - reach > F(0.0f)) r.faces |= 1u << (2 * k);
        else if (r.centre[k] + reach < F(0.0f)) r.faces |= 2u << (2 * k);
    }
}

// FUN_0015A360 and FUN_0015D520: `other` in the frame of `o`; the corners follow from each other.
void relate(const Obb& o, const Obb& other, Relation& r) {
    place_centre(o, other, r);
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k) r.half[i][k] = (F(1.0f) / o.half[k]) * other.half[i] * ee::dot(other.ax[i], o.ax[k]);
    set_faces(r);
    static constexpr struct { int to, from, axis; float step; } kWalk[7] = {
        {1, 0, 0, -2.0f}, {3, 1, 1, -2.0f}, {2, 3, 0, 2.0f}, {6, 2, 2, -2.0f}, {4, 6, 1, 2.0f}, {5, 4, 0, -2.0f}, {7, 5, 1, -2.0f}};
    for (int k = 0; k < 3; ++k) {   // vector unit: other rounding than the sums above
        const auto add = [](F a, F b) { return F(ee::vu_add(a.v, b.v)); };
        r.corners[0].v[k] = add(add(add(r.centre[k], r.half[0][k]), r.half[1][k]), r.half[2][k]);
        for (const auto& w : kWalk) r.corners[w.to].v[k] = add(r.corners[w.from].v[k], F(w.step) * r.half[w.axis][k]);
    }
    for (Local& l : r.corners) set_out(l);
}

// Second half of FUN_0015DB80: the boxes were pushed apart, the corners move along.
void move_relation(const Obb& o, const Obb& other, Relation& r) {
    const F old[3] = {r.centre[0], r.centre[1], r.centre[2]};
    place_centre(o, other, r);
    set_faces(r);
    for (Local& l : r.corners) {
        for (int k = 0; k < 3; ++k) l.v[k] = ee::vu_add(l.v[k].v, ee::vu_add(r.centre[k].v, -old[k].v));
        set_out(l);
    }
}

// Normal of face f: 0..2 = +x, +y, +z, 3..5 = the opposite ones.
V3 face(const Obb& o, int f) { return f < 3 ? o.ax[f] : ee::neg(o.ax[f - 3]); }

// FUN_0015F8C0: corners of `a` through the faces of `b`. `time` is the earliest crossing found so far (1 = this frame).
void sweep_corners(const Relation& before, const Relation& now, const Obb& a, const Obb& b, float sign, F& time, BoxContact& out) {
    const F one = 1.0f;
    for (int i = 0; i < 8; ++i) {
        const Local &p = before.corners[i], &q = now.corners[i];
        if ((p.out & q.out) != 0) continue;
        const unsigned crossed = p.out & ~q.out;
        if (crossed == 0) continue;
        F best = time;
        int hit = 0;
        for (int k = 0; k < 3; ++k) {
            const bool plus = (crossed >> (2 * k) & 1u) != 0;
            if (!plus && (crossed >> (2 * k + 1) & 1u) == 0) continue;
            const F way = plus ? p.v[k] - one : -(p.v[k] + one), speed = plus ? p.v[k] - q.v[k] : q.v[k] - p.v[k];
            if (!(way < best * speed)) continue;
            const F t = way / speed;
            bool inside = true;
            for (int m = 0; m < 3; ++m)
                if (m != k && !(ee::fabs(t * (q.v[m] - p.v[m]) + p.v[m]) < one)) inside = false;
            if (!inside) continue;
            best = t;
            hit = plus ? k : k + 3;
        }
        if (!(best < time)) continue;
        time = best;
        const V3 n = face(b, hit), at = corner(a, i);
        out.point = at;
        out.normal = out.push = ee::scale(n, sign);
        out.depth = -(ee::dot(n, at) - b.plane[hit]).v;
    }
}

// FUN_0015F390: the corner of `a` that has the longest way out of `b` along `dir`.
void deepest_corner(const Relation& now, const Obb& a, const Obb& b, const V3& dir, float sign, BoxContact& out) {
    const F one = 1.0f, zero = 0.0f;
    V3 d;
    for (int k = 0; k < 3; ++k) at(d, k) = ee::dot(b.ax[k], dir) * (one / b.half[k]);
    if (ee::dot(d, d) == zero) return;
    F longest = zero;
    int which = -1, exit = -1;
    for (int i = 0; i < 8; ++i) {
        const Local& p = now.corners[i];
        if (p.out != 0) continue;
        F t = 3.4028235e+38f;
        int f = -1;
        for (int k = 0; k < 3; ++k) {
            const F dk = at(d, k);
            if (dk == zero) continue;
            const F way = dk > zero ? one - p.v[k] : p.v[k] + one, speed = ee::fabs(dk);
            if (way < t * speed) t = way / speed, f = dk > zero ? k : k + 3;
        }
        if (t > longest) longest = t, which = i, exit = f;
    }
    if (which < 0 || exit < 0) return;
    const V3 way = ee::scale(d, longest);   // back in the world: its length is the depth
    const F depth = ee::length(ee::add(ee::add(ee::scale(b.ax[0], way.x * b.half[0]), ee::scale(b.ax[1], way.y * b.half[1])), ee::scale(b.ax[2], way.z * b.half[2])));
    if (!(depth > F(out.depth))) return;
    out.point = corner(a, which);
    out.normal = ee::scale(face(b, exit), sign);
    out.push = ee::scale(dir, sign);
    out.depth = depth.v;
}

constexpr int kEdge[12][2] = {{0, 1}, {0, 2}, {0, 4}, {1, 3}, {1, 5}, {2, 3}, {2, 6}, {3, 7}, {4, 5}, {4, 6}, {5, 7}, {6, 7}};

// FUN_0015ED50: does edge e of a box pass through a face of the other one?
bool edge_crosses(const Relation& a_in_b, int e) {
    const Local &p = a_in_b.corners[kEdge[e][0]], &q = a_in_b.corners[kEdge[e][1]];
    if ((p.out & q.out) != 0) return false;
    const unsigned faces = p.out ^ q.out;
    for (int k = 0; k < 3; ++k) {
        for (int s = 0; s < 2; ++s) {
            if ((faces >> (2 * k + s) & 1u) == 0) continue;
            const F t = (p.v[k] - F(s == 0 ? 1.0f : -1.0f)) / (p.v[k] - q.v[k]);
            bool inside = true;
            for (int m = 0; m < 3; ++m)
                if (m != k && !(ee::fabs(t * (q.v[m] - p.v[m]) + p.v[m]) <= F(1.0f))) inside = false;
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
void crossing_edges(const Relation& a_in_b, const Relation& b_in_a, const Obb& a, const Obb& b, const V3& dir, BoxContact& out) {
    float least = 100000.0f;
    BoxContact c;
    for (int i = 0; i < 12; ++i) {
        if (!edge_crosses(a_in_b, i)) continue;
        const V3 a0 = corner(a, kEdge[i][0]), a1 = corner(a, kEdge[i][1]), ea = ee::sub(a1, a0);
        for (int j = 0; j < 12; ++j) {
            if (!edge_crosses(b_in_a, j)) continue;
            const V3 b0 = corner(b, kEdge[j][0]), b1 = corner(b, kEdge[j][1]), eb = ee::sub(b1, b0);
            V3 n = ee::cross(ea, eb);
            if (ee::dot(n, n) == F(0.0f)) continue;
            n = ee::normalize(n);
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

bool BoxPair::apart() const { return ((b_in_a_[0].faces & b_in_a_[1].faces) | (a_in_b_[0].faces & a_in_b_[1].faces)) != 0; }

bool BoxPair::start(const Obb& a_prev, const Obb& a, const Obb& b_prev, const Obb& b) {
    relate(a_prev, b_prev, b_in_a_[0]);
    relate(a, b, b_in_a_[1]);
    relate(b_prev, a_prev, a_in_b_[0]);
    relate(b, a, a_in_b_[1]);
    return !apart();
}

bool BoxPair::moved(const Obb& a, const Obb& b) {
    move_relation(a, b, b_in_a_[1]);
    move_relation(b, a, a_in_b_[1]);
    return !apart();
}

bool BoxPair::swept(const Obb& a, const Obb& b, BoxContact& out) const {
    F time = 2.0f;
    sweep_corners(a_in_b_[0], a_in_b_[1], a, b, 1.0f, time, out);
    sweep_corners(b_in_a_[0], b_in_a_[1], b, a, -1.0f, time, out);
    return time < F(1.01f);
}

bool BoxPair::deep(const Obb& a, const Obb& b, const V3& dir, BoxContact& out) const {
    out.depth = 0.0f;
    deepest_corner(a_in_b_[1], a, b, dir, 1.0f, out);
    deepest_corner(b_in_a_[1], b, a, ee::neg(dir), -1.0f, out);
    if (out.depth <= 0.0f) crossing_edges(a_in_b_[1], b_in_a_[1], a, b, dir, out);
    return out.depth > 0.0f;
}

}  // namespace game
