#include "game/course_collision.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "formats/toc.h"
#include "platform/log.h"

namespace game {
namespace {

constexpr int kTocRoadMesh = 14189;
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

void cross_normal(const float a[3], const float b[3], const float c[3], float n[3]) {
    // Port of gq.py cross_n / FUN_001906D0
    const float x = (c[1] - b[1]) * (b[2] - a[2]) - (c[2] - b[2]) * (b[1] - a[1]);
    const float y = (c[2] - b[2]) * (b[0] - a[0]) - (c[0] - b[0]) * (b[2] - a[2]);
    const float z = (c[0] - b[0]) * (b[1] - a[1]) - (c[1] - b[1]) * (b[0] - a[0]);
    const float len = std::sqrt(x * x + y * y + z * z);
    if (len > 1e-8f) {
        n[0] = x / len;
        n[1] = y / len;
        n[2] = z / len;
    } else {
        n[0] = 0.0f;
        n[1] = 1.0f;
        n[2] = 0.0f;
    }
}

bool point_in_poly_xz(const float rx[], const float rz[], int n, float x, float z) {
    for (int k = 0; k < n; ++k) {
        const int kn = (k + 1) % n;
        const float ax = rx[k] - x, az = rz[k] - z;
        const float bx = rx[kn] - x, bz = rz[kn] - z;
        if (az * bx - ax * bz > kEdgeTol) return false;
    }
    return true;
}

}  // namespace

uint8_t CourseCollision::type_to_kind(uint16_t type) {
    // FUN_00191DA0 (race_driving_stage2.md section 5.2)
    if (type <= 7) return static_cast<uint8_t>(type);
    if (type <= 14) return 0;
    if (type == 15) return 8;
    if (type <= 22) return 5;
    if (type <= 29) return 6;
    if (type <= 36) return 4;
    return 0;
}

bool CourseCollision::load(const IFileSource& game, std::string& err) {
    loaded_ = false;
    road_verts_.clear();
    road_tris_.clear();
    wall_edges_.clear();
    wall_strips_.clear();

    BuildToc toc;
    if (!toc.load(game, err)) return false;

    std::vector<uint8_t> d;
    if (!toc.read_entry(game, kTocRoadMesh, d, err)) return false;
    if (d.size() < 0x60) {
        err = "course_collision: TOC 14189 too small";
        return false;
    }
    constexpr size_t S = 0xC;
    const uint32_t voff = le32(d.data() + S + 0x40);
    const uint32_t coff = le32(d.data() + S + 0x44);
    const uint32_t o48 = le32(d.data() + S + 0x48);
    const uint32_t trioff = le32(d.data() + S + 0x4C);
    const uint32_t o50 = le32(d.data() + S + 0x50);
    if (S + coff > d.size() || S + o50 > d.size() || coff <= voff || o50 <= trioff) {
        err = "course_collision: TOC 14189 invalid section offsets";
        return false;
    }

    const size_t nv = (coff - voff) / 12;
    road_verts_.resize(nv);
    for (size_t i = 0; i < nv; ++i) {
        const uint8_t* p = d.data() + S + voff + i * 12;
        road_verts_[i] = {lef(p), lef(p + 4), lef(p + 8)};
    }

    const size_t nt = (o50 - trioff) / 12;
    road_tris_.resize(nt);
    for (size_t i = 0; i < nt; ++i) {
        const uint8_t* p = d.data() + S + trioff + i * 12;
        Tri& t = road_tris_[i];
        t.v[0] = le16(p + 0);
        t.v[1] = le16(p + 2);
        t.v[2] = le16(p + 4);
        t.v[3] = le16(p + 6);
        t.type = le16(p + 8);
        t.flags = le16(p + 10);
        t.kind = type_to_kind(t.type);
    }

    // Wall edges: section +0x50 .. +0x54, 8 bytes each (u16 v0, u16 v1, u16 type, u16 flags), vertices from the road
    // vertex table (FUN_00195120). Keep raw indices so section +0x48 strip ranges index directly; per-query
    // deduplication is performed in query_walls() via the 64-entry visited table (FUN_00195120).
    const uint32_t o54 = le32(d.data() + S + 0x54);
    if (o54 > o50 && S + o54 <= d.size()) {
        const size_t ne = (o54 - o50) / 8;
        wall_edges_.resize(ne);
        for (size_t i = 0; i < ne; ++i) {
            const uint8_t* p = d.data() + S + o50 + i * 8;
            const uint16_t v0 = le16(p), v1 = le16(p + 2), type = le16(p + 4);
            WallEdge& e = wall_edges_[i];
            e.v0 = v0;
            e.v1 = v1;
            e.type = type;
            if (type == 0 && v0 < road_verts_.size() && v1 < road_verts_.size()) {
                const Vec3& a = road_verts_[v0];
                const Vec3& b = road_verts_[v1];
                e.a[0] = a.x; e.a[1] = a.y; e.a[2] = a.z;
                e.b[0] = b.x; e.b[1] = b.y; e.b[2] = b.z;
            } else {
                e.type = 0xFFFF;
            }
        }
    }

    // Road strips: section +0x48 .. +0x4C, 28 bytes each (FUN_00195120: +0x04 u16 wall count, +0x06 u16 wall start).
    if (trioff > o48 && S + trioff <= d.size()) {
        const size_t ns = (trioff - o48) / 28;
        wall_strips_.resize(ns);
        for (size_t s = 0; s < ns; ++s) {
            const uint8_t* p = d.data() + S + o48 + s * 28;
            const uint16_t wcnt = le16(p + 4);
            const uint16_t wstart = le16(p + 6);
            wall_strips_[s] = {wstart, wcnt};
            for (uint32_t k = 0; k < wcnt; ++k) {
                const size_t ei = static_cast<size_t>(wstart) + k;
                if (ei < wall_edges_.size() && wall_edges_[ei].strip < 0) {
                    wall_edges_[ei].strip = static_cast<int32_t>(s);
                }
            }
        }
    }

    build_grids();
    loaded_ = true;
    log_info("course_collision: loaded %zu road verts, %zu tris, %zu wall edges", road_verts_.size(), road_tris_.size(),
             wall_edges_.size());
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
        const int nv = (t.v[3] == 0xFFFF) ? 3 : 4;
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

    wall_grid_.assign(kGridN * kGridN, {});
    for (uint32_t wi = 0; wi < wall_edges_.size(); ++wi) {
        const WallEdge& e = wall_edges_[wi];
        if (e.type != 0) continue;
        const float wmin_x = std::min(e.a[0], e.b[0]) - 3.0f, wmax_x = std::max(e.a[0], e.b[0]) + 3.0f;
        const float wmin_z = std::min(e.a[2], e.b[2]) - 3.0f, wmax_z = std::max(e.a[2], e.b[2]) + 3.0f;
        const int ix0 = std::clamp(static_cast<int>(std::floor((wmin_x - grid_min_x_) * grid_inv_dx_)), 0, kGridN - 1);
        const int ix1 = std::clamp(static_cast<int>(std::floor((wmax_x - grid_min_x_) * grid_inv_dx_)), 0, kGridN - 1);
        const int iz0 = std::clamp(static_cast<int>(std::floor((wmin_z - grid_min_z_) * grid_inv_dz_)), 0, kGridN - 1);
        const int iz1 = std::clamp(static_cast<int>(std::floor((wmax_z - grid_min_z_) * grid_inv_dz_)), 0, kGridN - 1);
        for (int iz = iz0; iz <= iz1; ++iz)
            for (int ix = ix0; ix <= ix1; ++ix) wall_grid_[iz * kGridN + ix].push_back(wi);
    }
}

bool CourseCollision::query_ground(float x, float y, float z, GroundHit& out) const {
    out = GroundHit{};
    if (!loaded_ || road_grid_.empty()) return false;
    const int ix = std::clamp(static_cast<int>(std::floor((x - grid_min_x_) * grid_inv_dx_)), 0, kGridN - 1);
    const int iz = std::clamp(static_cast<int>(std::floor((z - grid_min_z_) * grid_inv_dz_)), 0, kGridN - 1);
    const auto& cell = road_grid_[iz * kGridN + ix];

    float best_y = -1e9f;
    for (uint32_t ti : cell) {
        const Tri& t = road_tris_[ti];
        const bool is_tri = (t.v[3] == 0xFFFF);
        const int nv = is_tri ? 3 : 4;
        float vx[4], vy[4], vz[4];
        bool valid = true;
        for (int k = 0; k < nv; ++k) {
            if (t.v[k] >= road_verts_.size()) {
                valid = false;
                break;
            }
            const Vec3& v = road_verts_[t.v[k]];
            vx[k] = v.x;
            vy[k] = v.y;
            vz[k] = v.z;
        }
        if (!valid || !point_in_poly_xz(vx, vz, nv, x, z)) continue;

        float h = 0.0f;
        float n[3] = {0.0f, 1.0f, 0.0f};
        // Quads without flags bit 0 use the single triangle plane (v0, v1, v2)
        // rather than the two-diagonal average.
        if (is_tri || (t.flags & 1) == 0) {
            const float a[3] = {vx[0], vy[0], vz[0]};
            const float b[3] = {vx[1], vy[1], vz[1]};
            const float c[3] = {vx[2], vy[2], vz[2]};
            cross_normal(a, b, c, n);
            if (std::fabs(n[1]) < 1e-4f) continue;
            h = vy[0] + (n[0] * (vx[0] - x) + n[2] * (vz[0] - z)) / n[1];
        } else {
            const float v0[3] = {vx[0], vy[0], vz[0]};
            const float v1[3] = {vx[1], vy[1], vz[1]};
            const float v2[3] = {vx[2], vy[2], vz[2]};
            const float v3[3] = {vx[3], vy[3], vz[3]};
            const float qx0 = vx[0] - x, qz0 = vz[0] - z;
            const float qx1 = vx[1] - x, qz1 = vz[1] - z;
            const float qx2 = vx[2] - x, qz2 = vz[2] - z;
            const float qx3 = vx[3] - x, qz3 = vz[3] - z;
            float n1[3], n2[3];
            if (0.0f < qz0 * qx2 - qx0 * qz2) cross_normal(v0, v1, v2, n1);
            else cross_normal(v0, v2, v3, n1);
            if (std::fabs(n1[1]) < 1e-4f) continue;
            const float h1 = vy[0] + (qx0 * n1[0] + qz0 * n1[2]) / n1[1];

            int bidx = 0;
            if (0.0f < qz1 * qx3 - qx1 * qz3) {
                cross_normal(v1, v2, v3, n2);
                bidx = 1;
            } else {
                cross_normal(v0, v1, v3, n2);
                bidx = 0;
            }
            if (std::fabs(n2[1]) < 1e-4f) continue;
            const float h2 = vy[bidx] + ((vx[bidx] - x) * n2[0] + (vz[bidx] - z) * n2[2]) / n2[1];
            h = 0.5f * (h1 + h2);
            n[0] = 0.5f * (n1[0] + n2[0]);
            n[1] = 0.5f * (n1[1] + n2[1]);
            n[2] = 0.5f * (n1[2] + n2[2]);
            const float nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (nl > 1e-6f) {
                n[0] /= nl;
                n[1] /= nl;
                n[2] /= nl;
            }
        }

        // Kind 4 without a matched curb mesh applies a -0.02 m offset.
        const float sy = h + kSurfaceOffset + ((t.kind == 4) ? -0.02f : 0.0f);
        if (sy <= y + 0.5f && sy > best_y) {
            best_y = sy;
            out.surface_y = sy;
            out.normal[0] = n[0];
            out.normal[1] = n[1];
            out.normal[2] = n[2];
            out.kind = t.kind;
            out.hit = true;
        }
    }
    return out.hit;
}

namespace {

float d3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
float d4(const float a[4], const float b[4]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; }

// FUN_00196200: Sutherland-Hodgman clip of a convex polygon against the half space
// (dot3(n, p) - off) + FLT_EPSILON * |off| >= 0 (0x34000000 = 1.1920929e-07f, 3-lane FUN_00142C60).
constexpr float kClipEpsRel = 1.1920929e-07f;

void clip_poly(std::vector<std::array<float, 3>>& poly, const float n[3], float off) {
    if (poly.empty()) return;
    const float eps = kClipEpsRel * std::fabs(off);
    const size_t cnt = poly.size();
    std::vector<float> dist(cnt);
    for (size_t i = 0; i < cnt; ++i) {
        dist[i] = (d3(n, poly[i].data()) - off) + eps;
    }
    std::vector<std::array<float, 3>> out;
    out.reserve(cnt + 1);
    for (size_t i = 0; i < cnt; ++i) {
        const size_t next = (i + 1) % cnt;
        const float dp = dist[i];
        const float dq = dist[next];
        const bool in_p = !(dp < 0.0f);
        const bool in_q = !(dq < 0.0f);
        if (in_p) out.push_back(poly[i]);
        if (in_p != in_q) {
            const float t = dp / (dp - dq);
            const auto& p = poly[i];
            const auto& q = poly[next];
            out.push_back({p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t, p[2] + (q[2] - p[2]) * t});
        }
    }
    poly.swap(out);
}

// FUN_00195E80: 1D moving-interval separation test (returns true when separated within [0, t_max]).
bool sat_interval_sep(float& t_first, float& t_last, float t_max, float speed, float min0, float max0, float min1,
                      float max1) {
    if (max1 < min0) {
        if (speed <= 0.0f) return true;
        const float inv_s = 1.0f / speed;
        const float t0 = (min0 - max1) * inv_s;
        if (t0 > t_first) {
            t_first = t0;
            if (t0 > t_max) return true;
        }
        const float t1 = (max0 - min1) * inv_s;
        if (t1 < t_last) t_last = t1;
        return t_first > t_last;
    }
    if (max0 < min1) {
        if (speed >= 0.0f) return true;
        const float inv_s = 1.0f / speed;
        const float t0 = (max0 - min1) * inv_s;
        if (t0 > t_first) {
            t_first = t0;
            if (t0 > t_max) return true;
        }
        const float t1 = (min0 - max1) * inv_s;
        if (t1 < t_last) t_last = t1;
        return t_first > t_last;
    }
    if (speed > 0.0f) {
        const float t1 = (max0 - min1) / speed;
        if (t1 < t_last) t_last = t1;
        return t_first > t_last;
    }
    if (speed < 0.0f) {
        const float t1 = (min0 - max1) / speed;
        if (t1 < t_last) t_last = t1;
        return t_first > t_last;
    }
    return false;
}

// FUN_00195BB0: swept SAT between box (c, ax, h) moving by disp and static quad q[0..3].
// Writes first-contact time t_hit in [0, 1] and returns true when they intersect.
bool swept_sat_box_quad(const Obb& b, const float disp[3], const float q[4][3], float& t_hit) {
    float t_first = 0.0f;
    float t_last = 3.4028235e38f;  // FLT_MAX (0x7F7FFFFF)
    float edges[4][3];
    for (int i = 0; i < 4; ++i) {
        const int ni = (i + 1) & 3;
        for (int j = 0; j < 3; ++j) edges[i][j] = q[i][j] - q[ni][j];
    }
    auto proj_box = [&](const float axis[3], float& mn, float& mx) {
        const float cc = d3(axis, b.c);
        const float r = b.h[0] * std::fabs(d3(axis, b.ax[0])) + b.h[1] * std::fabs(d3(axis, b.ax[1])) +
                        b.h[2] * std::fabs(d3(axis, b.ax[2]));
        mn = cc - r;
        mx = cc + r;
    };
    auto proj_quad = [&](const float axis[3], float& mn, float& mx) {
        mn = mx = d3(axis, q[0]);
        for (int j = 1; j < 4; ++j) {
            const float v = d3(axis, q[j]);
            if (v < mn) mn = v;
            else if (v > mx) mx = v;
        }
    };
    auto cross = [](const float u[3], const float v[3], float out[3]) {
        out[0] = u[1] * v[2] - u[2] * v[1];
        out[1] = u[2] * v[0] - u[0] * v[2];
        out[2] = u[0] * v[1] - u[1] * v[0];
    };

    // Axis 0: quad normal = cross(E[0], E[1]).
    {
        float ax[3];
        cross(edges[0], edges[1], ax);
        const float qp = d3(ax, q[0]);
        float bmin, bmax;
        proj_box(ax, bmin, bmax);
        if (sat_interval_sep(t_first, t_last, 1.0f, d3(ax, disp), qp, qp, bmin, bmax)) return false;
    }
    // Axes 1..3: box face normals.
    for (int k = 0; k < 3; ++k) {
        const float* ax = b.ax[k];
        float qmin, qmax;
        proj_quad(ax, qmin, qmax);
        const float cc = d3(ax, b.c);
        if (sat_interval_sep(t_first, t_last, 1.0f, d3(ax, disp), qmin, qmax, cc - b.h[k], cc + b.h[k])) return false;
    }
    // Axes 4..15: cross(E[e], box.ax[k]).
    for (int e = 0; e < 4; ++e) {
        for (int k = 0; k < 3; ++k) {
            float ax[3];
            cross(edges[e], b.ax[k], ax);
            float qmin, qmax, bmin, bmax;
            proj_quad(ax, qmin, qmax);
            proj_box(ax, bmin, bmax);
            if (sat_interval_sep(t_first, t_last, 1.0f, d3(ax, disp), qmin, qmax, bmin, bmax)) return false;
        }
    }
    t_hit = t_first;
    return true;
}

}  // namespace

void CourseCollision::query_walls(const Obb& box, const float disp_c[3], const float disp_avg[3],
                                  std::vector<WallContact>& out) const {
    out.clear();
    if (!loaded_ || wall_grid_.empty()) return;

    const float dl = std::sqrt(d3(disp_avg, disp_avg));
    // FUN_00195120: visited-edge table (+0x26C count, +0x270 array, max 64 entries) skips duplicate edges
    // within a single FUN_00195630 query; reset on every query_walls call.
    std::array<uint32_t, 64> visited_keys{};
    uint32_t visited = 0;
    auto test_edge = [&](uint32_t wi) {
        if (out.size() >= 50 || wi >= wall_edges_.size()) return;
        const WallEdge& e = wall_edges_[wi];
        if (e.type != 0) return;
        const uint32_t key = (static_cast<uint32_t>(e.v0) << 16) | e.v1;
        const uint32_t check_count = std::min<uint32_t>(visited, 64);
        for (uint32_t vi = 0; vi < check_count; ++vi) {
            if (visited_keys[vi] == key) return;
        }
        if (visited < 64) {
            visited_keys[visited] = key;
            ++visited;
        }

        const float lo = std::min(e.a[1], e.b[1]) - 1.0f;
        float q[4][3] = {{e.a[0], lo, e.a[2]}, {e.a[0], lo + 100.0f, e.a[2]}, {e.b[0], lo + 100.0f, e.b[2]}, {e.b[0], lo, e.b[2]}};
        const float dx = e.b[0] - e.a[0], dz = e.b[2] - e.a[2];
        const float len = std::hypot(dx, dz);
        if (len < 1e-4f) return;
        const float n[3] = {-dz / len, 0.0f, dx / len};
        // FUN_00194D00 / FUN_00195BB0: swept SAT over q0 -> q1 -> q2 -> q3 using centre displacement disp_c.
        float t_hit = 0.0f;
        if (!swept_sat_box_quad(box, disp_c, q, t_hit)) return;

        // FUN_00195AA0: clip quad against the 6 box planes in order sgn = -1 (k = 0, 1, 2), then sgn = +1 (k = 0, 1, 2).
        std::vector<std::array<float, 3>> poly = {{q[0][0], q[0][1], q[0][2]}, {q[1][0], q[1][1], q[1][2]},
                                                 {q[2][0], q[2][1], q[2][2]}, {q[3][0], q[3][1], q[3][2]}};
        for (int s = 0; s < 2 && !poly.empty(); ++s) {
            const float sgn = (s == 0) ? -1.0f : 1.0f;
            for (int k = 0; k < 3 && !poly.empty(); ++k) {
                const float plane_n[3] = {sgn * box.ax[k][0], sgn * box.ax[k][1], sgn * box.ax[k][2]};
                const float off = d3(plane_n, box.c) - box.h[k];
                clip_poly(poly, plane_n, off);
            }
        }
        if (poly.empty()) return;

        WallContact c;
        for (const auto& v : poly)
            for (int i = 0; i < 3; ++i) c.point[i] += v[i];
        for (int i = 0; i < 3; ++i) c.point[i] /= static_cast<float>(poly.size());
        // FUN_00194D00: replaces contact.point.y with 0.5 * (box.c.y + ((q0.y + q3.y) * 0.5 - (-1) - 1)).
        c.point[1] = 0.5f * (box.c[1] + (((q[0][1] + q[3][1]) * 0.5f) - (-1.0f) - 1.0f));
        c.normal[0] = n[0];
        c.normal[1] = n[1];
        c.normal[2] = n[2];
        // FUN_00194D00: incidence cosine and displacement length use disp_avg = 0.5 * (disp_c + disp_corner0).
        const float dn = dl > 1e-6f ? d3(disp_avg, n) / dl : 0.0f;
        const float cs = std::fabs(dn);
        c.cos_in = cs;
        const float u = 0.85f - t_hit;
        const float f = u * (dl * u);
        const float d = f * 0.050000012f + f * cs * 0.95f;
        c.depth = std::max((1.0f - cs) * 0.004f + 0.01f, d);
        c.id = visited;
        {
            float rr = 0.0f;
            for (int k = 0; k < 3; ++k) rr += box.h[k] * std::fabs(d3(box.ax[k], n));
            const float cs_plane = (box.c[0] - e.a[0]) * n[0] + (box.c[2] - e.a[2]) * n[2];
            c.pen = std::max(0.0f, rr - cs_plane);
        }
        out.push_back(c);
    };

    // FUN_00195630 / FUN_001956D0: collect unique {s, s+1, s-1} strips from the 4 box XZ corners.
    if (!wall_strips_.empty()) {
        std::array<int32_t, 16> strips{};
        int strip_count = 0;
        auto add_strip = [&](int32_t s) {
            if (s < 0 || static_cast<size_t>(s) >= wall_strips_.size()) return;
            for (int i = 0; i < strip_count; ++i) {
                if (strips[i] == s) return;
            }
            if (strip_count < static_cast<int>(strips.size())) strips[strip_count++] = s;
        };
        auto closest_strip_at = [&](float px, float pz) -> int32_t {
            const int ix = std::clamp(static_cast<int>(std::floor((px - grid_min_x_) * grid_inv_dx_)), 0, kGridN - 1);
            const int iz = std::clamp(static_cast<int>(std::floor((pz - grid_min_z_) * grid_inv_dz_)), 0, kGridN - 1);
            const auto& cell = wall_grid_[iz * kGridN + ix];
            int32_t best_s = -1;
            float best_d2 = 1e30f;
            for (uint32_t wi : cell) {
                const WallEdge& e = wall_edges_[wi];
                if (e.strip < 0) continue;
                const float abx = e.b[0] - e.a[0], abz = e.b[2] - e.a[2];
                const float apx = px - e.a[0], apz = pz - e.a[2];
                const float ab2 = abx * abx + abz * abz;
                const float t = (ab2 > 1e-8f) ? std::clamp((apx * abx + apz * abz) / ab2, 0.0f, 1.0f) : 0.0f;
                const float dx = apx - t * abx, dz = apz - t * abz;
                const float d2 = dx * dx + dz * dz;
                if (d2 < best_d2) {
                    best_d2 = d2;
                    best_s = e.strip;
                }
            }
            return best_s;
        };
        const float sx[4] = {1.0f, 1.0f, -1.0f, -1.0f};
        const float sz[4] = {1.0f, -1.0f, 1.0f, -1.0f};
        for (int ci = 0; ci < 4; ++ci) {
            const float px = box.c[0] + sx[ci] * box.h[0] * box.ax[0][0] + sz[ci] * box.h[2] * box.ax[2][0];
            const float pz = box.c[2] + sx[ci] * box.h[0] * box.ax[0][2] + sz[ci] * box.h[2] * box.ax[2][2];
            const int32_t cs = closest_strip_at(px, pz);
            if (cs >= 0) {
                add_strip(cs);
                add_strip(cs + 1);
                add_strip(cs - 1);
            }
        }
        for (int si = 0; si < strip_count; ++si) {
            const WallStrip& st = wall_strips_[strips[si]];
            for (uint32_t k = 0; k < st.wall_count && out.size() < 50; ++k) {
                test_edge(static_cast<uint32_t>(st.wall_start) + k);
            }
        }
    }
}

bool merge_wall_contacts(const std::vector<WallContact>& raw, std::vector<WallContact>& out, WallContact& deepest,
                         float& max_depth) {
    // FUN_001579E0 (called by FUN_001574B0 with max_depth initialized to 0.01f / 0x3C23D70A).
    out.clear();
    max_depth = 0.01f;
    bool has_deepest = false;
    for (const auto& c : raw) {
        if (max_depth < c.depth) {
            deepest = c;
            max_depth = c.depth;
            has_deepest = true;
        }
        bool merged = false;
        for (auto& e : out) {
            if (e.id == c.id) {
                for (int i = 0; i < 3; ++i) e.point[i] = (e.point[i] + c.point[i]) * 0.5f;
                merged = true;
                break;
            }
        }
        if (!merged) out.push_back(c);
    }
    return has_deepest;
}

}  // namespace game
