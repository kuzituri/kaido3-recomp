#include "scenes/race_hud.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/car_db.h"
#include "formats/tim2.h"
#include "formats/toc.h"
#include "scenes/mode_select_art.h"

namespace race {
namespace {

constexpr uint32_t kTocHud = 19190;
constexpr uint32_t kTocCountdown = 19191;
constexpr uint32_t kTocLabel = 19272;
constexpr uint32_t kTocHudMotion = 19077;
constexpr uint32_t kTocTachFace = 19122;
constexpr uint32_t kTocBoostFace = 19101;
constexpr int kSeqCountdown = 27;

constexpr int kPropSx = 4;
constexpr int kPropAlpha = 15;
constexpr int kLabelFont = 3;              // narrow font 19067
constexpr int kLabelBank = 3;
constexpr int kPitchSmall = 10;

constexpr int32_t kOfx = 27648, kOfyFb0 = 29184;
constexpr uint64_t kGsAlphaBlend = 0x44;

int32_t gs_q16(double v) { return static_cast<int32_t>(std::lround(v * 16.0)); }

bool load_tim2_tex(Renderer& r, const BuildToc& toc, const IFileSource& game, uint32_t id, GpuTexture& out, std::string& err) {
    std::vector<uint8_t> data;
    if (!toc.read_entry(game, id, data, err)) return false;
    std::vector<Tim2Picture> pics;
    if (!tim2_parse(data, pics, err) || pics.empty()) {
        if (err.empty()) err = "no TIM2 picture in TOC " + std::to_string(id);
        return false;
    }
    std::vector<uint8_t> rgba, alpha_raw;
    if (!tim2_decode_rgba(data, pics[0], rgba, err, &alpha_raw)) return false;
    // GsBatch blends with GS alpha (128 = 1.0x); replace 0..255 alpha with raw GS alpha.
    if (alpha_raw.size() * 4 == rgba.size()) {
        for (size_t i = 0; i < alpha_raw.size(); ++i) rgba[4 * i + 3] = alpha_raw[i];
    }
    return r.create_texture(pics[0].width, pics[0].height, rgba.data(), out, err);
}

void emit_needle(const GpuTexture& fb, std::vector<GsDraw>& out, double cx, double cy, double deg, double r_in,
                 double r_out, double half_w) {
    constexpr double kPi = 3.14159265358979323846;
    const double rad = deg * kPi / 180.0;
    const double dx = std::cos(rad), dy = std::sin(rad);
    const double nx = -dy * half_w, ny = dx * half_w;
    const double x0 = cx + dx * r_in, y0 = cy + dy * r_in;
    const double x1 = cx + dx * r_out, y1 = cy + dy * r_out;
    // Needle RGB (175, 61, 5) measured on oracle F4500; +0.5/-0.5 aligns to integer pixel coordinates.
    const double pts[4][2] = {
        {x0 + nx + 0.5, y0 + ny + 0.5},
        {x0 - nx + 0.5, y0 - ny + 0.5},
        {x1 + nx + 0.5, y1 + ny + 0.5},
        {x1 - nx + 0.5, y1 - ny + 0.5},
    };
    GsVtx v[4];
    for (int i = 0; i < 4; ++i) {
        v[i] = GsVtx{kOfx + gs_q16(pts[i][0] - 0.5), kOfyFb0 + gs_q16(pts[i][1] - 0.5), 0, 0, 175, 61, 5, 128};
    }
    for (int t = 0; t < 2; ++t) {
        GsDraw d;
        d.prim = 4;
        d.tme = false;
        d.abe = true;
        d.iip = false;
        d.alpha = kGsAlphaBlend;
        d.ofx = kOfx;
        d.ofy = kOfyFb0;
        d.target = &fb;
        d.verts = {v[t], v[t + 1], v[t + 2]};
        out.push_back(std::move(d));
    }
}

uint32_t gear_frame(int gear) {
    if (gear >= 1 && gear <= 8) return static_cast<uint32_t>(7 + gear);
    if (gear == 9) return 16;   // D
    if (gear < 0) return 18;    // R
    return 17;                  // N
}

}  // namespace

bool RaceHud::load(Renderer& r, const IFileSource& game, home::HomeArt& kit, std::string& err) {
    if (loaded_) return true;
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocHud, kTocCountdown, kTocLabel}) {
        if (kit.pk_.count(id) == 0) {
            std::vector<uint8_t> data;
            if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
                err = "race HUD package " + std::to_string(id) + ": " + err;
                return false;
            }
        }
    }
    {
        std::vector<uint8_t> mdata;
        if (!toc.read_entry(game, kTocHudMotion, mdata, err) || !modesel::parse_motion_bank(mdata, hud_seqs_)) {
            err = "race HUD motion bank " + std::to_string(kTocHudMotion) + ": " + err;
            return false;
        }
    }
    if (!load_tim2_tex(r, toc, game, kTocTachFace, tach_tex_, err)) return false;
    if (!load_tim2_tex(r, toc, game, kTocBoostFace, boost_tex_, err)) {
        r.release_texture(tach_tex_);
        return false;
    }
    car_model_ = static_cast<uint32_t>(kit.save_.car_model());
    if (!cardb::maker_id_of_car(game, car_model_, maker_id_, err)) {
        r.release_texture(tach_tex_);
        r.release_texture(boost_tex_);
        return false;
    }
    loaded_ = true;
    return true;
}

