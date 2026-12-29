#include "game/course_collision.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "formats/toc.h"
#include "game/ps2_ee.h"
#include "platform/log.h"

namespace game {
namespace {

constexpr float kSurfaceOffset = 0.05f;
constexpr float kEdgeTol = 0.001f;

uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
float lef(const uint8_t* p) {
    const uint32_t u = le32(p);
    float f = 0.0f;
    std::memcpy(&f, &u, 4);
    return f;
}

using ee::F;
using ee::V3;

// Normal of three road vertices (FUN_001906D0).
V3 cross_normal(const V3& a, const V3& b, const V3& c) {
    return ee::normalize({(c.y - b.y) * (b.z - a.z) - (c.z - b.z) * (b.y - a.y), (c.z - b.z) * (b.x - a.x) - (c.x - b.x) * (b.z - a.z),
                          (c.x - b.x) * (b.y - a.y) - (c.y - b.y) * (b.x - a.x)});
}

bool point_in_poly_xz(const V3 v[], int n, F x, F z) {   // FUN_00190800
    for (int k = 0; k < n; ++k) {
        const V3 &a = v[k], &b = v[(k + 1) % n];
        if ((a.z - z) * (b.x - x) - (a.x - x) * (b.z - z) > F(kEdgeTol)) return false;
    }
    return true;
}

// Height (without the surface offset) and normal of a road polygon at (x, z): FUN_0018FA40, FUN_00190430. The arithmetic is the EE's
// (ps2_ee.h), like in the car physics that use the result.
F polygon_height(const V3 v[], bool two_planes, F x, F z, V3& n) {
    if (!two_planes) {
        n = cross_normal(v[0], v[1], v[2]);
        return v[0].y + ((n.z / n.y) * (v[0].z - z) + (n.x / n.y) * (v[0].x - x));
    }
    // Quads with flag bit 0: mean of the two triangles that contain the point, one for each diagonal.
    const auto side = [&](const V3& a, const V3& b) { return (a.z - z) * (b.x - x) - (a.x - x) * (b.z - z) > F(0.0f); };
    const auto plane = [&](const V3& o, const V3& m) { return o.y + ((o.z - z) * m.z + (o.x - x) * m.x) / m.y; };
    const V3 n1 = side(v[0], v[2]) ? cross_normal(v[0], v[1], v[2]) : cross_normal(v[0], v[2], v[3]);
    const F h1 = plane(v[0], n1);
    const bool second = side(v[1], v[3]);
    const V3 n2 = second ? cross_normal(v[1], v[2], v[3]) : cross_normal(v[0], v[1], v[3]);
    const F h2 = plane(second ? v[1] : v[0], n2);
    n = ee::normalize(ee::scale(ee::add(n1, n2), 0.5f));
    return (h1 + h2) / F(2.0f);
}

}  // namespace

uint8_t CourseCollision::type_to_kind(uint16_t type, uint32_t ca_open) {
    // FUN_00191DA0 (race_driving_stage2.md section 5.2): four groups of 7 types, one type for each CA area.
    if (type <= 7) return static_cast<uint8_t>(type);
    if (type == 15) return 8;
    if (type > 36) return 0;
    static constexpr struct { uint16_t first; uint8_t kind; } kGroups[4] = {{30, 4}, {23, 6}, {16, 5}, {8, 0}};
    for (const auto& g : kGroups)
        if (type >= g.first) return (ca_open >> (type - g.first + 1) & 1u) != 0 ? 8 : g.kind;
    return 0;
}

bool CourseCollision::load(const IFileSource& game, uint32_t road_toc, uint32_t ca_open, std::string& err) {
    loaded_ = false;
    ca_open_ = ca_open;
    road_verts_.clear();
    road_colours_.clear();
    road_tris_.clear();
    wall_edges_.clear();
    wall_strips_.clear();
    sections_.clear();

    BuildToc toc;
    if (!toc.load(game, err)) return false;

    // Package = {u32 sections, u32 offset of the offset table, ...}. The sections are joined into one mesh.
    std::vector<uint8_t> d;
    if (!toc.read_entry(game, road_toc, d, err)) return false;
    const uint32_t n = d.size() >= 8 ? le32(d.data()) : 0, tab = n ? le32(d.data() + 4) : 0;
    if (n == 0 || n > 64 || tab + 4ull * n > d.size()) {
        err = "course_collision: unexpected road mesh";
        return false;
    }
    for (uint32_t k = 0; k < n; ++k)
        if (!add_section(d, le32(d.data() + tab + 4 * k), err)) return false;

    build_grids();
    loaded_ = true;
    log_info("course_collision: loaded %zu road verts, %zu tris, %zu wall edges", road_verts_.size(), road_tris_.size(),
             wall_edges_.size());
    return true;
}

bool CourseCollision::add_section(const std::vector<uint8_t>& d, size_t S, std::string& err) {
    if (S + 0x58 > d.size()) {
        err = "course_collision: road mesh too small";
        return false;
    }
    const uint32_t voff = le32(d.data() + S + 0x40);
    const uint32_t coff = le32(d.data() + S + 0x44);
    const uint32_t o48 = le32(d.data() + S + 0x48);
    const uint32_t trioff = le32(d.data() + S + 0x4C);
    const uint32_t o50 = le32(d.data() + S + 0x50);
    if (S + coff > d.size() || S + o50 > d.size() || coff <= voff || o50 <= trioff) {
        err = "course_collision: invalid section offsets";
        return false;
    }

    const size_t nv = (coff - voff) / 12;
    const size_t v_base = road_verts_.size(), t_base = road_tris_.size(), e_base = wall_edges_.size(), s_base = wall_strips_.size();
    road_verts_.resize(v_base + nv);
    for (size_t i = 0; i < nv; ++i) {
        const uint8_t* p = d.data() + S + voff + i * 12;
        road_verts_[v_base + i] = {lef(p), lef(p + 4), lef(p + 8)};
    }

    road_colours_.resize(v_base + nv, 0x7FFF);
    for (size_t i = 0; i < nv && S + coff + i * 2 + 2 <= d.size(); ++i) road_colours_[v_base + i] = le16(d.data() + S + coff + i * 2);

    const size_t nt = (o50 - trioff) / 12;
    road_tris_.resize(t_base + nt);
    for (size_t i = 0; i < nt; ++i) {
        const uint8_t* p = d.data() + S + trioff + i * 12;
        Tri& t = road_tris_[t_base + i];
        for (int c = 0; c < 4; ++c) {
            const uint16_t v = le16(p + 2 * c);
            t.v[c] = c == 3 && v == 0xFFFF ? kNoVertex : static_cast<uint32_t>(v_base + v);
        }
        t.type = le16(p + 8);
        t.flags = le16(p + 10);
        t.kind = type_to_kind(t.type, ca_open_);
    }

    // Wall edges: section +0x50 .. +0x54, 8 bytes each (u16 v0, u16 v1, u16 type, u16 flags), vertices from the road
    // vertex table (FUN_00195120). Keep raw indices so section +0x48 strip ranges index directly; per-query
    // deduplication is performed in query_walls() via the 64-entry visited table (FUN_00195120).
    const uint32_t o54 = le32(d.data() + S + 0x54);
    if (o54 > o50 && S + o54 <= d.size()) {
        const size_t ne = (o54 - o50) / 8;
        wall_edges_.resize(e_base + ne);
        for (size_t i = 0; i < ne; ++i) {
            const uint8_t* p = d.data() + S + o50 + i * 8;
            const uint32_t v0 = static_cast<uint32_t>(v_base + le16(p)), v1 = static_cast<uint32_t>(v_base + le16(p + 2));
            const uint16_t type = le16(p + 4);
            WallEdge& e = wall_edges_[e_base + i];
            e.v0 = v0;
            e.v1 = v1;
            e.type = type;
            if ((type == 0 || is_cone(type)) && v0 < road_verts_.size() && v1 < road_verts_.size()) {
                const Vec3& a = road_verts_[v0];
                const Vec3& b = road_verts_[v1];
                e.a[0] = a.x; e.a[1] = a.y; e.a[2] = a.z;
                e.b[0] = b.x; e.b[1] = b.y; e.b[2] = b.z;
            } else {
                e.type = 0xFFFF;
            }
        }
    }

    // Road strips: section +0x48 .. +0x4C, 28 bytes each (FUN_00195120: +0x00 u16 polygon count, +0x02 first polygon, +0x04 wall count,
    // +0x06 first wall). The section starts with the number of strips and, at +0x04, six joints {strip, other section, its strip}.
    Section sec;
    sec.first_strip = static_cast<int32_t>(s_base);
    for (int i = 0; i < 6; ++i) {
        const uint8_t* p = d.data() + S + 4 + 6 * i;
        sec.links[i] = {static_cast<int16_t>(le16(p)), static_cast<int16_t>(le16(p + 2)), static_cast<int16_t>(le16(p + 4))};
    }
    if (trioff > o48 && S + trioff <= d.size()) {
        const size_t ns = (trioff - o48) / 28;
        sec.strips = static_cast<int32_t>(std::min<size_t>(ns, le16(d.data() + S)));
        wall_strips_.resize(s_base + ns);
        for (size_t s = 0; s < ns; ++s) {
            const uint8_t* p = d.data() + S + o48 + s * 28;
            const size_t tris = le16(p), first = t_base + le16(p + 2);
            wall_strips_[s_base + s] = {static_cast<uint32_t>(e_base + le16(p + 6)), le16(p + 4), static_cast<uint32_t>(first), static_cast<uint32_t>(tris),
                                          static_cast<uint32_t>(sections_.size())};
            WallStrip& st = wall_strips_[s_base + s];   // +0x0C four corners (0xFFFF = none) in the {x, z} table at section +0x02, +0x14 height
            st.corners = le16(p + 18) == 0xFFFF ? 3 : 4;
            st.y = lef(p + 20);
            for (int c = 0; c < st.corners; ++c) {
                const size_t at = S + le16(d.data() + S + 2) + 8ull * le16(p + 12 + 2 * c);
                if (at + 8 > d.size()) continue;
                st.quad[c][0] = lef(d.data() + at);
                st.quad[c][1] = lef(d.data() + at + 4);
            }
        }
    }
    sections_.push_back(sec);

    return true;
}

void CourseCollision::build_grids() {
    float min_x = 1e9f, max_x = -1e9f, min_z = 1e9f, max_z = -1e9f;
    for (const auto& v : road_verts_) {
        min_x = std::min(min_x, v.x);
        max_x = std::max(max_x, v.x);
        min_z = std::min(min_z, v.z);
        max_z = std::max(max_z, v.z);
    }
    if (min_x > max_x) {
        min_x = -1000.0f; max_x = 1000.0f; min_z = -1000.0f; max_z = 1000.0f;
    }
    grid_min_x_ = min_x - 5.0f;
    grid_min_z_ = min_z - 5.0f;
    const float span_x = std::max(1.0f, (max_x + 5.0f) - grid_min_x_);
    const float span_z = std::max(1.0f, (max_z + 5.0f) - grid_min_z_);
    grid_inv_dx_ = static_cast<float>(kGridN) / span_x;
    grid_inv_dz_ = static_cast<float>(kGridN) / span_z;

    road_grid_.assign(kGridN * kGridN, {});
    for (uint32_t ti = 0; ti < road_tris_.size(); ++ti) {
        const Tri& t = road_tris_[ti];
        const int nv = (t.v[3] == kNoVertex) ? 3 : 4;
        float tmin_x = 1e9f, tmax_x = -1e9f, tmin_z = 1e9f, tmax_z = -1e9f;
        for (int k = 0; k < nv; ++k) {
            if (t.v[k] >= road_verts_.size()) continue;
            const Vec3& v = road_verts_[t.v[k]];
            tmin_x = std::min(tmin_x, v.x);
            tmax_x = std::max(tmax_x, v.x);
            tmin_z = std::min(tmin_z, v.z);
            tmax_z = std::max(tmax_z, v.z);
        }
        const int ix0 = std::clamp(static_cast<int>(std::floor((tmin_x - 0.1f - grid_min_x_) * grid_inv_dx_)), 0, kGridN - 1);
        const int ix1 = std::clamp(static_cast<int>(std::floor((tmax_x + 0.1f - grid_min_x_) * grid_inv_dx_)), 0, kGridN - 1);
        const int iz0 = std::clamp(static_cast<int>(std::floor((tmin_z - 0.1f - grid_min_z_) * grid_inv_dz_)), 0, kGridN - 1);
        const int iz1 = std::clamp(static_cast<int>(std::floor((tmax_z + 0.1f - grid_min_z_) * grid_inv_dz_)), 0, kGridN - 1);
        for (int iz = iz0; iz <= iz1; ++iz)
            for (int ix = ix0; ix <= ix1; ++ix) road_grid_[iz * kGridN + ix].push_back(ti);
    }
}

bool CourseCollision::query_ground(float x, float y, float z, GroundHit& out) const {
    out = GroundHit{};
    if (!loaded_ || road_grid_.empty()) return false;
    const int ix = std::clamp(static_cast<int>(std::floor((x - grid_min_x_) * grid_inv_dx_)), 0, kGridN - 1);
    const int iz = std::clamp(static_cast<int>(std::floor((z - grid_min_z_) * grid_inv_dz_)), 0, kGridN - 1);
    const auto& cell = road_grid_[iz * kGridN + ix];

    // Without a known strip: the first polygon of the highest road level at or below y + 0.5.
    std::array<Hit, 8> hits;
    size_t count = 0;
    float top = -1e9f;
    for (uint32_t ti : cell) {
        Hit c;
        if (!test_tri(road_tris_[ti], x, z, c)) continue;
        if (!(std::fabs(c.n.y.v) >= 1e-4f) || c.h.v + kSurfaceOffset > y + 0.5f || count == hits.size()) continue;
        top = std::max(top, c.h.v);
        hits[count++] = c;
    }
    const auto first = [&](bool skip_kerb) -> const Hit* {
        for (size_t i = 0; i < count; ++i)
            if (hits[i].h.v > top - 1.0f && !(skip_kerb && hits[i].t->kind == 4)) return &hits[i];
        return nullptr;
    };
    const Hit* hit = first(false);
    if (!hit) return false;
    fill_hit(*hit, hit->t->kind == 4 ? first(true) : hit, x, z, out);
    return true;
}

bool CourseCollision::test_tri(const Tri& t, float x, float z, Hit& hit) const {
    const int nv = (t.v[3] == kNoVertex) ? 3 : 4;
    V3 v[4];
    for (int k = 0; k < nv; ++k) {
        if (t.v[k] >= road_verts_.size()) return false;
        v[k] = {road_verts_[t.v[k]].x, road_verts_[t.v[k]].y, road_verts_[t.v[k]].z};
    }
    if (!point_in_poly_xz(v, nv, x, z)) return false;
    hit.t = &t;
    hit.h = polygon_height(v, nv == 4 && (t.flags & 1), x, z, hit.n);
    return true;
}

bool CourseCollision::in_strip(int32_t strip, float x, float y, float z) const {   // FUN_001919E0
    const WallStrip& s = wall_strips_[strip];
    if (y > s.y + 1000.0f || y < s.y - 1000.0f) return false;
    V3 v[4];
    F cx = 0.0f, cz = 0.0f;
    for (int c = 0; c < s.corners; ++c) {
        v[c] = {s.quad[c][0], 0.0f, s.quad[c][1]};
        cx = cx + v[c].x;
        cz = cz + v[c].z;
    }
    const F dx = cx / F(static_cast<float>(s.corners)) - x, dz = cz / F(static_cast<float>(s.corners)) - z;
    return dx * dx + dz * dz <= F(62500.0f) && point_in_poly_xz(v, s.corners, x, z);
}

int32_t CourseCollision::find_strip(float x, float y, float z, int32_t strip) const {
    if (!loaded_) return -1;
    if (strip >= 0 && static_cast<size_t>(strip) < wall_strips_.size()) {
        const Section& sec = sections_[wall_strips_[strip].section];
        const int32_t local = strip - sec.first_strip, n = sec.strips;
        for (const int d : {0, 1, -1, 2, -2, 3, -3}) {
            int32_t s = local + d;
            if (n > 3 && (d > 1 || d < -1)) s = (s + n) % n;   // a course can be a ring
            if (s >= 0 && s < n && in_strip(sec.first_strip + s, x, y, z)) return sec.first_strip + s;
        }
        for (const Section::Link& l : sec.links) {
            if (l.strip == -1 || l.to_section < 0 || static_cast<size_t>(l.to_section) >= sections_.size()) continue;
            const Section& to = sections_[l.to_section];
            if (l.to_strip >= 0 && l.to_strip < to.strips && in_strip(to.first_strip + l.to_strip, x, y, z)) return to.first_strip + l.to_strip;
        }
    }
    for (const Section& sec : sections_)
        for (int32_t s = sec.first_strip; s < sec.first_strip + sec.strips; ++s)
            if (in_strip(s, x, y, z)) return s;
    return strip;
}

bool CourseCollision::strip_hit(int32_t strip, float x, float z, bool skip_kerb, Hit& hit) const {   // FUN_00190800
    const WallStrip& s = wall_strips_[strip];
    for (uint32_t t = s.tri_start; t < s.tri_start + s.tri_count && t < road_tris_.size(); ++t)
        if (!(skip_kerb && road_tris_[t].kind == 4) && test_tri(road_tris_[t], x, z, hit)) return true;
    return false;
}

bool CourseCollision::query_ground(float x, float y, float z, int32_t strip, GroundHit& out) const {
    static constexpr int kNear[4] = {1, -1, 2, -2};
    Hit hit, below;
    int32_t found = -1;
    if (loaded_ && strip >= 0 && static_cast<size_t>(strip) < wall_strips_.size()) {   // FUN_0018FDD0
        const Section& sec = sections_[wall_strips_[strip].section];
        const int32_t local = strip - sec.first_strip;
        const auto test = [&](const Section& to, int32_t s) {
            if (found < 0 && s >= 0 && s < to.strips && strip_hit(to.first_strip + s, x, z, false, hit)) found = to.first_strip + s;
        };
        test(sec, local);
        for (const int d : kNear)
            if (sec.strips > 0) test(sec, (sec.strips + local + d) % sec.strips);
        for (const bool wide : {false, true})
            for (const Section::Link& l : sec.links) {
                if (l.strip == -1 || l.strip != local || l.to_section < 0 || static_cast<size_t>(l.to_section) >= sections_.size()) continue;
                for (const int d : kNear) test(sections_[l.to_section], l.to_strip + (wide ? d : 0));
            }
    }
    if (found < 0 || std::fabs((F(y) - hit.h).v) >= 100.0f) {
        return query_ground(x, y, z, out);
    }
    out = GroundHit{};
    const Hit* road = &hit;
    if (hit.t->kind == 4) {   // the road below a kerb: in the same strip or one near it
        const Section& sec = sections_[wall_strips_[found].section];
        const int32_t local = found - sec.first_strip;
        bool ok = strip_hit(found, x, z, true, below);
        for (const int d : kNear)
            if (!ok && local + d >= 0 && local + d < sec.strips) ok = strip_hit(found + d, x, z, true, below);
        road = ok ? &below : nullptr;
    }
    fill_hit(hit, road, x, z, out);
    return true;
}

void CourseCollision::fill_hit(const Hit& hit, const Hit* road, float x, float z, GroundHit& out) const {
    out.kind = hit.t->kind;
    // On a kerb (kind 4) the car rides on the road polygon below it, or 0.02 m lower than the kerb when there is none
    // (FUN_0018FA40), and FUN_0032AD60 adds 0.005 m.
    F sy = (road ? *road : hit).h + F(kSurfaceOffset);
    if (!road) sy = sy + F(-0.0199999996f);
    out.draw_y = sy.v;
    if (out.kind == 4) sy = sy + F(0.00499999989f);
    out.surface_y = sy.v;
    ee::store3(out.normal, ee::normalize((road ? *road : hit).n));
    road_shade(*(road ? *road : hit).t, x, z, out.shade);
    out.hit = true;
}

// Colour of the triangle (of a quad: the half on the point's side of the diagonal v0-v2) interpolated at (x, z).
void CourseCollision::road_shade(const Tri& t, float x, float z, float out[3]) const {
    int k[3] = {0, 1, 2};
    if (t.v[3] != kNoVertex) {
        const Vec3 &a = road_verts_[t.v[0]], &c = road_verts_[t.v[2]];
        if ((z - c.z) * (a.x - c.x) - (x - c.x) * (a.z - c.z) < 0.0f) k[0] = 2, k[1] = 3, k[2] = 0;
    }
    const Vec3 &a = road_verts_[t.v[k[0]]], &b = road_verts_[t.v[k[1]]], &c = road_verts_[t.v[k[2]]];
    const float det = (a.x - c.x) * (b.z - c.z) - (b.x - c.x) * (a.z - c.z);
    if (det == 0.0f) return;
    const float wa = ((x - c.x) * (b.z - c.z) - (b.x - c.x) * (z - c.z)) / det;
    const float wb = ((a.x - c.x) * (z - c.z) - (x - c.x) * (a.z - c.z)) / det;
    for (int i = 0; i < 3; ++i) {
        const auto lane = [&](int j) { return static_cast<float>((road_colours_[t.v[k[j]]] >> (10 - 5 * i)) & 31); };
        out[i] = (wa * lane(0) + wb * lane(1) + (1.0f - wa - wb) * lane(2)) / 31.0f;
    }
}

namespace {

// FUN_00196200: clip of a convex polygon against the half space n . p >= off. The output starts at the first vertex inside.
void clip_poly(std::vector<V3>& poly, const V3& n, F off) {
    const int cnt = static_cast<int>(poly.size());
    const F eps = F(1.1920929e-07f) * ee::fabs(off);
    std::array<F, 16> dist;
    int start = -1, outside = 0;
    for (int i = 0; i < cnt; ++i) {
        dist[i] = (F(0.0f) + (ee::dot(n, poly[i]) - off)) + eps;
        if (dist[i] < F(0.0f)) ++outside;
        else if (start < 0) start = i;
    }
    if (outside == 0) return;
    if (start < 0) {
        poly.clear();
        return;
    }
    std::vector<V3> out;
    const auto cross_point = [&](int prev, int base) {
        const F t = dist[base] / (dist[base] - dist[prev]);
        out.push_back(ee::add(poly[base], ee::scale(ee::sub(poly[prev], poly[base]), t)));
    };
    const auto inside = [&](int i) { return !(dist[i] < F(0.0f)); };
    int i = start;
    if (start > 0) {
        cross_point(start - 1, start);
        for (; i < cnt && inside(i); ++i) out.push_back(poly[i]);
        cross_point(i - 1, i % cnt);
    } else {
        for (; i < cnt && inside(i); ++i) out.push_back(poly[i]);
        cross_point(i - 1, i);
        while (i < cnt && !inside(i)) ++i;
        if (i < cnt) {
            cross_point(i - 1, i);
            for (; i < cnt; ++i) out.push_back(poly[i]);
        } else {
            cross_point(cnt - 1, 0);
        }
    }
    poly.swap(out);
}

// FUN_00195E80: do the moving intervals of one axis stay apart during the frame? Narrows the contact time [first, last].
bool intervals_apart(F& first, F& last, F speed, F qmin, F qmax, F bmin, F bmax) {
    const F zero = 0.0f, one = 1.0f;
    const bool below = bmax < qmin, above = qmax < bmin;
    if (below || above) {
        if (below ? speed <= zero : speed >= zero) return true;
        const F inv = one / speed;
        const F t0 = inv * (below ? qmin - bmax : qmax - bmin), t1 = inv * (below ? qmax - bmin : qmin - bmax);
        if (t0 > first) {
            first = t0;
            if (!(t0 <= one)) return true;
        }
        if (t1 < last) last = t1;
    } else if (speed > zero) {
        const F t = (qmax - bmin) / speed;
        if (t < last) last = t;
    } else if (speed < zero) {
        const F t = (qmin - bmax) / speed;
        if (t < last) last = t;
    }
    return !(first <= last);
}

// FUN_00195BB0: swept separating-axis test between the box moving by disp and a fixed quad; `t_hit` = first contact time (0..1).
bool swept_box_hits_quad(const Obb& b, const V3& disp, const V3 q[4], F& t_hit) {
    F first = 0.0f, last = 3.4028235e38f;
    V3 edges[4];
    for (int i = 0; i < 4; ++i) edges[i] = ee::sub(q[i], q[(i + 1) & 3]);
    const auto proj_box = [&](const V3& axis, F& mn, F& mx) {   // FUN_00196040
        const F c = ee::dot(axis, b.c);
        const F r = b.h[1] * ee::fabs(ee::dot(axis, b.ax[1])) + b.h[0] * ee::fabs(ee::dot(axis, b.ax[0])) +
                    b.h[2] * ee::fabs(ee::dot(axis, b.ax[2]));
        mn = c - r;
        mx = c + r;
    };
    const auto proj_quad = [&](const V3& axis, F& mn, F& mx) {   // FUN_00196130
        mn = mx = ee::dot(axis, q[0]);
        for (int j = 1; j < 4; ++j) {
            const F v = ee::dot(axis, q[j]);
            if (v < mn) mn = v;
            else if (v > mx) mx = v;
        }
    };
    F qmin, qmax, bmin, bmax;
    const V3 n = ee::cross_vu(edges[0], edges[1]);
    qmin = qmax = ee::dot(n, q[0]);
    proj_box(n, bmin, bmax);
    if (intervals_apart(first, last, ee::dot(n, disp), qmin, qmax, bmin, bmax)) return false;
    for (int k = 0; k < 3; ++k) {
        const V3& axis = b.ax[k];
        proj_quad(axis, qmin, qmax);
        const F c = ee::dot(axis, b.c);
        if (intervals_apart(first, last, ee::dot(axis, disp), qmin, qmax, c - b.h[k], c + b.h[k])) return false;
    }
    for (const V3& e : edges) {
        for (const V3& a : b.ax) {
            const V3 axis = ee::cross_vu(e, a);
            proj_quad(axis, qmin, qmax);
            proj_box(axis, bmin, bmax);
            if (intervals_apart(first, last, ee::dot(axis, disp), qmin, qmax, bmin, bmax)) return false;
        }
    }
    t_hit = first;
    return true;
}

F push_out_depth(F f, F cs) {
    return ee::fmax(F(0.00999999978f) + F(0.00400000019f) * (F(1.0f) - cs), F(0.949999988f) * (f * cs) + F(0.0500000119f) * f);
}

// FUN_001945C0: box against an upright cylinder with the diameter a-b, in the XZ plane at the end of the frame. The edge of the box
// nearest to the centre gives the contact.
bool box_hits_cone(const Obb& box, const V3& disp_avg, const V3& a, const V3& b, WallContact& out) {
    static constexpr uint8_t kEdges[12][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}, {0, 4}, {1, 5}, {3, 7}, {2, 6}, {4, 5}, {5, 7}, {7, 6}, {6, 4}};
    V3 corner[8];   // bits 0 / 1 / 2: low side of the axis 0 / 1 / 2
    for (int i = 0; i < 8; ++i) {
        corner[i] = box.c;
        for (int k = 0; k < 3; ++k) corner[i] = ee::add(corner[i], ee::scale(box.ax[k], (i >> k) & 1 ? -box.h[k] : box.h[k]));
    }
    const F zero = 0.0f, one = 1.0f;
    V3 centre = ee::scale(ee::add(a, b), 0.5f);
    const F radius = ee::length(ee::sub(a, b)) * F(0.5f);
    F best = radius;
    bool found = false, inside = false;
    V3 point;
    for (const auto& ed : kEdges) {
        const V3 &p = corner[ed[0]], &q = corner[ed[1]];
        const F dx = q.x - p.x, dz = q.z - p.z;
        const F len = ee::sqrt_fpu(dx * dx + dz * dz);
        if (len == zero) continue;   // an upright edge
        const F ux = dx / len, uz = dz / len;
        const auto along = [&](const V3& v) { return ux * (v.x - centre.x) + uz * (v.z - centre.z); };
        const F a0 = along(p), a1 = along(q);
        const F perp = ee::fabs(-uz * (p.x - centre.x) + ux * (p.z - centre.z));
        if (!(perp < best)) continue;
        const F perp2 = perp * perp, s = ee::sqrt_fpu(radius * radius - perp2);
        const F hi = ee::fmax(a0, a1), lo = ee::fmin(a0, a1);
        if (!((lo < s && s < hi) || (lo < -s && -s < hi))) continue;
        const bool mid = zero <= hi && lo <= zero;   // the nearest point is not an end of the edge
        F dist = perp, t;
        if (mid) {
            t = ((p.x - centre.x) * (p.x - centre.x) + (p.z - centre.z) * (p.z - centre.z)) - perp2;
            t = ee::sqrt_fpu(t < zero ? one : t);
        } else {
            const F end = zero <= hi ? lo : hi;
            dist = ee::sqrt_fpu(end * end + perp2);
            t = zero <= hi ? a0 - lo : hi - a0;
        }
        if (!(dist < best)) continue;
        best = dist;
        found = true;
        inside = mid;
        point = ee::add(ee::scale(ee::normalize(ee::sub(q, p)), t), p);
    }
    if (!found) return false;

