#include "scenes/env_layer_b.h"

#include <cmath>
#include <cstring>

#include "formats/car_db.h"

// Port of native/tools/env_layer_b.py. The per-pixel arithmetic is float32 and evaluated in the reference's order; the
// scene vectors are double, as in the reference (numpy float64), and cast to float32 where it casts.
#pragma fp_contract(off)

namespace garage {
namespace {

bool read_f32x3(const IFileSource& game, uint32_t va, double out[3], std::string& err) {
    uint8_t b[12];
    if (!cardb::elf_read(game, va, b, sizeof b, err)) return false;
    for (int i = 0; i < 3; ++i) {
        float f;
        std::memcpy(&f, b + 4 * i, 4);
        out[i] = f;
    }
    return true;
}

void normalize(double v[3]) {
    const double n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int i = 0; i < 3; ++i) v[i] = v[i] / n;
}

void cross(const double a[3], const double b[3], double out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

float clip01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

}  // namespace

bool make_env_layer_b(const IFileSource& game, std::vector<uint8_t>& rgba, std::string& err, const modelxf::Mat4* view, bool upright) {
    constexpr int w = kEnvBSize, h = kEnvBSize;
    rgba.assign(static_cast<size_t>(w) * h * 4, 0);

    // Scene vectors (double): L_j = normalize(-dir_j), view rotation V (columns xax, -yax, -zax), M = F V, Leff = M L.
    double dirs[3][3], cols[3][3], eye[3], tgt[3];
    for (int j = 0; j < 3; ++j) {
        if (!read_f32x3(game, 0x3CA9D0u + 16u * j, dirs[j], err)) return false;
        if (!read_f32x3(game, 0x3CAA00u + 16u * j, cols[j], err)) return false;
    }
    if (!read_f32x3(game, 0x3CAB00u, eye, err) || !read_f32x3(game, 0x3CAB10u, tgt, err)) return false;

    double Lv[3][3];
    for (int j = 0; j < 3; ++j) {
        for (int i = 0; i < 3; ++i) Lv[j][i] = -dirs[j][i];
        normalize(Lv[j]);
    }
    double fwd[3] = {tgt[0] - eye[0], tgt[1] - eye[1], tgt[2] - eye[2]};
    normalize(fwd);
    const double zax[3] = {-fwd[0], -fwd[1], -fwd[2]};
    const double up[3] = {0.0, 1.0, 0.0};
    double xax[3], yax[3];
    cross(up, zax, xax);
    normalize(xax);
    cross(zax, xax, yax);
    // V[i][k] = column k of V, the columns being xax, -yax, -zax.
    double Vc[3][3] = {{xax[0], xax[1], xax[2]},
                       {-yax[0], -yax[1], -yax[2]},
                       {-zax[0], -zax[1], -zax[2]}};
    if (view)
        for (int k = 0; k < 3; ++k)
            for (int i = 0; i < 3; ++i) Vc[k][i] = view->m[i][k];
    const double F[3] = {1.0, -1.0, 1.0};
    float Leff[3][3];
    for (int j = 0; j < 3; ++j) {
        for (int i = 0; i < 3; ++i) {
            double acc = 0.0;
            // The light with its height negated, seen by the camera (for preset A equal to F V^T, which is exact to the byte).
            for (int k = 0; k < 3; ++k) acc += view ? Vc[i][k] * (upright ? 1.0 : F[k]) * Lv[j][k] : F[i] * Vc[k][i] * Lv[j][k];
            Leff[j][i] = static_cast<float>(acc);
        }
    }
    float C[3][3];
    for (int j = 0; j < 3; ++j)
        for (int k = 0; k < 3; ++k) C[j][k] = static_cast<float>(cols[j][k]);
    const float E[3] = {0.0f, 0.0f, 1.0f};

    // Grid coordinates: u accumulates from -1 in steps s, the step added before each pixel.
    const float s = 1.0f / (63.5f + 1.0f);
    float u[w];
    float acc = -1.0f;
    for (int i = 0; i < w; ++i) {
        acc = acc + s;
        u[i] = acc;
    }

    for (int row = 0; row < h; ++row) {
        for (int col = 0; col < w; ++col) {
            const float U = u[col];
            const float Vv = u[row];
            const float q = 1.0f - (U * U + Vv * Vv);
            const bool inside = q >= 0.0f;
            const float N[3] = {U, Vv, -std::sqrt(inside ? q : 0.0f)};
            float d[3];
            for (int j = 0; j < 3; ++j) d[j] = N[0] * Leff[j][0] + N[1] * Leff[j][1] + N[2] * Leff[j][2];
            const bool black = d[0] < 0.0f && d[1] < 0.0f && d[2] < 0.0f;
            float rgb[3] = {0.0f, 0.0f, 0.0f};
            for (int j = 0; j < 3; ++j) {
                const float lit = clip01(d[j] * 10000.0f);
                const float two_d = 2.0f * d[j];
                float R[3];
                for (int k = 0; k < 3; ++k) R[k] = Leff[j][k] - two_d * N[k];
                const float dot = R[0] * E[0] + R[1] * E[1] + R[2] * E[2];
                float x = clip01(dot * lit);
                x = std::pow(x, 32.0f);
                for (int k = 0; k < 3; ++k) rgb[k] = rgb[k] + x * C[j][k];
            }
            uint8_t* px = &rgba[(static_cast<size_t>(row) * w + col) * 4];
            const bool lit_px = inside && !black;
            for (int k = 0; k < 3; ++k) {
                const float v = std::fmin(rgb[k] * 255.0f, 255.0f);
                px[k] = lit_px ? static_cast<uint8_t>(v) : 0;
            }
            px[3] = 0x80;
        }
    }
    return true;
}

}  // namespace garage
