#pragma once
// CPU twin of the GARAGE car vertex math (model_vs.hlsl must compute the same formulas) and of the oracle's VU1 loop.
// Facts and sources: native/docs/oracle_3d_audit.md section 11 (11.1 matrices, 11.3 lighting and colour, 11.4 projection);
// the check against the oracle's XGKICK vertices is native/tools/check_xform_vs_oracle.py (`--dump-xform` writes this
// file's output for one frame).
//
// Conventions: row vectors. A point is p = (x, y, z, 1) and the screen transform is p * S with S = Obj x View x Proj
// (Mat4::m[row][col], mul(A, B) = A * B). The VU works in GS 1/16 units with the 2048 offset of the projection:
//   X = p * S,  q = 1 / X.w,  gs16.xy = trunc(16 * X.xy * q),  gs16.z = trunc(16 * X.z * q)
// and the GS pixel is gs16 / 16 - (1728, 1824), i.e. the screen centre is (320, 224) (640 x 448 target).
// Depth: Zgs = Zs + Zo / z (view z), upright (Zs, Zo) = (-63.0631, 32531.53), mirror (-160.9023, 32580.45).
//
// Everything in this header is a camera or game rule except the car placement (theta, WheelSetup in the dev scene).
#include <cmath>
#include <cstdint>

namespace modelxf {

struct Mat4 {
    float m[4][4];
};

inline Mat4 identity() {
    Mat4 r{};
    for (int i = 0; i < 4; ++i) r.m[i][i] = 1.0f;
    return r;
}

// C = A * B (row-vector: apply A, then B).
inline Mat4 mul(const Mat4& a, const Mat4& b) {
    Mat4 c{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) s += a.m[i][k] * b.m[k][j];
            c.m[i][j] = s;
        }
    return c;
}

// Camera preset A (garage.md 6, audit 11.1). The traced View / Proj values of the oracle (qw 17..24, float32).
// View rows (1,0,0) (0,-0.993786335,-0.111304075) (0,0.111304067,-0.993786395), translation (0, 0.526706696, 10.121516228).
// Proj: fx = 1080.3017578, fy = 985.77532959 (= 320 / tan 16.5 deg, fy = 0.9125 fx), centre row (2048, 2048).
constexpr float kFx = 1080.3017578f;
constexpr float kFy = 985.7753296f;
constexpr float kCentreGs = 2048.0f;
constexpr float kOffsetX = 1728.0f;  // pixels: GS 2048 - 320
constexpr float kOffsetY = 1824.0f;  // pixels: GS 2048 - 224
// Pixel-centre shift added by the vertex shader (x and y): PCSX2's software renderer samples a pixel at its integer GS
// coordinate, D3D at +0.5 of the target pixel (native/docs/pcsx2_compare.md). The oracle samples at +0.5 instead (shift 0).
constexpr float kPixelCentre = 0.5f;
// The fraction of XYOFFSET y on every second vsync, used for --field-phase-odd.
constexpr float kOffsetYOddFraction = 0.5f;
constexpr float kTargetW = 640.0f;
constexpr float kTargetH = 448.0f;

// Depth constants of the two passes (audit 11.1). Zgs = trunc(16 * (Zs + Zo / z)).
constexpr float kZsUpright = -63.0631f;
constexpr float kZoUpright = 32531.53f;
constexpr float kZsMirror = -160.9023f;
constexpr float kZoMirror = 32580.45f;

inline Mat4 view_matrix() {
    Mat4 v = identity();
    v.m[0][0] = 1.0f;
    v.m[1][1] = -0.993786335f;
    v.m[1][2] = -0.111304075f;
    v.m[2][1] = 0.111304067f;
    v.m[2][2] = -0.993786395f;
    v.m[3][0] = 0.0f;
    v.m[3][1] = 0.526706696f;
    v.m[3][2] = 10.121516228f;
    return v;
}

// Projection with the pass's depth constants (row 2 = (2048, 2048, Zs, 1), row 3 = (0, 0, Zo, 0)).
inline Mat4 projection(float zs, float zo) {
    Mat4 p{};
    p.m[0][0] = kFx;
    p.m[1][1] = kFy;
    p.m[2][0] = kCentreGs;
    p.m[2][1] = kCentreGs;
    p.m[2][2] = zs;
    p.m[2][3] = 1.0f;
    p.m[3][2] = zo;
    return p;
}

// Ry(theta) with the rows of audit 11.1: (c,0,s) (0,1,0) (-s,0,c). The rotation part of an object (no translation).
inline Mat4 ry(float theta) {
    Mat4 r = identity();
    const float c = std::cos(theta), s = std::sin(theta);
    r.m[0][0] = c;
    r.m[0][2] = s;
    r.m[2][0] = -s;
    r.m[2][2] = c;
    return r;
}

