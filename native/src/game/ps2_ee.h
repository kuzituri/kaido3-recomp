#pragma once
// EE FPU / VU0 arithmetic, bit for bit as the PS2 runs it, for code whose result depends on the last bits (car physics: the
// limited-slip differential tests the sign of a value that is mathematically zero while a wheel is off the ground).
//  - FPU add / sub / mul are chopped toward zero; add / sub first drop the bits of the smaller operand below the guard bit.
//  - FPU div / sqrt round to nearest.
//  - VU0 add / mul / div / sqrt are chopped, without the guard-bit rule.
//  - Denormal results are zero.
// KAIDO_ORACLE_ROUNDING=1 uses host rounding (see ps2_fpu.h).
#include <cmath>
#include <cstdint>
#include <cstring>

#include "game/ps2_fpu.h"

namespace game::ee {

inline uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
inline float from_bits(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
inline float flush(float f) { return std::fabs(f) < 1.17549435e-38f ? 0.0f : f; }

// d chopped to float; err = exact value - d (only its sign matters).
inline float chop_to_float(double d, double err = 0.0) {
    const float f = static_cast<float>(d);
    if (oracle_rounding()) return f;
    const double ad = std::fabs(d), af = std::fabs(static_cast<double>(f));
    if (af > ad || (af == ad && d != 0.0 && err != 0.0 && (err < 0.0) == (d > 0.0))) return flush(from_bits(bits(f) - 1));
    return flush(f);
}

// Scalar with the FPU rules.
struct F {
    float v = 0.0f;
    F() = default;
    F(float f) : v(f) {}
    F(int i) : v(static_cast<float>(i)) {}
};

inline F fpu_sum(float a, float b) {
    if (!oracle_rounding()) {
        uint32_t ua = bits(a), ub = bits(b);
        const int d = static_cast<int>((ua >> 23) & 0xFF) - static_cast<int>((ub >> 23) & 0xFF);
        if (d >= 25) ub &= 0x80000000u;
        else if (d > 0) ub &= 0xFFFFFFFFu << (d - 1);
        else if (d <= -25) ua &= 0x80000000u;
        else if (d < 0) ua &= 0xFFFFFFFFu << (-d - 1);
        a = from_bits(ua);
        b = from_bits(ub);
    }
    return chop_to_float(static_cast<double>(a) + b);   // exact in double after the alignment
}
inline F operator+(F a, F b) { return fpu_sum(a.v, b.v); }
inline F operator-(F a, F b) { return fpu_sum(a.v, -b.v); }
inline F operator*(F a, F b) { return chop_to_float(static_cast<double>(a.v) * b.v); }
inline F operator/(F a, F b) { return flush(static_cast<float>(static_cast<double>(a.v) / b.v)); }
inline F operator-(F a) { return -a.v; }
inline F& operator+=(F& a, F b) { return a = a + b; }
inline F& operator-=(F& a, F b) { return a = a - b; }
inline F& operator*=(F& a, F b) { return a = a * b; }
inline bool operator<(F a, F b) { return a.v < b.v; }
inline bool operator>(F a, F b) { return a.v > b.v; }
inline bool operator<=(F a, F b) { return a.v <= b.v; }
inline bool operator>=(F a, F b) { return a.v >= b.v; }
inline bool operator==(F a, F b) { return a.v == b.v; }
inline bool operator!=(F a, F b) { return a.v != b.v; }
inline F fabs(F a) { return std::fabs(a.v); }
inline F fmin(F a, F b) { return a.v < b.v ? a : b; }
inline F fmax(F a, F b) { return a.v > b.v ? a : b; }
inline F sqrt_fpu(F a) { return static_cast<float>(std::sqrt(static_cast<double>(std::fabs(a.v)))); }

// VU0 lanes.
inline float vu_add(float a, float b) {
    const double s = static_cast<double>(a) + b;
    const double bb = s - a;
    return chop_to_float(s, (a - (s - bb)) + (b - bb));
}
inline float vu_mul(float a, float b) { return chop_to_float(static_cast<double>(a) * b); }
inline F vu_sqrt(F a) { return chop_to_float(std::sqrt(static_cast<double>(std::fabs(a.v)))); }   // FUN_00141030

struct V3 {
    F x, y, z;
};
inline V3 load3(const float* p) { return {p[0], p[1], p[2]}; }
inline V3 load3f(const double* p) { return {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])}; }
inline void store3(float* p, const V3& a) { p[0] = a.x.v; p[1] = a.y.v; p[2] = a.z.v; }
inline V3 neg(const V3& a) { return {-a.x, -a.y, -a.z}; }
inline V3 add(const V3& a, const V3& b) {   // FUN_00142D40
    return {vu_add(a.x.v, b.x.v), vu_add(a.y.v, b.y.v), vu_add(a.z.v, b.z.v)};
}
inline V3 sub(const V3& a, const V3& b) { return add(a, neg(b)); }   // FUN_00142D20
inline V3 scale(const V3& a, F s) {                                  // FUN_00142CE0
    return {vu_mul(a.x.v, s.v), vu_mul(a.y.v, s.v), vu_mul(a.z.v, s.v)};
}
inline F dot(const V3& a, const V3& b) {   // FUN_00142C60
    return vu_add(vu_add(vu_mul(a.x.v, b.x.v), vu_mul(a.y.v, b.y.v)), vu_mul(a.z.v, b.z.v));
}
inline F length(const V3& a) { return vu_sqrt(dot(a, a)); }   // FUN_00143140
inline V3 normalize(const V3& a) {                            // FUN_00142A10
    const F l = length(a);
    if (l.v == 0.0f) return a;
    return scale(a, chop_to_float(1.0 / l.v));
}
inline V3 cross(const V3& a, const V3& b) {   // FUN_00142E80 (FPU)
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline V3 cross_vu(const V3& a, const V3& b) {   // FUN_00142C40 (VU outer product)
    const auto m = [](F p, F q, F r, F t) { return F(vu_add(vu_mul(p.v, q.v), -vu_mul(r.v, t.v))); };
    return {m(a.y, b.z, b.y, a.z), m(a.z, b.x, b.z, a.x), m(a.x, b.y, b.x, a.y)};
}

// 3x3 matrix, rows as stored by the game (row 0 = forward, 1 = up, 2 = right).
struct M3 {
    V3 r[3];
};
inline M3 load9(const float* p) { return {{load3(p), load3(p + 3), load3(p + 6)}}; }
inline M3 transpose(const M3& m) {
    return {{{m.r[0].x, m.r[1].x, m.r[2].x}, {m.r[0].y, m.r[1].y, m.r[2].y}, {m.r[0].z, m.r[1].z, m.r[2].z}}};
}
inline V3 mul(const M3& m, const V3& v) {   // FUN_00141C10: body -> world (FPU, y lane first)
    return {v.y * m.r[1].x + v.x * m.r[0].x + v.z * m.r[2].x, v.y * m.r[1].y + v.x * m.r[0].y + v.z * m.r[2].y,
            v.y * m.r[1].z + v.x * m.r[0].z + v.z * m.r[2].z};
}
inline V3 mul_t(const M3& m, const V3& v) { return mul(transpose(m), v); }   // FUN_00141AE0: world -> body
inline V3 mul_point(const M3& m, const V3& org, const V3& v) {               // FUN_00141B80
    const V3 p = mul(m, v);
    return {org.x + p.x, org.y + p.y, org.z + p.z};
}

struct Quat {
    F x, y, z, w;
};
inline Quat quat_mul(const Quat& a, const Quat& b) {   // FUN_00142460
    return {a.x * b.w + a.w * b.x + a.y * b.z - a.z * b.y, a.y * b.w + a.w * b.y + a.z * b.x - a.x * b.z,
            a.z * b.w + a.w * b.z + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat quat_normalize(const Quat& q) {   // FUN_00142600
    const F s = F(1.0f) / sqrt_fpu(q.x * q.x + q.w * q.w + q.y * q.y + q.z * q.z);
    return {q.x * s, q.y * s, q.z * s, q.w * s};
}
inline Quat quat_from_matrix(const M3& m) {   // FUN_00142660
    const F tr = m.r[2].z + (m.r[0].x + m.r[1].y), half = 0.5f, one = 1.0f;
    if (tr > F(0.0f)) {
        const F s = vu_sqrt(one + tr), k = half / s;
        return {k * (m.r[1].z - m.r[2].y), k * (m.r[2].x - m.r[0].z), k * (m.r[0].y - m.r[1].x), half * s};
    }
    const F a[3][3] = {{m.r[0].x, m.r[0].y, m.r[0].z}, {m.r[1].x, m.r[1].y, m.r[1].z}, {m.r[2].x, m.r[2].y, m.r[2].z}};
    int i = a[1][1] > a[0][0] ? 1 : 0;
    if (a[2][2] > a[i][i]) i = 2;
    const int j = (i + 1) % 3, k = (j + 1) % 3;
    const F s = vu_sqrt(one + (a[i][i] - (a[j][j] + a[k][k])));
    const F t = s == F(0.0f) ? s : half / s;
    F q[3];
    q[i] = half * s;
    q[j] = t * (a[i][j] + a[j][i]);
    q[k] = t * (a[i][k] + a[k][i]);
    return {q[0], q[1], q[2], t * (a[j][k] - a[k][j])};
}
inline M3 quat_to_matrix(const Quat& q) {   // FUN_00141D30
    const F s = F(2.0f) / (q.y * q.y + q.x * q.x + q.z * q.z + q.w * q.w);
    const F xs = q.x * s, ys = q.y * s, zs = q.z * s;
    const F wx = q.w * xs, wy = q.w * ys, wz = q.w * zs;
    const F xx = q.x * xs, xy = q.x * ys, xz = q.x * zs, yy = q.y * ys, yz = q.y * zs, zz = q.z * zs;
    return {{{F(1.0f) - (yy + zz), xy + wz, xz - wy}, {xy - wz, F(1.0f) - (xx + zz), yz + wx}, {xz + wy, yz - wx, F(1.0f) - (xx + yy)}}};
}
// World inverse inertia R^T diag(d) R (FUN_0016DDC0, VU0).
inline M3 world_inv_inertia(const M3& rot, const V3& d) {
    const V3 rows[3] = {scale(rot.r[0], d.x), scale(rot.r[1], d.y), scale(rot.r[2], d.z)};
    const M3 t = transpose(rot);
    M3 o;
    for (int i = 0; i < 3; ++i) o.r[i] = add(add(scale(rows[0], t.r[i].x), scale(rows[1], t.r[i].y)), scale(rows[2], t.r[i].z));
    return o;
}

// ---- libm of the game: the fdlibm float functions, compiled with the FPU rules above ----
inline F k_sin(F x, F y, bool iy) {   // FUN_00122310
    if ((bits(x.v) & 0x7FFFFFFF) <= 0x31FFFFFF && static_cast<int>(x.v) == 0) return x;
    const F S1 = from_bits(0xBE2AAAAA), S2 = from_bits(0x3C088889), S3 = from_bits(0xB9500D01), S4 = from_bits(0x3638EF1A),
            S5 = from_bits(0xB2D72F34), S6 = from_bits(0x2F2EC9D2);
    const F z = x * x, v = z * x;
    const F r = z * (z * (z * (z * S6 + S5) + S4) + S3) + S2;
    if (!iy) return x + v * (z * r + S1);
    return x - (z * (y * F(0.5f) - v * r) - y - v * S1);
}
inline F k_cos(F x, F y) {   // FUN_001219A0
    const uint32_t ix = bits(x.v) & 0x7FFFFFFF;
    if (ix <= 0x31FFFFFF && static_cast<int>(x.v) == 0) return 1.0f;
    const F C1 = from_bits(0x3D2AAAAA), C2 = from_bits(0xBAB60B60), C3 = from_bits(0x37D00D00), C4 = from_bits(0xB493F27B),
            C5 = from_bits(0x310F74F5), C6 = from_bits(0xAD47D74E);
    const F z = x * x;
    const F r = z * (z * (z * (z * (z * (z * C6 + C5) + C4) + C3) + C2) + C1);
    if (ix <= 0x3E999999) return F(1.0f) - (z * F(0.5f) - (z * r - x * y));
    const F qx = ix > 0x3F480000 ? from_bits(0x3E900000) : from_bits(ix - 0x01000000);
    const F hz = z * F(0.5f) - qx;
    return (F(1.0f) - qx) - (hz - (z * r - x * y));
}
inline int rem_pio2(F x, F y[2]) {   // FUN_00121528 (|x| <= 128 * pi / 2)
    const uint32_t hx = bits(x.v), ix = hx & 0x7FFFFFFF;
    const F p1 = from_bits(0x3FC90F80), p1t = from_bits(0x37354442), p2 = from_bits(0x373543FF), p2t = from_bits(0x2E85A308),
            p3 = from_bits(0x2E85A300), p3t = from_bits(0x248D3131);
    if (ix <= 0x3F490FD8) { y[0] = x; y[1] = 0.0f; return 0; }
    const bool negx = (hx >> 31) != 0;
    if (ix <= 0x4016CBE3) {
        F z = fabs(x) - p1, t = p1t;
        if ((ix & 0xFFFFFFF0u) == 0x3FC90FD0) { z = z - p2; t = p2t; }
        y[0] = z - t;
        y[1] = (z - y[0]) - t;
        if (negx) { y[0] = -y[0]; y[1] = -y[1]; return -1; }
        return 1;
    }
    const F t = fabs(x);
    const int n = static_cast<int>((t * from_bits(0x3F22F984) + F(0.5f)).v);
    const F fn = static_cast<float>(n);
    F r = t - fn * p1, w = fn * p1t;
    y[0] = r - w;
    const int j = static_cast<int>(ix >> 23);
    if (j - static_cast<int>((bits(y[0].v) >> 23) & 0xFF) > 8) {
        F q = r;
        w = fn * p2;
        r = q - w;
        w = fn * p2t - (q - r - w);
        y[0] = r - w;
        if (j - static_cast<int>((bits(y[0].v) >> 23) & 0xFF) > 25) {
            q = r;
            w = fn * p3;
            r = q - w;
            w = fn * p3t - (q - r - w);
            y[0] = r - w;
        }
    }
    y[1] = (r - y[0]) - w;
    if (negx) { y[0] = -y[0]; y[1] = -y[1]; return -n; }
    return n;
}
inline F sin(F x) {   // FUN_00122CC8
    F y[2];
    switch (rem_pio2(x, y) & 3) {
        case 0: return k_sin(y[0], y[1], (bits(x.v) & 0x7FFFFFFF) > 0x3F490FD8);
        case 1: return k_cos(y[0], y[1]);
        case 2: return -k_sin(y[0], y[1], true);
        default: return -k_cos(y[0], y[1]);
    }
}
inline F cos(F x) {   // FUN_00122A78
    F y[2];
    switch (rem_pio2(x, y) & 3) {
        case 0: return k_cos(y[0], y[1]);
        case 1: return -k_sin(y[0], y[1], true);
        case 2: return -k_cos(y[0], y[1]);
        default: return k_sin(y[0], y[1], true);
    }
}
inline F atan(F x) {   // FUN_00122780
    static const uint32_t kHi[4] = {0x3EED6338, 0x3F490FDA, 0x3F7B985D, 0x3FC90FDA};
    static const uint32_t kLo[4] = {0x31AC3769, 0x33222167, 0x33140FB4, 0x33A22168};
    static const uint32_t kT[11] = {0x3EAAAAAB, 0xBE4CCCCC, 0x3E124924, 0xBDE38E38, 0x3DBA2E6E, 0xBD9D8795,
                                    0x3D886B34, 0xBD6EF16A, 0x3D4BDA59, 0xBD15A221, 0x3C8569D7};
    const auto T = [](int i) { return F(from_bits(kT[i])); };
    const uint32_t hx = bits(x.v), ix = hx & 0x7FFFFFFF;
    const bool negx = (hx >> 31) != 0;
    if (ix > 0x507FFFFF) return negx ? -1.57079625f : 1.57079625f;
    int id = -1;
    if (ix <= 0x3EDFFFFF) {
        if (ix <= 0x30FFFFFF) return x;
    } else {
        x = fabs(x);
        const F one = 1.0f;
        if (ix <= 0x3F2FFFFF) { id = 0; x = (x + x - one) / (x + F(2.0f)); }
        else if (ix <= 0x3F97FFFF) { id = 1; x = (x - one) / (x + one); }
        else if (ix <= 0x401BFFFF) { id = 2; x = (x - F(1.5f)) / (x * F(1.5f) + one); }
        else { id = 3; x = F(-1.0f) / x; }
    }
    const F z = x * x, w = z * z;
    const F s1 = z * (w * (w * (w * (w * (w * T(10) + T(8)) + T(6)) + T(4)) + T(2)) + T(0));
    const F s2 = w * (w * (w * (w * (w * T(9) + T(7)) + T(5)) + T(3)) + T(1));
    if (id < 0) return x - x * (s1 + s2);
    const F r = F(from_bits(kHi[id])) - (x * (s1 + s2) - F(from_bits(kLo[id])) - x);
    return negx ? -r : r;
}
inline F asin(F x) {   // FUN_001202A0, the branch for |x| < 0.5
    const auto K = [](uint32_t v) { return F(from_bits(v)); };
    if ((bits(x.v) & 0x7FFFFFFF) <= 0x31FFFFFF) return x;
    const F one = 1.0f, t = x * x;
    const F p = t * (t * (t * (t * (t * (t * K(0x3811EF08) + K(0x3A4F7F04)) + K(0xBD241146)) + K(0x3E4E0AA8)) + K(0xBEA6B08F)) + K(0x3E2AAAAA));
    const F q = t * (t * (t * (t * K(0x3D9DC62D) + K(0xBF303360)) + K(0x4001572C)) + K(0xC019D138)) + one;
    return x + x * (p / q);
}
inline F atan2(F y, F x) {   // FUN_00120638
    const uint32_t hx = bits(x.v), hy = bits(y.v), ix = hx & 0x7FFFFFFF, iy = hy & 0x7FFFFFFF;
    if (hx == 0x3F800000) return atan(y);
    const int m = static_cast<int>((hx >> 30) & 2) | static_cast<int>(hy >> 31);
    const F pi = from_bits(0x40490FDA), pi_lo = from_bits(0x34222168), half_pi = from_bits(0x3FC90FDA);
    if (iy == 0) return m < 2 ? y : (m == 2 ? pi : -pi);
    if (ix == 0) return (hy >> 31) ? -half_pi : half_pi;
    const int k = (static_cast<int>(iy) - static_cast<int>(ix)) >> 23;
    F z;
    if (k > 60) z = half_pi;
    else if ((hx >> 31) && k < -60) z = 0.0f;
    else z = atan(fabs(y / x));
    switch (m) {
        case 0: return z;
        case 1: return -z;
        case 2: return pi - (z - pi_lo);
        default: return (z - pi_lo) - pi;
    }
}


// powf (FUN_00120D28) for a normal x > 0 and 0 <= y: the C library's algorithm, with its constants.
inline F pow(F x, F y) {
    if (y.v == 0.0f) return 1.0f;
    const F bp[2] = {1.0f, 1.5f}, dp_h[2] = {0.0f, from_bits(0x3F15C000)}, dp_l[2] = {0.0f, from_bits(0x35D1CFDC)};
    const auto head = [](F a) { return F(from_bits(bits(a.v) & 0xFFFFF000u)); };
    int n = static_cast<int>(bits(x.v) >> 23) - 0x7F;
    uint32_t ix = (bits(x.v) & 0x7FFFFF) | 0x3F800000;
    int k = 0;
    if ((ix & 0x7FFFFF) > 0x5DB3D6) {
        ++n;
        ix -= 0x00800000;
    } else if ((ix & 0x7FFFFF) > 0x1CC471) {
        k = 1;
    }
    const F ax = from_bits(ix);
    F u = ax - bp[k], v = F(1.0f) / (ax + bp[k]);
    const F s = u * v, s_h = head(s);
    F t_h = from_bits(((ix >> 1) | 0x20000000) + 0x40000 + (static_cast<uint32_t>(k) << 21));
    F t_l = ax - (t_h - bp[k]);
    const F s_l = v * ((u - s_h * t_h) - s_h * t_l);
    F s2 = s * s;
    const auto L = [](uint32_t u32) { return F(from_bits(u32)); };
    F r = s2 * s2 * (L(0x3F199999) + s2 * (L(0x3EDB6DB7) + s2 * (L(0x3EAAAAAB) + s2 * (L(0x3E8BA304) + s2 * (L(0x3E6C3254) + s2 * L(0x3E53F142))))));
    r = r + s_l * (s_h + s);
    s2 = s_h * s_h;
    t_h = head(F(3.0f) + s2 + r);
    t_l = r - ((t_h - F(3.0f)) - s2);
    u = s_h * t_h;
    v = s_l * t_h + t_l * s;
    F p_h = head(u + v), p_l = v - (p_h - u);
    const F z_h = L(0x3F763800) * p_h, z_l = p_h * L(0x369DC39F) + p_l * L(0x3F76384E) + dp_l[k];
    const F t = static_cast<float>(n);
    const F t1 = head(((z_h + z_l) + dp_h[k]) + t);
    const F t2 = z_l - (((t1 - t) - dp_h[k]) - z_h);
    const F y1 = head(y);
    p_l = (y - y1) * t1 + y * t2;
    p_h = y1 * t1;
    F z = p_l + p_h;
    const uint32_t j = bits(z.v), i = j & 0x7FFFFFFF;
    if (static_cast<int32_t>(j) >= 0x43000000) return from_bits(0x7F7FFFFF);
    if ((j >> 31) && i >= 0x43160000) return 0.0f;
    int e = 0;
    if (i > 0x3F000000) {
        const uint32_t m = j + (0x00800000u >> (static_cast<int>(i >> 23) - 0x7F + 1));
        const int q = static_cast<int>((m & 0x7FFFFFFF) >> 23) - 0x7F;
        p_h = p_h - F(from_bits(m & ~(0x007FFFFFu >> q)));
        e = static_cast<int>(((m & 0x007FFFFF) | 0x00800000) >> (23 - q));
        if (j >> 31) e = -e;
    }
    const F tt = head(p_l + p_h);
    u = tt * L(0x3F317200);
    v = (p_l - (tt - p_h)) * L(0x3F317217) + tt * L(0x35BFBE8C);
    z = u + v;
    const F w = v - (z - u);
    const F zz = z * z;
    const F c = z - zz * (L(0x3E2AAAAA) + zz * (L(0xBB360B60) + zz * (L(0x388AB354) + zz * (L(0xB5DDEA0E) + zz * L(0x3331BB4B)))));
    r = (z * c) / (c - F(2.0f)) - (w + z * w);
    z = F(1.0f) - (r - z);
    return flush(std::ldexp(z.v, e));
}

}  // namespace game::ee

namespace game {
inline float ee_mul(float a, float b) { return (ee::F(a) * ee::F(b)).v; }
inline float ee_add(float a, float b) { return (ee::F(a) + ee::F(b)).v; }
inline float ee_sub(float a, float b) { return (ee::F(a) - ee::F(b)).v; }
}  // namespace game
