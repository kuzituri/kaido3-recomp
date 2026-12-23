#include "scenes/prize_model.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace garage {
namespace {

constexpr uint32_t kTocFirst = 18821;
constexpr double kPi = 3.14159265358979323846;
constexpr float kTurn = 0.004363323f;          // rad per frame, after the camera has stopped (FUN_00362270)
constexpr float kAspect = 0.9125f;
// Lights of the ELF table 0x3CAA30: directions of the light, brightness, ambient.
constexpr float kLight[3][3] = {{-20, -20, -20}, {20, 0, 10}, {0, 0, 10}};
constexpr float kBright[3] = {1.0f, 0.5f, 0.5f};
constexpr float kAmbient = 0.4f;

struct V3 {
    double x, y, z;
};
V3 sub(const V3& a, const V3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 norm(const V3& a) {
    const double l = std::sqrt(dot(a, a));
    return l > 0.0 ? V3{a.x / l, a.y / l, a.z / l} : a;
}

// The up vector (0, 1, 0), turned about X, Y and Z (FUN_00154000).
V3 up_vector(double ax, double ay, double az) {
    const double r = kPi / 180.0;
    const V3 a{0.0, std::cos(ax * r), std::sin(ax * r)};
    const V3 b{a.z * std::sin(ay * r), a.y, a.z * std::cos(ay * r)};
    return {b.x * std::cos(az * r) - b.y * std::sin(az * r), b.x * std::sin(az * r) + b.y * std::cos(az * r), b.z};
}

}  // namespace

bool PrizeModel::load(Renderer& r, const IFileSource& game, int n, std::string& err) {
    if (n == loaded_) return true;
    release(r);
    BuildToc toc;
    std::vector<uint8_t> d;
    modelpkg::Package pkg;
    if (!toc.load(game, err) || !toc.read_entry(game, kTocFirst + static_cast<uint32_t>(n), d, err) || !modelpkg::parse_package(d, pkg, err)) return false;
    // Path: number of frames, offsets of the channels, one key {frame, value, tangents} for every frame.
    if (pkg.chunks.size() < 3) {
        err = "the prize has no camera path";
        return false;
    }
    const auto u32 = [&](size_t at) {
        uint32_t v = 0;
        if (at + 4 <= d.size()) std::memcpy(&v, &d[at], 4);
        return v;
    };
    const auto f32 = [&](size_t at) {
        const uint32_t v = u32(at);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    };
    const size_t base = pkg.chunks[2].offset;
    const uint32_t frames = u32(base);
    if (frames == 0 || frames > 10000) {
        err = "bad camera path";
        return false;
    }
    path_.assign(frames, {});
    for (uint32_t c = 0; c < kChannels; ++c) {
        const size_t keys = base + u32(base + 4 + 4 * c);
        for (uint32_t f = 0; f < frames; ++f) path_[f][c] = f32(keys + 16 * f + 4);
    }
    if (!model_.build(r, pkg, 0.0f, carmat::PaintTable{}, carmat::Runtime{}, err)) {
        release(r);
        return false;
    }
    loaded_ = n;
    return true;
}

void PrizeModel::release(Renderer& r) {
    model_.release(r);
    path_.clear();
    pass_.draws.clear();
    loaded_ = -1;
}

void PrizeModel::emit(GsBatch& gs, const GpuTexture& color, const GpuTexture& depth, int64_t frame) {
    if (loaded_ < 0) return;
    const int64_t last = static_cast<int64_t>(path_.size());
    const std::array<float, kChannels>& k = path_[static_cast<size_t>(std::clamp<int64_t>(frame, 1, last) - 1)];
    const V3 eye{k[4], k[5], k[6]}, target{k[7], k[8], k[9]};
    const V3 f = norm(sub(target, eye));
    const V3 right = norm(cross(f, up_vector(k[1], k[2], k[3])));
    const V3 down = cross(f, right);
    modelxf::Mat4 view = modelxf::identity();
    const V3 axes[3] = {right, down, f};
    for (int c = 0; c < 3; ++c) {
        view.m[0][c] = static_cast<float>(axes[c].x);
        view.m[1][c] = static_cast<float>(axes[c].y);
        view.m[2][c] = static_cast<float>(axes[c].z);
        view.m[3][c] = static_cast<float>(-dot(eye, axes[c]));
    }
    modelxf::Mat4 proj = modelxf::projection(modelxf::kZsUpright, modelxf::kZoUpright);
    proj.m[0][0] = static_cast<float>(modelxf::kTargetW / 2.0 / std::tan(k[0] * kPi / 360.0));
    proj.m[1][1] = kAspect * proj.m[0][0];

    ModelDrawSpec::RaceLight light;
    for (int i = 0; i < 3; ++i) {
        const V3 to = norm({-kLight[i][0], -kLight[i][1], -kLight[i][2]});
        light.dir[i][0] = static_cast<float>(to.x);
        light.dir[i][1] = static_cast<float>(to.y);
        light.dir[i][2] = static_cast<float>(to.z);
        light.col[i] = kBright[i];
    }
    light.amb = kAmbient;

    ModelDrawSpec spec;
    spec.rot = modelxf::ry(-kTurn * static_cast<float>(std::max<int64_t>(frame - last, 0)));
    spec.mv = modelxf::mul(spec.rot, view);
    spec.screen = modelxf::mul(spec.mv, proj);
    spec.race_light = &light;
    TextureBanks banks;
    banks.bank[0] = &model_;
    pass_.color = &color;
    pass_.depth = &depth;
    pass_.clear_color = false;
    pass_.clear_depth = true;
    pass_.draws.clear();
    for (const bool alpha : {false, true})
        for (ModelGpu::SubDraw s : model_.subs()) {
            if (s.mat.alpha_stage != alpha) continue;
            s.mat.qw56 = s.mat.disc_qw56;   // most of the prizes take no ambient light
            model_.append(pass_, spec, s, banks);
        }
    gs.add_model(pass_);
}

}  // namespace garage
