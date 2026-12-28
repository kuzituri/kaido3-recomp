#include "scenes/race_cones.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/tim2.h"
#include "platform/log.h"

namespace race {
namespace {

constexpr size_t kPoints = 25;                    // 16 bytes each: x, y, z, 1
constexpr float kNumberLow = 2.0f, kNumberHigh = 3.28f;   // m above the point

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

bool RaceCones::load(Renderer& r, const std::vector<uint8_t>& blob, std::string& err) {
    unload(r);
    if (blob.size() < 0x20 || le32(blob.data()) != 4) return true;
    size_t at[5];
    for (size_t i = 0; i < 4; ++i) at[i] = le32(blob.data() + 4 + 4 * i);
    at[4] = blob.size();
    for (size_t i = 0; i < 4; ++i)
        if (at[i] > at[i + 1] || at[i + 1] > blob.size()) return true;
    if (at[1] - at[0] < 16 * kPoints) return true;
    const std::vector<uint8_t> tim(blob.begin() + static_cast<std::ptrdiff_t>(at[1]), blob.begin() + static_cast<std::ptrdiff_t>(at[2]));
    std::vector<Tim2Picture> pics;
    if (!tim2_parse(tim, pics, err)) return false;
    if (pics.size() < kCones) {
        err = "cones: number pictures missing";
        return false;
    }
    for (int i = 0; i < kCones; ++i) {
        std::vector<uint8_t> px;
        if (!tim2_decode_rgba(tim, pics[static_cast<size_t>(i)], px, err) || !r.create_texture(pics[static_cast<size_t>(i)].width, pics[static_cast<size_t>(i)].height, px.data(), numbers_[i], err)) {
            unload(r);
            return false;
        }
    }
    points_.resize(kPoints);
    for (size_t i = 0; i < kPoints; ++i) std::memcpy(points_[i].data(), blob.data() + at[0] + 16 * i, 12);
    model_.assign(blob.begin() + static_cast<std::ptrdiff_t>(at[2]), blob.begin() + static_cast<std::ptrdiff_t>(at[3]));
    arrow_model_.assign(blob.begin() + static_cast<std::ptrdiff_t>(at[3]), blob.begin() + static_cast<std::ptrdiff_t>(at[4]));
    return true;
}

void RaceCones::unload(Renderer& r) {
    for (GpuTexture& t : numbers_) r.release_texture(t);
    r.release_buffer(vb_);
    r.release_buffer(ib_);
    points_.clear();
    model_.clear();
    arrow_model_.clear();
}

void RaceCones::plan(double x, double z, double out[2]) const {
    if (points_.empty()) return;
    const auto &a = points_.front(), &b = points_.back();
    out[0] = (x - a[0]) / (b[0] - a[0]);
    out[1] = (z - a[2]) / (b[2] - a[2]);
}

void RaceCones::draw_numbers(Renderer& r, const garage::Garage3D::RaceView& v, ModelPass& pass) {
    if (points_.empty()) return;
    struct Quad {
        int cone;
        float x, y, half, depth;   // centre and half side on the screen
    };
    std::vector<Quad> quads;
    for (int i = 0; i < kCones; ++i) {
        const float* p = place(i);
        float s[2][3];
        for (int e = 0; e < 2; ++e) {
            const float y = p[1] + (e ? kNumberHigh : kNumberLow);
            float c[3];
            for (int k = 0; k < 3; ++k) c[k] = p[0] * v.view.m[0][k] + y * v.view.m[1][k] + p[2] * v.view.m[2][k] + v.view.m[3][k];
            s[e][2] = c[2];
            if (c[2] <= v.near) continue;
            // Whole pixels, as in the game.
            s[e][0] = std::floor(v.fx * c[0] / c[2]);
            s[e][1] = std::floor(v.fy * c[1] / c[2]);
        }
        if (s[0][2] <= v.near || s[1][2] <= v.near) continue;
        const float half = 0.5f * std::fabs(s[1][1] - s[0][1]);
        if (half <= 0.0f || std::fabs(s[0][0]) > 320.0f + half) continue;
        // A GS sprite samples at whole coordinates, half a pixel before the pixel centres of the triangles drawn here.
        quads.push_back({i, s[0][0] - 0.5f, 0.5f * (s[0][1] + s[1][1]) - 0.5f, half, s[0][2]});
    }
    r.release_buffer(vb_);
    r.release_buffer(ib_);
    if (quads.empty()) return;

    // The corners are given in the camera frame.
    std::vector<ModelVertex> verts;
    std::vector<uint32_t> idx;
    for (const Quad& q : quads) {
        const uint32_t base = static_cast<uint32_t>(verts.size());
        for (int k = 0; k < 4; ++k) {
            ModelVertex mv{};
            mv.pos[0] = (q.x + ((k & 1) ? q.half : -q.half)) * q.depth / v.fx;
            mv.pos[1] = (q.y + ((k & 2) ? q.half : -q.half)) * q.depth / v.fy;
            mv.pos[2] = q.depth;
            mv.uv[0] = (k & 1) ? 1.0f : 0.0f;
            mv.uv[1] = (k & 2) ? 1.0f : 0.0f;
            for (int c = 0; c < 4; ++c) mv.col[c] = c < 3 ? 128 : 255;   // the plain colours of the picture
            mv.spare = 1.0f;
            verts.push_back(mv);
        }
        for (uint32_t t : {0u, 1u, 2u, 1u, 3u, 2u}) idx.push_back(base + t);
    }
    std::string err;
    if (!r.create_static_buffer(verts.data(), static_cast<uint32_t>(verts.size() * sizeof(ModelVertex)), BufferUsage::kVertex, vb_, err) ||
        !r.create_static_buffer(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(uint32_t)), BufferUsage::kIndex, ib_, err)) {
        log_info("race cones: %s", err.c_str());
        return;
    }
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;
    ModelDrawSpec spec;
    spec.screen = proj;
    spec.mv = modelxf::identity();
    spec.rot = modelxf::identity();
    spec.env = false;
    ModelDraw d;
    d.vb = vb_;
    d.ib = ib_;
    d.index_count = 6;
    d.blend = ModelBlend::kNormal;
    d.depth = ModelDepth::kTestOnly;
    d.cull = ModelCull::kNone;
    d.sampler = 1;
    const float mat[4] = {1, 1, 1, 1};
    fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 255.0f, false, 0.0f);
    d.ps.flags[0] = 1.0f;
    for (size_t i = 0; i < quads.size(); ++i) {
        d.tex = numbers_[quads[i].cone].tex;
        d.first_index = static_cast<uint32_t>(6 * i);
        pass.draws.push_back(d);
    }
}

}  // namespace race