// Rx(a) with the rows of audit 11.1: (1,0,0) (0,cos a, sin a) (0,-sin a, cos a).
inline Mat4 rx(float a) {
    Mat4 r = identity();
    const float c = std::cos(a), s = std::sin(a);
    r.m[1][1] = c;
    r.m[1][2] = s;
    r.m[2][1] = -s;
    r.m[2][2] = c;
    return r;
}

// Rz(a) for wheel spin about the local Z axle: (cos a, sin a, 0) (-sin a, cos a, 0) (0,0,1).
inline Mat4 rz(float a) {
    Mat4 r = identity();
    const float c = std::cos(a), s = std::sin(a);
    r.m[0][0] = c;
    r.m[0][1] = s;
    r.m[1][0] = -s;
    r.m[1][1] = c;
    return r;
}

// Wheel object (audit 11.1): p' = ((p Rz(spin) [F]) Rx(camber) Ry(toe)) Ry(theta) + h Ry(theta), hub h in car space, F = diag(-1,1,-1)
// (180 deg about Y) applied first for the rim of the z > 0 wheels. The toe rotation is given by its sin / cos (the game's
// own values, audit 13.6); Ry(toe) = (c,0,s) (0,1,0) (-s,0,c) as ry().
inline Mat4 wheel_obj(float theta, const float hub[3], float camber, float toe_sin, float toe_cos, bool flip,
                      float spin_rad = 0.0f) {
    Mat4 f = identity();
    if (flip) {
        f.m[0][0] = -1.0f;
        f.m[2][2] = -1.0f;
    }
    Mat4 toe = identity();
    toe.m[0][0] = toe_cos;
    toe.m[0][2] = toe_sin;
    toe.m[2][0] = -toe_sin;
    toe.m[2][2] = toe_cos;
    const Mat4 yaw = ry(theta);
    const Mat4 spin = spin_rad != 0.0f ? rz(flip ? -spin_rad : spin_rad) : identity();
    Mat4 m = mul(mul(mul(mul(spin, f), rx(camber)), toe), yaw);
    // translation = h * Ry(theta) (row vector)
    for (int j = 0; j < 3; ++j) m.m[3][j] = hub[0] * yaw.m[0][j] + hub[1] * yaw.m[1][j] + hub[2] * yaw.m[2][j];
    m.m[3][3] = 1.0f;
    return m;
}

// Turntable (garage_render.md 10.4): n = vsyncs since the reset (n >= 0), one update per vsync, step 0.25 (1 + 0.95^n) deg:
// yaw = 0.25 (n + 19 (1 - 0.95^n)) deg. The oracle's V2160 frame has n = 30 (yaw 11.2305 deg, audit 11.1).
inline double turntable_yaw_deg(int n) {
    if (n <= 0) return 0.0;
    return 0.25 * (static_cast<double>(n) + 19.0 * (1.0 - std::pow(0.95, static_cast<double>(n))));
}

// Upright body: Ry(theta) + (0, 0.3179, 0). The -0.17556345 Y offset is in the vertex data (body packages), see the dev
// scene. `hub_y` is the matrix translation (tyre radius, audit 11.1).
// `pitch`: front and rear ride height differ (FUN_00361030: a turn about the car's z axis, axle 0 (+x) up).
inline Mat4 body_obj(float theta, float hub_y, float pitch = 0.0f) {
    Mat4 m = pitch != 0.0f ? mul(rz(pitch), ry(theta)) : ry(theta);
    m.m[3][0] = 0.0f;
    m.m[3][1] = hub_y;
    m.m[3][2] = 0.0f;
    return m;
}

// Shadow: Ry(theta) with the Y row zeroed (flattened), translation (0, 0.01, 0) (audit 11.1).
inline Mat4 shadow_obj(float theta) {
    Mat4 m = ry(theta);
    for (int j = 0; j < 3; ++j) m.m[1][j] = 0.0f;
    m.m[3][0] = 0.0f;
    m.m[3][1] = 0.01f;
    m.m[3][2] = 0.0f;
    return m;
}

// Mirror pass: Obj x diag(1,-1,1) (the Y column, so the Y row and the translation y are negated; world reflection
// about y = 0). Winding is reversed by the caller (audit 11.7).
inline Mat4 mirror_of(const Mat4& obj) {
    Mat4 m = obj;
    for (int i = 0; i < 4; ++i) m.m[i][1] = -m.m[i][1];
    return m;
}

inline Mat4 screen_matrix(const Mat4& obj, bool mirror) {
    return mul(mul(obj, view_matrix()), projection(mirror ? kZsMirror : kZsUpright, mirror ? kZoMirror : kZoUpright));
}

// One vertex after the VU math (GS units). x16 / y16 / z16 are trunc(16 * X * q) with X in GS space (audit 11.4).
struct GsVertex {
    int32_t x16;
    int32_t y16;
    int32_t z16;
    float q;  // 1 / W
};