    const V3 motion = ee::normalize(disp_avg);
    F depth = radius - best;
    if (inside) {   // the contact slides on by 1/60 m along the surface
        centre.y = point.y;
        const V3 n = ee::normalize(ee::sub(point, centre));
        const V3 along = ee::normalize(ee::sub(disp_avg, ee::scale(n, ee::dot(disp_avg, n))));
        point = ee::add(point, ee::scale(along, 0.0166666675f));
        depth = ee::sqrt_fpu(depth * depth + F(0.000277777814f));
    }
    centre.y = point.y;
    out.normal = ee::normalize(ee::sub(point, centre));
    out.point = {point.x, one, point.z};
    out.depth = push_out_depth(depth, ee::fabs(ee::dot(motion, out.normal)));
    out.cone = true;
    return true;
}

}  // namespace

void CourseCollision::query_walls(const Obb& box, const Obb& prev, const int32_t wheel_strips[4], std::vector<WallContact>& out) const {
    out.clear();
    if (!loaded_) return;

    // The sweep uses the motion of the centre, the push-out estimate its mean with the motion of the first corner.
    const V3 disp = ee::sub(box.c, prev.c);
    const V3 disp_avg = ee::scale(ee::add(ee::sub(box.corner0, prev.corner0), disp), 0.5f);
    const F disp_len = ee::length(disp_avg);
    std::array<uint64_t, 64> visited_keys{};
    uint32_t visited = 0;
    const auto test_edge = [&](uint32_t wi) {   // FUN_00195120, FUN_00194D00
        if (out.size() >= 50 || wi >= wall_edges_.size()) return;
        const WallEdge& e = wall_edges_[wi];
        if (e.type != 0 && !is_cone(e.type)) return;
        const uint64_t key = (static_cast<uint64_t>(e.v0) << 32) | e.v1;
        for (uint32_t vi = 0; vi < visited; ++vi)
            if (visited_keys[vi] == key) return;
        if (visited < visited_keys.size()) visited_keys[visited++] = key;

        V3 a = ee::load3(e.a), b = ee::load3(e.b);
        a.y = b.y = F(-1.0f) + ee::fmin(a.y, b.y);
        if (ee::fabs(a.y - box.c.y) > F(100.0f)) return;
        if (is_cone(e.type)) {
            WallContact c;
            if (!box_hits_cone(box, disp_avg, a, b, c)) return;
            c.id = visited;
            out.push_back(c);
            return;
        }
        const V3 q[4] = {a, {a.x, a.y + F(100.0f), a.z}, {b.x, b.y + F(100.0f), b.z}, b};
        F t_hit = 0.0f;
        if (!swept_box_hits_quad(box, disp, q, t_hit)) return;

        std::vector<V3> poly(q, q + 4);   // the part of the quad inside the box (FUN_00195AA0)
        for (const F sign : {F(-1.0f), F(1.0f)}) {
            for (int k = 0; k < 3; ++k) {
                const V3 n = ee::scale(box.ax[k], sign);
                clip_poly(poly, n, ee::dot(n, box.c) - box.h[k]);
                if (poly.empty()) return;
            }
        }
        WallContact c;
        for (const V3& v : poly) c.point = ee::add(c.point, v);
        c.point = ee::scale(c.point, F(1.0f) / F(static_cast<float>(poly.size())));
        c.normal = ee::normalize(ee::cross_vu(ee::sub(q[2], q[1]), ee::sub(q[1], q[0])));
        const F cs = ee::fabs(ee::dot(ee::normalize(disp_avg), c.normal));
        const F u = F(0.850000024f) - t_hit;
        const F f = u * (disp_len * u);
        c.depth = push_out_depth(f, cs);
        c.id = visited;
        out.push_back(c);
    };

    // FUN_00195630 / FUN_001956D0: the strip under each wheel, the next one, the one before and the strips joined to these three. The order
    // matters: the contacts change the car one after the other.
    std::vector<int32_t> strips;
    const auto add = [&](int32_t s) {
        const bool known = std::find(strips.begin(), strips.end(), s) != strips.end();
        if (!known) strips.push_back(s);
        return !known;
    };
    for (int w = 0; w < 4; ++w) {
        const int32_t s = wheel_strips[w];
        if (s < 0 || static_cast<size_t>(s) >= wall_strips_.size() || !add(s)) continue;
        const Section& sec = sections_[wall_strips_[s].section];
        const int32_t local = s - sec.first_strip;
        if (local + 1 < sec.strips) add(s + 1);
        if (local > 0) add(s - 1);
        for (const Section::Link& l : sec.links) {
            if (l.strip == -1 || std::abs(l.strip - local) > 1 || l.to_section < 0 || static_cast<size_t>(l.to_section) >= sections_.size()) continue;
            const Section& to = sections_[l.to_section];
            if (l.to_strip >= 0 && l.to_strip < to.strips) add(to.first_strip + l.to_strip);
        }
    }
    for (const int32_t s : strips)
        for (uint32_t k = 0; k < wall_strips_[s].wall_count; ++k) test_edge(wall_strips_[s].wall_start + k);
}

const WallContact* merge_wall_contacts(const std::vector<WallContact>& raw, std::vector<WallContact>& out) {
    out.clear();
    const WallContact* deepest = nullptr;
    F max_depth = 0.01f;
    for (const WallContact& c : raw) {
        if (c.depth > max_depth) {
            max_depth = c.depth;
            deepest = &c;
        }
        const auto same = std::find_if(out.begin(), out.end(), [&](const WallContact& e) { return e.id == c.id; });
        if (same == out.end()) out.push_back(c);
        else same->point = ee::scale(ee::add(same->point, c.point), 0.5f);
    }
    return deepest;
}

}  // namespace game
