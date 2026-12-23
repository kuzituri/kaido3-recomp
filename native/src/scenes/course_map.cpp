#include "scenes/course_map.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/car_db.h"

namespace garage {
namespace {

// Tables of the ELF: TOC number of every map, order of the road's parts by kind of course, colours, camera.
constexpr uint32_t kTocNumbers = 0x3CAF50, kColours = 0x3DF1E0, kStartCamera = 0x3CAEC0;
constexpr uint32_t kOrderLong = 0x3CAFB0, kOrderShort = 0x3CB090, kOrderHokkaido = 0x3CB0B0;
constexpr int kMapHokkaido = 11, kMapFirstShort = 13;
// Number of the map of a course of the list (FUN_0022A0C0).
constexpr int kMapOfList[] = {1, 9, 0, 4, 10, 3, 12, 2, 6, 5, 11, 20, 13, 14, 15, 16, 18, 19, 17};
constexpr float kAspect = 0.9125f;
constexpr double kPi = 3.14159265358979323846, kFov = 45.0;
constexpr uint64_t kTestColourOnly = 0x31001;   // no depth: the drawing order decides
constexpr int kColourCount = 27;                // see colour()

uint32_t u32(const std::vector<uint8_t>& d, size_t at) {
    uint32_t v = 0;
    if (at + 4 <= d.size()) std::memcpy(&v, &d[at], 4);
    return v;
}

void sub(const double a[3], const double b[3], double o[3]) {
    for (int i = 0; i < 3; ++i) o[i] = a[i] - b[i];
}
void cross(const double a[3], const double b[3], double o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}
double dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void norm(double a[3]) {
    const double l = std::sqrt(dot(a, a));
    if (l > 0.0) for (int i = 0; i < 3; ++i) a[i] /= l;
}

}  // namespace

int CourseMap::map_of(int list) { return kMapOfList[list]; }

bool CourseMap::load(Renderer& r, const IFileSource& game, int list, std::string& err) {
    if (list == loaded_) return true;
    release(r);
    if (list < 0 || list >= static_cast<int>(std::size(kMapOfList))) {
        err = "no such course";
        return false;
    }
    const int map = kMapOfList[list];
    const auto word = [&](uint32_t va, uint32_t& v) {
        uint8_t b[4];
        if (!cardb::elf_read(game, va, b, 4, err)) return false;
        std::memcpy(&v, b, 4);
        return true;
    };
    uint32_t entry = 0;
    if (!word(kTocNumbers + 4 * static_cast<uint32_t>(map), entry)) return false;
    for (uint32_t i = 0; i < colours_.size(); ++i)
        if (!word(kColours + 4 * i, colours_[i])) return false;
    road_.clear();
    const uint32_t order = map == kMapHokkaido ? kOrderHokkaido : map >= kMapFirstShort ? kOrderShort : kOrderLong;
    for (uint32_t i = 0; i < 64; ++i) {
        uint32_t s = 0, c = 0;
        if (!word(order + 8 * i, s) || !word(order + 8 * i + 4, c)) return false;
        if (static_cast<int32_t>(s) < 0) break;
        road_.push_back({static_cast<int>(s), static_cast<int>(c)});
    }

    BuildToc toc;
    std::vector<uint8_t> d;
    if (!toc.load(game, err) || !toc.read_entry(game, entry, d, err)) return false;
    if (u32(d, 0) < 6) {
        err = "bad course map";
        return false;
    }
    for (size_t k = 0; k < model_.size(); ++k) {
        modelpkg::Package pkg;
        if (!modelpkg::parse_model_chunk(d, k, pkg, err) || !model_[k].build(r, pkg, 0.0f, carmat::PaintTable{}, carmat::Runtime{}, err)) {
            release(r);
            return false;
        }
    }
    // Two quadwords per place; the numbers in front of them say where they begin.
    const auto places = [&](size_t chunk, std::vector<Camera>& out) {
        const size_t base = u32(d, 4 + 4 * chunk);
        const uint32_t heads = u32(d, base), n = u32(d, base + 4);
        const size_t at = base + 16 + 16 * static_cast<size_t>(heads);
        if (heads > 64 || n > 64 || at + 32 * static_cast<size_t>(n) > d.size()) return false;
        for (uint32_t i = 0; i < n; ++i) {
            Camera c;
            for (int j = 0; j < 3; ++j) {
                float f[2];
                std::memcpy(&f[0], &d[at + 32 * i + 4 * static_cast<size_t>(j)], 4);
                std::memcpy(&f[1], &d[at + 32 * i + 16 + 4 * static_cast<size_t>(j)], 4);
                c.eye.p[j] = f[0];
                c.target.p[j] = f[1];
            }
            out.push_back(c);
        }
        return n > 0;
    };
    std::vector<Camera> marks;
    if (!places(4, cameras_) || !places(5, marks)) {
        err = "bad course map";
        release(r);
        return false;
    }
    for (const Camera& m : marks) marks_.push_back(m.eye);
    loaded_ = list;
    return true;
}

void CourseMap::release(Renderer& r) {
    for (ModelGpu& m : model_) m.release(r);
    cameras_.clear();
    marks_.clear();
    pass_.draws.clear();
    loaded_ = -1;
}

CourseMap::Camera CourseMap::camera(const View& v, int64_t L) const {
    Camera at;   // looks straight down until the first move
    at.eye.p[1] = 40.0;
    for (size_t i = 0; i < v.moves.size(); ++i) {
        const Move& m = v.moves[i];
        const int64_t end = i + 1 < v.moves.size() ? std::min(L, v.moves[i + 1].at) : L;
        const double t = std::clamp(static_cast<double>(end - m.at) / kMoveLen, 0.0, 1.0);
        const Camera& to = cameras_[std::min(static_cast<size_t>(std::max(m.section, 0)), cameras_.size() - 1)];
        for (int j = 0; j < 3; ++j) {
            at.eye.p[j] += (to.eye.p[j] - at.eye.p[j]) * t;
            at.target.p[j] += (to.target.p[j] - at.target.p[j]) * t;
        }
    }
    return at;
}

// FUN_0036B060 and FUN_0036B770.
void CourseMap::emit(GsBatch& gs, const GpuTexture& color, const GpuTexture& depth, const View& v, int64_t L) {
    if (loaded_ < 0) return;
    const Camera cam = camera(v, L);
    const double up[3] = {0.0, 0.0, -1.0};
    double f[3], right[3], down[3];
    sub(cam.target.p, cam.eye.p, f);
    norm(f);
    cross(f, up, right);
    norm(right);
    cross(f, right, down);
    modelxf::Mat4 view = modelxf::identity();
    const double* axes[3] = {right, down, f};
    for (int c = 0; c < 3; ++c) {
        for (int i = 0; i < 3; ++i) view.m[i][c] = static_cast<float>(axes[c][i]);
        view.m[3][c] = static_cast<float>(-dot(cam.eye.p, axes[c]));
    }
    modelxf::Mat4 proj = modelxf::projection(modelxf::kZsUpright, modelxf::kZoUpright);
    proj.m[0][0] = static_cast<float>(modelxf::kTargetW / 2.0 / std::tan(kFov * kPi / 360.0));
    proj.m[1][1] = kAspect * proj.m[0][0];

    // Colours: 0 = start and goal, 1..9 = road by section, 10..18 = its CA areas on the CA tab, 19..25 = the known CA areas of sections 1..7,
    // 26 = the colour of the known ones.
    const int lo = std::max(std::min(v.start, v.goal), 0), hi = std::max(v.start, v.goal);
    std::array<uint32_t, kColourCount> colour{};
    colour[0] = colours_[1];
    colour[26] = colours_[4];
    for (int i = 0; i < 9; ++i) {
        const size_t s = static_cast<size_t>(i);
        const bool in = i >= lo && i < hi;
        colour[1 + s] = in ? colours_[2] : colours_[0];
        colour[10 + s] = in ? (v.ca ? colours_[3] : colours_[2]) : colours_[0];
        if (i >= 1 && i < 8) colour[18 + s] = !in ? colours_[0] : (v.ca_open >> i & 1u) != 0 ? colours_[4] : colours_[2];
    }

    pass_.color = &color;
    pass_.depth = &depth;
    pass_.clear_color = pass_.clear_depth = true;
    pass_.draws.clear();
    TextureBanks banks;
    const auto draw = [&](const ModelGpu& m, const std::vector<Entry>& order, const double at[3]) {
        ModelDrawSpec spec;
        spec.rot = modelxf::identity();
        if (at != nullptr)
            for (int i = 0; i < 3; ++i) spec.rot.m[3][i] = static_cast<float>(at[i]);
        spec.mv = modelxf::mul(spec.rot, view);
        spec.screen = modelxf::mul(spec.mv, proj);
        for (const Entry& e : order)
            for (ModelGpu::SubDraw s : m.subs()) {
                if (static_cast<int>(s.sub) != e.sub) continue;
                s.mat.test_reg = kTestColourOnly;
                if (e.colour >= 0 && e.colour < kColourCount)
                    for (int k = 0; k < 3; ++k) s.mat.qw54[k] = static_cast<float>(colour[static_cast<size_t>(e.colour)] >> (16 - 8 * k) & 0xFF) / 255.0f;
                const size_t n = pass_.draws.size();
                m.append(pass_, spec, s, banks);
                if ((s.mat.prim & 0x40) != 0 && (s.mat.alpha_reg & 0xFF) == 0x42) {   // soft shadow
                    for (size_t i = n; i < pass_.draws.size(); ++i) {
                        pass_.draws[i].blend = ModelBlend::kSubtract;
                        pass_.draws[i].ps.flags[2] = 2.0f;
                    }
                }
            }
    };
    draw(model_[kGround], {{0, -1}}, nullptr);
    draw(model_[kRoad], road_, nullptr);
    const std::vector<Entry> mark = {{1, -1}, {0, -1}};
    if (v.start >= 0 && v.start < static_cast<int>(marks_.size())) draw(model_[kStart], mark, marks_[static_cast<size_t>(v.start)].p);
    if (v.goal >= 0 && v.goal < static_cast<int>(marks_.size())) draw(model_[kGoal], mark, marks_[static_cast<size_t>(v.goal)].p);
    draw(model_[kGround], {{1, -1}}, nullptr);   // the shadow is translucent, so it comes behind everything that is not
    gs.add_model(pass_);
}

}  // namespace garage