inline GsVertex gs_transform(const Mat4& screen, const float pos[3]) {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    const float p[4] = {pos[0], pos[1], pos[2], 1.0f};
    for (int k = 0; k < 4; ++k) {
        x += p[k] * screen.m[k][0];
        y += p[k] * screen.m[k][1];
        z += p[k] * screen.m[k][2];
        w += p[k] * screen.m[k][3];
    }
    GsVertex g{};
    g.q = 1.0f / w;
    g.x16 = static_cast<int32_t>(std::trunc(16.0f * x * g.q));
    g.y16 = static_cast<int32_t>(std::trunc(16.0f * y * g.q));
    g.z16 = static_cast<int32_t>(std::trunc(16.0f * z * g.q));
    return g;
}

// ---------------------------------------------------------------------------------------------------- lighting
// Lighting of audit 11.3: two lights (unit directions TOWARD the light, world, Y up), colour 0.5 each, ambient 0.53 x qw56.
// The directions are the game's (-20,-100,-60), (30,-90,20) normalised and negated (the EE light table).
struct Lights {
    float dir[2][3];
};

inline Lights default_lights() {
    const float raw[2][3] = {{-20.0f, -100.0f, -60.0f}, {30.0f, -90.0f, 20.0f}};
    Lights L{};
    for (int k = 0; k < 2; ++k) {
        const float l = std::sqrt(raw[k][0] * raw[k][0] + raw[k][1] * raw[k][1] + raw[k][2] * raw[k][2]);
        for (int c = 0; c < 3; ++c) L.dir[k][c] = -raw[k][c] / l;
    }
    return L;
}

constexpr float kLightColour = 0.5f;
constexpr float kAmbient = 0.53f;

// Program family per batch (audit 11.3): 0 = lit by normal (programs 3088 / 3152), 1 = lit x vertex colour
// (2064 / 2066 / 2128), 2 = unlit vertex colour (2049 / 2065 / 2067 / 2075), 3 = the picture as a reflection, no light (2369 / 2385,
// VU1 program 0x14C0: the uv of the reflection packet).
enum Family : int { kFamLitNormal = 0, kFamLitVcol = 1, kFamUnlitVcol = 2, kFamMirror = 3 };

struct Colour {
    float rgba[4];  // GS colour bytes (integer valued): rgb up to 255, alpha up to 128 (1.0)
};

// Per-vertex colour, the formulas of audit 11.3. n = s8 / 127 (not renormalised), vcol = V4-8 bytes (0x80 when the
// batch has no colour slot), mat = qw54 (rgba scalars), scale = qw218 rgb (255, or 128.01 with vi09 bit 0x40),
// amb56 = qw56, rot = upright object rotation (the normal is taken in the upright frame for both passes).
inline Colour vertex_colour(int family, const float n[3], const uint8_t vcol[4], const float mat[4], float scale,
                            float amb56, const Mat4& rot, const Lights& L) {
    // n_world = n x Rot(Obj) (row vector)
    float nw[3];
    for (int j = 0; j < 3; ++j) nw[j] = n[0] * rot.m[0][j] + n[1] * rot.m[1][j] + n[2] * rot.m[2][j];
    float d[2];
    for (int k = 0; k < 2; ++k) {
        const float dot = nw[0] * L.dir[k][0] + nw[1] * L.dir[k][1] + nw[2] * L.dir[k][2];
        d[k] = dot > 0.0f ? dot : 0.0f;
    }
    const float light = kAmbient * amb56 + kLightColour * d[0] + kLightColour * d[1];
    Colour c{};
    if (family == kFamLitNormal) {
        for (int k = 0; k < 3; ++k) {
            const float v = std::trunc(light * scale * mat[k]);
            c.rgba[k] = v < 255.0f ? v : 255.0f;
        }
        const float a = std::trunc(128.0f * mat[3]);
        c.rgba[3] = a < 128.0f ? a : 128.0f;
    } else {
        const float vc[4] = {static_cast<float>(vcol[0]), static_cast<float>(vcol[1]), static_cast<float>(vcol[2]),
                             static_cast<float>(vcol[3])};
        if (family == kFamLitVcol) {
            for (int k = 0; k < 3; ++k) {
                const float v = std::trunc(light * (vc[k] * scale / 255.0f * mat[k]));
                c.rgba[k] = v < 255.0f ? v : 255.0f;
            }
        } else {
            for (int k = 0; k < 3; ++k) c.rgba[k] = std::trunc(vc[k] * scale / 255.0f * mat[k]);
        }
        const float a = std::trunc(vc[3] * 128.0f / 255.0f * mat[3]);
        c.rgba[3] = family == kFamLitVcol ? (a < 128.0f ? a : 128.0f) : a;
    }
    return c;
}

}  // namespace modelxf