void RaceHud::unload(Renderer& r) {
    if (!loaded_) return;
    r.release_texture(tach_tex_);
    r.release_texture(boost_tex_);
    loaded_ = false;
}

void RaceHud::draw(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, std::vector<GsDraw>& out,
                   bool odd_field) const {
    if (!loaded_) return;
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;

    // 1. Shadows (group 6 of 19190: tach shadow at centre (552, 336), boost shadow at (456, 248)).
    kit.walk(cx, kTocHud, 6, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    // 2. Dial face textures (19122 tach 112x112 centred at (552, 336); 19101 boost 64x64 at (456, 248)).
    // Drawn as prim=6 GS sprites (tach before boost, oracle order); odd field shifts by -1.0 full-frame px.
    const int rgba_white[4] = {128, 128, 128, 128};
    const double dy_p6 = odd_field ? -1.0 : 0.0;
    const double uv_tach[4] = {0.0, 0.0, static_cast<double>(tach_tex_.w), static_cast<double>(tach_tex_.h)};
    const double uv_boost[4] = {0.0, 0.0, static_cast<double>(boost_tex_.w), static_cast<double>(boost_tex_.h)};
    kit.emit_quad(cx, false, &tach_tex_, 552.5 - 56.0, 336.5 - 56.0 + dy_p6, 552.5 + 56.0, 336.5 + 56.0 + dy_p6,
                  uv_tach, rgba_white);
    kit.emit_quad(cx, false, &boost_tex_, 456.5, 248.5 + dy_p6, 456.5 + boost_tex_.w, 248.5 + boost_tex_.h + dy_p6,
                  uv_boost, rgba_white);

    // 3. Needles (under the hub discs).
    emit_needle(fb, out, 488.0, 280.0, st.boost_deg, 4.0, 28.0, 1.25);
    emit_needle(fb, out, 552.0, 336.0, st.tach_deg, 12.0, 50.0, 1.4);

    // 4. Right gauge group 2 (19190): MT/AT, speed digits, gear, hubs (part 18 hidden at start).
    const int spd = std::clamp(st.speed_kmh, 0, 999);
    cx.ov[{kTocHud, 18}][kPropAlpha] = 0.0;
    cx.frame_ov[{kTocHud, 13}] = st.mt ? 20u : 19u;
    cx.frame_ov[{kTocHud, 14}] = 21u + static_cast<uint32_t>(spd / 100);
    cx.frame_ov[{kTocHud, 15}] = 21u + static_cast<uint32_t>((spd / 10) % 10);
    cx.frame_ov[{kTocHud, 16}] = 21u + static_cast<uint32_t>(spd % 10);
    cx.frame_ov[{kTocHud, 17}] = gear_frame(st.gear);
    kit.walk(cx, kTocHud, 2, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    // 5. TIRE / BRAKE label (19190 root part 39; hide other root groups, vertical gauge 40..44, and 37..38 bar overlays when full).
    for (uint32_t p = 30; p <= 36; ++p) cx.ov[{kTocHud, p}][kPropAlpha] = 0.0;
    for (uint32_t p = 40; p <= 44; ++p) cx.ov[{kTocHud, p}][kPropAlpha] = 0.0;
    if (st.tire_frac >= 1.0) cx.ov[{kTocHud, 38}][kPropAlpha] = 0.0;
    else cx.ov[{kTocHud, 38}][kPropSx] = 13.0 * std::clamp(st.tire_frac, 0.0, 1.0);
    if (st.brake_frac >= 1.0) cx.ov[{kTocHud, 37}][kPropAlpha] = 0.0;
    else cx.ov[{kTocHud, 37}][kPropSx] = 13.0 * std::clamp(st.brake_frac, 0.0, 1.0);
    kit.walk(cx, kTocHud, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    // 6. Top-left label (19272): car icon (prim=4) + TOC 19074 texts with narrow font 19067 (font 3, CLUT bank 3).
    cx.ey = 0.0;
    kit.walk(cx, kTocLabel, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    cx.ey = odd_field ? -0.5 : 0.5;
    auto draw_label = [&](uint32_t part, const std::vector<uint32_t>& codes) {
        std::vector<int> advs;
        for (uint32_t c : codes) advs.push_back(c < 100 ? kPitchSmall : 24);
        kit.line(cx, codes, advs, kit.box(kTocLabel, part), 24, 16, 0, kLabelFont, kLabelBank);
    };
    draw_label(1, kit.msg(maker_id_));
    draw_label(0, kit.msg(0x16u + car_model_));
    draw_label(2, kit.msg(0x142u + car_model_));
}

void RaceHud::draw_countdown(const home::HomeArt& kit, int64_t n, const GpuTexture& fb,
                             std::vector<GsDraw>& out) const {
    if (!loaded_ || n < 2) return;
    const auto sit = hud_seqs_.find(kSeqCountdown);
    if (sit == hud_seqs_.end()) return;
    const modesel::MotionSeq& sq = sit->second;
    const int64_t c_seq = n - 2;
    if (c_seq > static_cast<int64_t>(sq.length)) return;

    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;

    // Mode 10 (test run): words RUN / FOR / TRIAL on parts 9 / 10 / 11.
    cx.frame_ov[{kTocCountdown, 9}] = 30u;
    cx.frame_ov[{kTocCountdown, 10}] = 18u;
    cx.frame_ov[{kTocCountdown, 11}] = 31u;

    // ms counter (part 13 children 1..3): ".000" for n < 32, countdown for 32 <= n <= 210, hold ".016" from n = 211.
    if (n >= 32) {
        const int m = n <= 210 ? static_cast<int>((211 - n) % 60) : 1;
        constexpr uint32_t kScaleBits = 0x3E2AAB8Au;
        float k_scale = 0.0f;
        std::memcpy(&k_scale, &kScaleBits, 4);
        float v = static_cast<float>(m) * k_scale;
        const int d1 = static_cast<int>(v);
        v = (v - static_cast<float>(d1)) * 10.0f;
        const int d2 = static_cast<int>(v);
        const int d3 = static_cast<int>((v - static_cast<float>(d2)) * 10.0f);
        cx.frame_ov[{kTocCountdown, 1}] = 6u + static_cast<uint32_t>(d1);
        cx.frame_ov[{kTocCountdown, 2}] = 6u + static_cast<uint32_t>(d2);
        cx.frame_ov[{kTocCountdown, 3}] = 6u + static_cast<uint32_t>(d3);
    }

    for (const modesel::MotionTrack& tr : sq.tracks) {
        auto& node = cx.ov[{kTocCountdown, tr.obj}];
        auto nit = node.find(static_cast<int>(tr.prop));
        const double cur = nit != node.end() ? nit->second
                                             : kit.node_default(kTocCountdown, tr.obj, static_cast<int>(tr.prop));
        double val = sq.value_bezier(tr.obj, tr.prop, c_seq, cur);
        if (tr.prop == 23) val = std::floor(val);
        else if (tr.prop == 15) val = std::clamp(val, 0.0, 1.0);
        node[static_cast<int>(tr.prop)] = val;
    }

    kit.walk(cx, kTocCountdown, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

}  // namespace race
