#include "scenes/mode_select_art.h"
#include "scenes/net_panel.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "platform/log.h"
#include "render/renderer.h"
#include "ui/gs_memory.h"

namespace modesel {
namespace {

// ------------------------------------------------------------------ constants (modesel_scene.py)
constexpr uint32_t kPkgBackdrop = 19298, kPkgIcons = 19299, kPkgHelp = 19241, kPkgMenu = 19300;
constexpr uint32_t kTocMotion = 19297, kTocAtlas = 19072, kTocWidths = 19073, kTocMessages = 19075;
constexpr int kSeqBlink = 0, kSeqBackdrop = 1, kSeqShine = 2, kSeqCarFade = 3, kSeqIcons = 4, kSeqLabel = 12;
constexpr int kSeqOpen = 5, kSeqClose = 6, kSeqPop = 7;          // 19300 open / close, 19299 icon bar pop-out
constexpr uint32_t kMenuGold0 = 12;                              // 19300 parts 12..14: gold highlight of rows 0..2
constexpr uint32_t kMenuText0 = 0;                               // 19300 parts 0..2: item text boxes
constexpr int kMenuRows = 3;
constexpr uint32_t kMenuLastRow = 26;                            // the plate of row 2
constexpr int64_t kSubMsg0 = 1886;                               // CONTINUE message index (19075) = 2595 - 709
constexpr double kDisabledAlpha = 0.3;                           // FUN_002217C0: rows whose enable bit is clear
constexpr int64_t kBlinkPeriodSub = 31;
constexpr int64_t kAppear = 61;          // c at which the highlight blink, label text and front car art start
constexpr int64_t kBlinkPeriod = 31;     // sequence 0 length 30 + 1
constexpr uint32_t kArtFront = 19, kArtBack = 18, kArtPic0 = 12;
constexpr uint32_t kHighlight0 = 8;      // highlight sprites 8..13 of 19299
constexpr uint32_t kVsObj = 5;           // icon 3 (VS) picture object: 2 + 3
constexpr double kVsAlpha = 0.3;
constexpr int64_t kLabelMsg0 = 1880;     // message of the label of icon 0 (19075)
constexpr int kFadeInLen = 20;
constexpr int kTextBoxObj = 20;          // text box of the label (other part 20 of 19299)
constexpr double kTextDy = 0.0;          // glyph cell top = text box y
constexpr int kLayerFb0Min = 0xC;        // layer >= 0xC: full-resolution backdrop stage

// property ids (node setter table): 2 x, 3 y, 7 wipe, 12 / 13 scale, 15 alpha, 23 CLUT bank select
constexpr int kPropX = 2, kPropY = 3, kPropWipe = 7, kPropSx = 12, kPropSy = 13, kPropAlpha = 15, kPropBank = 23;
constexpr double kWipeStart = 448.0;

// GS geometry of the fb0 stage (compose_load2 / kaido_ui_scene)
constexpr int32_t kOfx = 27648, kOfyFb0 = 29184;
constexpr int kFbW = 640, kFbH = 448;
constexpr uint32_t kTestGlyph = 0x3000D;  // ATE, ATST GREATER, AREF 0 (drops A == 0)

int a128(double alpha) { return static_cast<int>(alpha * 128.0 + 0.5); }

uint32_t u32_at(const std::vector<uint8_t>& d, size_t p) {
    uint32_t x = 0;
    std::memcpy(&x, &d[p], 4);
    return x;
}
float f32_at(const std::vector<uint8_t>& d, size_t p) {
    float f = 0;
    std::memcpy(&f, &d[p], 4);
    return f;
}

// Port of kaido_ui_scene.swizzle_csm1.
uint32_t swizzle_csm1(uint32_t i) { return (i & ~0x18u) | ((i & 0x08u) << 1) | ((i & 0x10u) >> 1); }

uint32_t pow2_units(int w) {
    uint32_t n = 1;
    while (n * 64 < static_cast<uint32_t>(w)) n <<= 1;
    return std::max<uint32_t>(n, 2);
}

// Port of kaido_ui_scene.picture_tex(): RGBA8 of picture `pic` with CLUT bank `bank` (already clamped), with the
// padded-stride and GS block-swizzle handling of the reference (commit 7e93ca4).
bool decode_picture(const UiPackage& pk, const UiPicture& pic, int bank, std::vector<uint8_t>& rgba) {
    const auto& d = pk.data;
    const int W = pic.width, H = pic.height;
    const bool t4 = pic.psm == 0x14;
    const size_t need = t4 ? static_cast<size_t>(W) / 2 : static_cast<size_t>(W);
    const size_t img = pic.img_size;
    // Rows are tightly packed; the image block is padded at its END to the upload granule (19241 pic 3, the CANCEL
    // bitmap: 88x16 PSMT4 = 704 B in a 768 B block). The old "padded stride = img / H" rule sheared that bitmap.
    // Same rule as kaido_ui_scene.picture_tex (Python).
    const size_t stride = need;
    if (pic.img_off + img > d.size() || pic.clut_off + (t4 ? 64u : 1024u) * (bank + 1) > d.size()) return false;
    const uint8_t* raw = d.data() + pic.img_off;
    std::vector<uint8_t> idx(static_cast<size_t>(W) * H, 0);
    uint8_t pal[256][4] = {};
    if (t4) {
        if (pic.swizzled) {
            const uint32_t tbw = pow2_units(W);
            GsMemory vr;
            vr.host_write(0, tbw / 2, 2, W / 2, H / 2, raw);
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) idx[size_t(y) * W + x] = vr.read_t4(0, tbw, x, y);
        } else {
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    const uint8_t byte = raw[size_t(y) * stride + x / 2];
                    idx[size_t(y) * W + x] = (x & 1) ? (byte >> 4) : (byte & 15);
                }
            }
        }
        for (int e = 0; e < 16; ++e) std::memcpy(pal[e], &d[pic.clut_off + 64 * size_t(bank) + 4 * e], 4);
    } else {
        if (pic.swizzled) {
            const uint32_t tbw = pow2_units(W);
            GsMemory vr;
            vr.host_write(0, tbw / 2, 0, W / 2, H / 2, raw);
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) idx[size_t(y) * W + x] = vr.read_t8(0, tbw, x, y);
        } else {
            for (int y = 0; y < H; ++y)
                std::memcpy(&idx[size_t(y) * W], raw + size_t(y) * stride, static_cast<size_t>(W));
        }
        for (uint32_t e = 0; e < 256; ++e)
            std::memcpy(pal[e], &d[pic.clut_off + 1024 * size_t(bank) + 4 * swizzle_csm1(e)], 4);
    }
    rgba.resize(static_cast<size_t>(W) * H * 4);
    for (size_t k = 0; k < idx.size(); ++k) std::memcpy(&rgba[k * 4], pal[idx[k]], 4);
    return true;
}

// Font atlas (TOC 19072): bare TIM2, its picture header at 0x10, linear PSMT4 (low nibble first), CLUT bank 0.
bool decode_atlas(const std::vector<uint8_t>& d, std::vector<uint8_t>& idx, int& w, int& h, uint32_t* pal16) {
    if (d.size() < 0x30 || std::memcmp(d.data(), "TIM2", 4) != 0) return false;
    const size_t pos = 0x10;
    const uint32_t img_size = u32_at(d, pos + 8);
    const uint16_t hdr = static_cast<uint16_t>(d[pos + 12] | (d[pos + 13] << 8));
    w = d[pos + 20] | (d[pos + 21] << 8);
    h = d[pos + 22] | (d[pos + 23] << 8);
    const size_t img_off = pos + hdr, clut_off = img_off + img_size;
    if (w <= 0 || h <= 0 || img_off + img_size > d.size() || clut_off + 64 > d.size()) return false;
    idx.assign(static_cast<size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const uint8_t byte = d[img_off + size_t(y) * (w / 2) + x / 2];
            idx[size_t(y) * w + x] = (x & 1) ? (byte >> 4) : (byte & 15);
        }
    }
    std::memcpy(pal16, &d[clut_off], 64);
    return true;
}

}  // namespace

// ------------------------------------------------------------------ motion bank
const MotionTrack* MotionSeq::find(uint32_t obj, uint32_t prop) const {
    for (const MotionTrack& t : tracks)
        if (t.obj == obj && t.prop == prop) return &t;
    return nullptr;
}

double MotionSeq::value(uint32_t obj, uint32_t prop, int64_t c, double current) const {
    const MotionTrack* t = find(obj, prop);
    if (!t || t->keys.empty()) return current;
    const auto& keys = t->keys;
    if (c < keys.front().t) return current;
    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        const int64_t t0 = keys[i].t, t1 = keys[i + 1].t;
        const double v0 = keys[i].v, v1 = keys[i + 1].v;
        const uint32_t ty = keys[i].type;
        if (c < t1) {
            if (ty == 2 || t1 == t0) return v0;
            const double u = static_cast<double>(c - t0) / static_cast<double>(t1 - t0);
            if (ty == 0) return v0 + (v1 - v0) * u;
            return v0 + (v1 - v0) * (u * u * (3.0 - 2.0 * u));
        }
    }
    return keys.back().v;
}

double MotionSeq::value_bezier(uint32_t obj, uint32_t prop, int64_t c, double current) const {
    const MotionTrack* t = find(obj, prop);
    if (!t || t->keys.empty()) return current;
    const auto& keys = t->keys;
    if (c < 0) return current;
    MotionKey prev{0, current, 0, 0.0, keys.front().tout};
    if (keys.front().t == 0) prev = keys.front();
    for (const MotionKey& k : keys) {
        if (k.t <= c) {
            prev = k;
        } else {
            if (k.type == 2 || k.t == prev.t) return prev.v;
            const double v0 = prev.v, v1 = k.v;
            if (std::abs(v0 - v1) <= 1e-5) return v0;
            if (k.type == 0) {
                return static_cast<double>(c - prev.t) * ((v1 - v0) / static_cast<double>(k.t - prev.t)) + v0;
            }
            const double dt = static_cast<double>(k.t - prev.t) / 300.0;
            const double p1 = v0 + dt * std::tan(-prev.tout * 0.5);
            const double p2 = v1 + dt * std::tan(k.tin);
            const double u = static_cast<double>(c - prev.t) / static_cast<double>(k.t - prev.t);
            const double w = 1.0 - u;
            return v1 * u * u * u + 3.0 * p2 * u * u * w + 3.0 * p1 * u * w * w + v0 * w * w * w;
        }
    }
    return keys.back().v;
}

bool parse_motion_bank(const std::vector<uint8_t>& motion, std::map<int, MotionSeq>& out) {
    // Motion bank: u32 count, u32 offset[count + 1], sequences at (count + 1) * 4 + offset[i].
    if (motion.size() < 4) return false;
    const uint32_t count = u32_at(motion, 0);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t o = (count + 1) * 4 + u32_at(motion, 4 + 4 * size_t(i));
        MotionSeq s;
        s.length = u32_at(motion, o + 4);
        const uint32_t n = u32_at(motion, o + 8);
        for (uint32_t k = 0; k < n; ++k) {
            const size_t kp = o + 12 + 32 * size_t(k);
            const uint32_t obj = u32_at(motion, kp), prop = u32_at(motion, kp + 4), typ = u32_at(motion, kp + 8);
            const int64_t t = static_cast<int64_t>(u32_at(motion, kp + 12));
            const double val = f32_at(motion, kp + 16);
            const double tin = f32_at(motion, kp + 20);
            const double tout = f32_at(motion, kp + 24);
            MotionTrack* track = nullptr;
            for (MotionTrack& tr : s.tracks)
                if (tr.obj == obj && tr.prop == prop) track = &tr;
            if (!track) {
                s.tracks.push_back(MotionTrack{obj, prop, {}});
                track = &s.tracks.back();
            }
            track->keys.push_back(MotionKey{t, val, typ, tin, tout});
        }
        for (MotionTrack& tr : s.tracks)
            std::stable_sort(tr.keys.begin(), tr.keys.end(),
                             [](const MotionKey& a, const MotionKey& b) { return a.t < b.t; });
        out.emplace(static_cast<int>(i), std::move(s));
    }
    return true;
}

bool decode_picture_rgba(const UiPackage& pk, const UiPicture& pic, int bank, std::vector<uint8_t>& rgba) {
    return decode_picture(pk, pic, bank, rgba);
}

// ------------------------------------------------------------------ assets
bool ModeSelectArt::load(Renderer& r, const IFileSource& game, std::string& err) {
    const std::vector<uint8_t> icon = versus::NetPanel::icon();
    if (!r.create_texture(versus::NetPanel::kIconSize, versus::NetPanel::kIconSize, icon.data(), net_icon_, err)) return false;
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    std::vector<uint8_t> data;
    if (!toc.read_entry(game, 19298, data, err) || !backdrop_.parse(std::move(data), err)) {
        err = "mode select backdrop (TOC 19298): " + err;
        return false;
    }
    data.clear();
    if (!toc.read_entry(game, 19299, data, err) || !icons_.parse(std::move(data), err)) {
        err = "mode select icons (TOC 19299): " + err;
        return false;
    }
    data.clear();
    if (!toc.read_entry(game, 19241, data, err) || !help_.parse(std::move(data), err)) {
        err = "mode select help bar (TOC 19241): " + err;
        return false;
    }
    data.clear();
    if (!toc.read_entry(game, kPkgMenu, data, err) || !menu_.parse(std::move(data), err)) {
        err = "mode select sub menu (TOC 19300): " + err;
        return false;
    }
    data.clear();
    if (!toc.read_entry(game, kTocMotion, motion_, err)) {
        err = "mode select motion bank (TOC 19297): " + err;
        return false;
    }
    parse_motion_bank(motion_, seqs_);

    data.clear();
    if (!toc.read_entry(game, kTocWidths, data, err)) {
        err = "mode select glyph widths (TOC 19073): " + err;
        return false;
    }
    widths_.resize(data.size() / 2);
    for (size_t i = 0; i < widths_.size(); ++i) widths_[i] = static_cast<uint16_t>(data[2 * i] | (data[2 * i + 1] << 8));

    data.clear();
    if (!toc.read_entry(game, kTocMessages, data, err) || !msgs_.load(data, err)) {
        err = "mode select messages (TOC 19075): " + err;
        return false;
    }

    data.clear();
    if (!toc.read_entry(game, kTocAtlas, data, err) || !decode_atlas(data, atlas_idx_, atlas_w_, atlas_h_, atlas_pal_)) {
        err = "mode select font atlas (TOC 19072): " + err;
        return false;
    }
    r_ = &r;
    return true;
}

void ModeSelectArt::unload(Renderer& r) {
    for (auto& e : pic_tex_) r.release_texture(e.second);
    for (auto& e : glyph_tex_) r.release_texture(e.second);
    r.release_texture(net_icon_);
    pic_tex_.clear();
    glyph_tex_.clear();
    r_ = nullptr;
}

const UiPackage& ModeSelectArt::pkg(int pkid) const {
    if (pkid == static_cast<int>(kPkgBackdrop)) return backdrop_;
    if (pkid == static_cast<int>(kPkgIcons)) return icons_;
    if (pkid == static_cast<int>(kPkgMenu)) return menu_;
    return help_;
}

const GpuTexture* ModeSelectArt::picture_texture(int pkid, uint32_t pic, int bank) const {
    const auto key = std::make_tuple(pkid, pic, bank);
    auto it = pic_tex_.find(key);
    if (it != pic_tex_.end()) return &it->second;
    const UiPackage& pk = pkg(pkid);
    const UiPicture& p = pk.pictures[pic];
    std::vector<uint8_t> rgba;
    GpuTexture tex;
    std::string err;
    if (!decode_picture(pk, p, std::min(bank, p.banks - 1), rgba) || !r_->create_texture(p.width, p.height, rgba.data(), tex, err)) {
        log_error("mode select: picture %u of %d not decoded (%s)", pic, pkid, err.c_str());
        const uint8_t zero[4] = {0, 0, 0, 0};
        r_->create_texture(1, 1, zero, tex, err);
    }
    return &(pic_tex_[key] = tex);
}

const GpuTexture* ModeSelectArt::glyph_texture(uint32_t code) const {
    auto it = glyph_tex_.find(code);
    if (it != glyph_tex_.end()) return &it->second;
    // Cell (code / 16, code % 16) of the atlas: 32 x 16 pixels, CLUT bank 0.
    const int cy = static_cast<int>(code / 16), cx = static_cast<int>(code % 16);
    std::vector<uint8_t> rgba(32 * 16 * 4, 0);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 32; ++x) {
            const size_t src = size_t(cy * 16 + y) * atlas_w_ + size_t(cx * 32 + x);
            if (src >= atlas_idx_.size()) continue;
            std::memcpy(&rgba[(size_t(y) * 32 + x) * 4], &atlas_pal_[atlas_idx_[src] & 15], 4);
        }
    }
    GpuTexture tex;
    std::string err;
    if (!r_->create_texture(32, 16, rgba.data(), tex, err)) log_error("mode select: glyph %u (%s)", code, err.c_str());
    return &(glyph_tex_[code] = tex);
}

// ------------------------------------------------------------------ overrides (modesel_scene.overrides)
struct ModeSelectArt::Ctx {
    int64_t L = 0;      // reference label drawn
    int64_t c = 0;      // select counter c = L - L0
    int cursor = 0;     // cursor_at(L)
    const Move* mv = nullptr;  // last_move(L)
    const SubView* sub = nullptr;  // sub menu phase of L
    uint32_t front = 0, back = 0;  // car art pictures
    std::map<std::pair<int, uint32_t>, std::map<int, double>> ov;
    const GpuTexture* fb = nullptr;
    std::vector<GsDraw>* out = nullptr;
    const Timeline* tl = nullptr;
};

double ModeSelectArt::node_default(int pkid, uint32_t obj, int prop) const {
    const UiPackage& pk = pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(obj, type, idx);
    if (type == 0) {
        const UiSprite& s = pk.sprites[idx];
        switch (prop) {
        case kPropX: return s.x;
        case kPropY: return s.y;
        case kPropSx: return s.sx;
        case kPropSy: return s.sy;
        case kPropAlpha: return s.alpha;
        case kPropBank: return static_cast<double>(s.clut_sel);
        default: return 0.0;
        }
    }
    if (type == 1) {
        const UiGroup& g = pk.groups[idx];
        switch (prop) {
        case kPropX: return g.x;
        case kPropY: return g.y;
        case kPropSx: return g.sx;
        case kPropSy: return g.sy;
        case kPropAlpha: return g.alpha;
        default: return 0.0;
        }
    }
    if (type == 2) {
        const size_t off = pk.shapes[idx];
        switch (prop) {
        case kPropX: return f32_at(pk.data, off + 8);
        case kPropY: return f32_at(pk.data, off + 12);
        case kPropAlpha: return f32_at(pk.data, off + 0x3C);
        default: return 0.0;
        }
    }
    // other nodes have no position: getattr defaults of modesel_scene (scale 1, alpha 1)
    switch (prop) {
    case kPropSx:
    case kPropSy:
    case kPropAlpha: return 1.0;
    default: return 0.0;
    }
}

// modesel_scene._play: each track of the sequence sets its property to the value at counter cc.
void ModeSelectArt::play_seq(Ctx& cx, int pkid, int seq_id, int64_t cc, bool loop) const {
    const MotionSeq& sq = seq(seq_id);
    if (loop) cc %= static_cast<int64_t>(sq.length) + 1;  // the counter restarts one step after the last
    for (const MotionTrack& tr : sq.tracks) {
        auto& node = cx.ov[{pkid, tr.obj}];
        double cur;
        auto it = node.find(static_cast<int>(tr.prop));
        cur = it != node.end() ? it->second : node_default(pkid, tr.obj, static_cast<int>(tr.prop));
        node[static_cast<int>(tr.prop)] = sq.value(tr.obj, tr.prop, cc, cur);
    }
}

void ModeSelectArt::overrides(Ctx& cx) const {
    auto play = [&](int pkid, int seq_id, int64_t cc, bool loop) { play_seq(cx, pkid, seq_id, cc, loop); };
    const int bd = static_cast<int>(kPkgBackdrop), ic = static_cast<int>(kPkgIcons), hp = static_cast<int>(kPkgHelp);
    const int64_t c = cx.c;
    if (c >= 0) {
        play(bd, kSeqBackdrop, c, false);
        play(bd, kSeqShine, c, true);
        play(ic, kSeqIcons, c, false);
        play(ic, kSeqLabel, c, false);
    }
    // car art: front sprite shows the cursor's art from c = APPEAR on; the back sprite (previous art) fades out and is
    // wiped away with sequence 3, started at the move (obj 18: alpha 1 -> 0, prop 7: 448 -> 0)
    if (c >= kAppear) cx.ov[{bd, kArtFront}][kPropAlpha] = 1.0;
    if (cx.mv) {
        const MotionSeq& sq = seq(kSeqCarFade);
        const int64_t dt = cx.L - cx.mv->label;
        cx.ov[{bd, kArtBack}][kPropAlpha] = sq.value(kArtBack, kPropAlpha, dt, 1.0);
        cx.ov[{bd, kArtBack}][kPropWipe] = sq.value(kArtBack, kPropWipe, dt, kWipeStart);
    }
    // highlight blink: sequence 0 on the highlight sprite of the cursor icon (started at APPEAR, re-armed by a move)
    for (uint32_t i = 0; i < 6; ++i) cx.ov[{ic, kHighlight0 + i}][kPropAlpha] = 0.0;
    const int64_t start = cx.mv ? cx.mv->label : cx.tl->L0 + kAppear;
    const bool hl_off = cx.tl->option_L >= 0 && cx.L >= cx.tl->option_L + 1;
    if (cx.L >= start && !hl_off) {
        const int64_t k = (cx.L - start) % kBlinkPeriod;
        cx.ov[{ic, kHighlight0 + static_cast<uint32_t>(cx.cursor)}][kPropAlpha] = seq(kSeqBlink).value(0, kPropAlpha, k, 1.0);
    }
    // help bar sprites (SELECT, CANCEL) drawn with CLUT bank 1
    cx.ov[{hp, 0}][kPropBank] = 1.0;
    cx.ov[{hp, 2}][kPropBank] = 1.0;
    // VS icon greyed (alpha 0.3) without a second player
    if (!vs_usable_) cx.ov[{ic, kVsObj}][kPropAlpha] = kVsAlpha;
    if (cx.sub) submenu_overrides(cx);
}

// modesel_scene / modesel_submenu.SubmenuScene.overrides: icon row replay after a cancel, pop-out of the icon row
// (state 1), sub menu open / close sequences, gold highlight and CANCEL help bank.
void ModeSelectArt::submenu_overrides(Ctx& cx) const {
    const SubView& s = *cx.sub;
    const int ic = static_cast<int>(kPkgIcons), hp = static_cast<int>(kPkgHelp), mn = static_cast<int>(kPkgMenu);
    if (s.reenter) {
        // state 0 after the cancel: sequence 4 replays (GUESS timing); the select highlight re-arms after it
        const int64_t c = cx.L - s.reenter_L;
        play_seq(cx, ic, kSeqIcons, c, false);
        const int64_t n4 = static_cast<int64_t>(seq(kSeqIcons).length);
        const uint32_t hl = kHighlight0 + static_cast<uint32_t>(cx.cursor);
        if (c <= n4) {
            cx.ov[{ic, hl}][kPropAlpha] = 0.0;
        } else {
            const int64_t k = (c - n4 - 1) % kBlinkPeriodSub;
            cx.ov[{ic, hl}][kPropAlpha] = seq(kSeqBlink).value(0, kPropAlpha, k, 1.0);
        }
        return;
    }
    if (!s.state1) return;
    // CANCEL help picture: CLUT bank 0 (coloured) from the open start on (the base set bank 1)
    if (s.c_open >= 0) cx.ov[{hp, 2}][kPropBank] = 0.0;
    if (s.hl_hide) {
        for (uint32_t i = 0; i < 6; ++i) cx.ov[{ic, kHighlight0 + i}][kPropAlpha] = 0.0;
    }
    play_seq(cx, ic, kSeqPop, s.c_pop, false);
    if (s.c_open >= 0) play_seq(cx, mn, kSeqOpen, s.c_open, false);
    if (s.c_close >= 0) play_seq(cx, mn, kSeqClose, s.c_close, false);
    // gold highlight: only the cursor row, blink = sequence 0 alpha (restarts at every cursor move)
    for (uint32_t r = 0; r < kMenuRows; ++r) cx.ov[{mn, kMenuGold0 + r}][kPropAlpha] = 0.0;
    if (s.items < kMenuRows) cx.ov[{mn, kMenuLastRow}][kPropAlpha] = 0.0;
    if (s.blink_on && cx.L >= s.blink0) {
        const int64_t k = (cx.L - s.blink0) % kBlinkPeriodSub;
        cx.ov[{mn, kMenuGold0 + static_cast<uint32_t>(s.cursor)}][kPropAlpha] =
            seq(kSeqBlink).value(0, kPropAlpha, k, 1.0);
    }
}

// ------------------------------------------------------------------ emitters (compose_modesel item_events, prog)
void ModeSelectArt::emit_quad(Ctx& cx, bool field_stage, const GpuTexture* tex, double x0, double y0, double x1,
                              double y1, const double uv[4], const int rgba[4]) const {
    // prog Geom (parity independent, mode_select.md section 17): x - 0.5, y - 0.5, which cancel the + 0.5 of the
    // sampling rule (gs_draw.h)
    const double dy = prog_dy(field_stage);
    const int32_t vx0 = kOfx + gs_q16(x0 - 0.5), vx1 = kOfx + gs_q16(x1 - 0.5);
    const int32_t vy0 = kOfyFb0 + gs_q16(y0 + dy), vy1 = kOfyFb0 + gs_q16(y1 + dy);
    const int32_t U0 = gs_q16(uv[0]), V0 = gs_q16(uv[1]), U1 = gs_q16(uv[2]), V1 = gs_q16(uv[3]);
    const int r = rgba[0], g = rgba[1], b = rgba[2], a = rgba[3];
    const GsVtx V[4] = {{vx0, vy0, U0, V0, r, g, b, a}, {vx0, vy1, U0, V1, r, g, b, a},
                        {vx1, vy0, U1, V0, r, g, b, a}, {vx1, vy1, U1, V1, r, g, b, a}};
    for (int t = 0; t < 2; ++t) {
        GsDraw d;
        d.prim = 4;
        d.tme = true;
        d.abe = true;
        d.alpha = kGsAlphaBlend;
        d.ofx = kOfx;
        d.ofy = kOfyFb0;
        d.target = cx.fb;
        d.tex = tex;
        d.verts = {V[t], V[t + 1], V[t + 2]};
        cx.out->push_back(d);
    }
}

void ModeSelectArt::emit_sprite(Ctx& cx, int pkid, uint32_t p, const UiSprite& sp, const std::map<int, double>& P,
                                double x, double y, double sx, double sy, double alpha, double gx, double gy,
                                double gsx, double gsy) const {
    if (a128(alpha) <= 0) return;
    const UiPackage& pk = pkg(pkid);
    const UiFrame& fr = pk.frames[sp.id];
    uint32_t pic = fr.image;
    if (pkid == static_cast<int>(kPkgBackdrop) && p == kArtFront) pic = cx.front;
    if (pkid == static_cast<int>(kPkgBackdrop) && p == kArtBack) pic = cx.back;
    auto bank_it = P.find(kPropBank);
    const double bank_v = bank_it != P.end() ? bank_it->second : static_cast<double>(sp.clut_sel);
    const int bank = static_cast<int>(bank_v + 0.5);
    const GpuTexture* tex = picture_texture(pkid, pic, bank);
    const UiPicture& pp = pk.pictures[pic];
    const double tw = sp.tw ? sp.tw : sp.w, th = sp.th ? sp.th : sp.h;
    const double left = gx + gsx * (x + sp.anchor_x * sx);
    double top = gy + gsy * (y + sp.anchor_y * sy);
    const double w = tw * sx * gsx;
    double h = th * sy * gsy;
    if (w <= 0 || h <= 0) return;
    const double u0 = fr.u0 * pp.width, v0 = fr.v0 * pp.height, u1 = fr.u1 * pp.width, v1 = fr.v1 * pp.height;
    double uv[4] = {u0, v0, u1, v1};
    auto wipe_it = P.find(kPropWipe);
    if (wipe_it != P.end() && top + h > wipe_it->second) {
        const double ycut = std::max(top, wipe_it->second);
        if (ycut <= top) return;
        uv[3] = v0 + (v1 - v0) * (ycut - top) / h;
        h = ycut - top;
    }
    if (vs_net_ && net_icon_.w > 0 && pkid == static_cast<int>(kPkgIcons) && p == kVsObj) {
        tex = &net_icon_;
        uv[0] = uv[1] = 0;
        uv[2] = net_icon_.w, uv[3] = net_icon_.h;
    }
    const bool field = sp.layer < kLayerFb0Min;
    const int rgba[4] = {static_cast<int>(sp.color & 0xFF), static_cast<int>((sp.color >> 8) & 0xFF),
                         static_cast<int>((sp.color >> 16) & 0xFF), a128(alpha)};
    emit_quad(cx, field, tex, left, top, left + w, top + h, uv, rgba);
    (void)top;
}

void ModeSelectArt::emit_shape(Ctx& cx, int pkid, size_t off, double alpha, double gx, double gy, double gsx,
                               double gsy) const {
    const UiPackage& pk = pkg(pkid);
    const auto& d = pk.data;
    const uint32_t nverts = u32_at(d, off);
    const uint32_t layer = u32_at(d, off + 0x40);
    const double nx = f32_at(d, off + 8), ny = f32_at(d, off + 12);
    const bool field = layer < kLayerFb0Min;
    const double dy = prog_dy(field);
    std::vector<GsVtx> vs;
    for (uint32_t i = 0; i < nverts; ++i) {
        const size_t q = off + 0x4C + 12 * size_t(i);
        const double px = f32_at(d, q), py = f32_at(d, q + 4);
        const uint32_t col = u32_at(d, q + 8);
        const uint32_t a8 = (col >> 24) & 0xFF;
        const double X = gx + gsx * (nx + px), Y = gy + gsy * (ny + py);
        const int32_t a = static_cast<int32_t>(static_cast<double>((a8 + 1) >> 1) * alpha + 0.5);
        vs.push_back(GsVtx{kOfx + gs_q16(X - 0.5), kOfyFb0 + gs_q16(Y + dy), 0, 0, static_cast<int32_t>((col >> 16) & 0xFF),
                           static_cast<int32_t>((col >> 8) & 0xFF), static_cast<int32_t>(col & 0xFF), a});
    }
    for (size_t i = 0; i + 2 < vs.size(); ++i) {
        GsDraw dr;
        dr.prim = 4;
        dr.tme = false;
        dr.abe = true;
        dr.iip = true;
        dr.alpha = kGsAlphaBlend;
        dr.ofx = kOfx;
        dr.ofy = kOfyFb0;
        dr.target = cx.fb;
        dr.verts = {vs[i], vs[i + 1], vs[i + 2]};
        cx.out->push_back(dr);
    }
}

void ModeSelectArt::emit_text(Ctx& cx, size_t box_off, double alpha) const {
    if (cx.c < kAppear || a128(alpha) <= 0) return;
    const auto& d = icons_.data;
    const int bx = static_cast<int>(f32_at(d, box_off + 8)), by = static_cast<int>(f32_at(d, box_off + 12));
    const size_t mid = static_cast<size_t>(kLabelMsg0 + cx.cursor);
    if (mid >= msgs_.count()) return;
    const int rgba_a = a128(alpha);
    double pen = bx;
    for (uint16_t code : msgs_.message(mid)) {
        if (code == 0xFFFF) break;
        emit_glyph(cx, code, pen, by + kTextDy, rgba_a);
        const size_t wi = 1 + static_cast<size_t>(code);
        pen += wi < widths_.size() ? widths_[wi] : 22;
    }
}

// One glyph cell (32 x 16, prim 6 with the ATE test of the text pass). pen = left x, y_top = cell top before the
// prog Geom offset (prog_dy is applied here).
void ModeSelectArt::emit_glyph(Ctx& cx, uint32_t code, double pen, double y_top, int rgba_a) const {
    const GpuTexture* tex = glyph_texture(code);
    // prog: field-stage item
    const double X0 = pen - 0.5, X1 = pen + 32 - 0.5;
    const double dy = prog_dy(true);
    const double Y0 = y_top + dy, Y1 = y_top + 16 + dy;
    const int32_t vx0 = kOfx + gs_q16(X0), vx1 = kOfx + gs_q16(X1);
    const int32_t vy0 = kOfyFb0 + gs_q16(Y0), vy1 = kOfyFb0 + gs_q16(Y1);
    GsDraw dr;
    dr.prim = 6;
    dr.tme = true;
    dr.abe = true;
    dr.ate = (kTestGlyph & 1) != 0;
    dr.alpha = kGsAlphaBlend;
    dr.ofx = kOfx;
    dr.ofy = kOfyFb0;
    dr.target = cx.fb;
    dr.tex = tex;
    dr.verts = {GsVtx{vx0, vy0, 0, 0, 128, 128, 128, rgba_a},
                GsVtx{vx1, vy1, tex->w * 16, tex->h * 16, 128, 128, 128, rgba_a}};
    cx.out->push_back(dr);
}

// modesel_submenu._item_text: row text of the sub menu, grey (128) at the row's alpha; kind 0x12 boxes are centred
// (pen = x + (box width - sum of advances) // 2); the group origin (gx, gy) is the walk's.
void ModeSelectArt::emit_sub_text(Ctx& cx, size_t box_off, uint32_t row, double alpha, double gx, double gy) const {
    if (row >= static_cast<uint32_t>(kMenuRows) || !cx.sub || static_cast<int>(row) >= cx.sub->items) return;
    if (!((cx.sub->mask >> row) & 1u)) alpha *= kDisabledAlpha;
    if (a128(alpha) <= 0) return;
    const auto& d = menu_.data;
    const int bx = static_cast<int>(f32_at(d, box_off + 8)), by = static_cast<int>(f32_at(d, box_off + 12));
    const uint32_t kind = u32_at(d, box_off + 4), bw = u32_at(d, box_off + 0x20);
    std::vector<uint16_t> codes;
    for (uint16_t code : msgs_.message(static_cast<size_t>(kSubMsg0 + row))) {
        if (code == 0xFFFF) break;
        codes.push_back(code);
    }
    std::vector<int> adv;
    int sum = 0;
    for (uint16_t code : codes) {
        const size_t wi = 1 + static_cast<size_t>(code);
        const int a = wi < widths_.size() ? widths_[wi] : 22;
        adv.push_back(a);
        sum += a;
    }
    int pen = static_cast<int>(gx) + bx;
    if (kind == 0x12) {
        const int room = static_cast<int>(bw) - sum;
        pen += room >= 0 ? room / 2 : -((-room + 1) / 2);  // floor division, as Python's //
    }
    const int y0 = static_cast<int>(gy) + by;
    const int rgba_a = a128(alpha);
    double x = pen;
    for (size_t i = 0; i < codes.size(); ++i) {
        emit_glyph(cx, codes[i], x, y0 + kTextDy, rgba_a);
        x += adv[i];
    }
}

// Black overlay over the whole frame with A = a128 (0..128; 128 = black, GS alpha blend). Same quad as the fade-in.
void ModeSelectArt::emit_black(Ctx& cx, int a128v) const {
    if (a128v <= 0) return;
    GsDraw d;
    d.prim = 6;
    d.tme = false;
    d.abe = true;
    d.alpha = kGsAlphaBlend;
    d.ofx = kOfx;
    d.ofy = kOfyFb0;
    d.target = cx.fb;
    d.verts = {GsVtx{kOfx - 8, kOfyFb0 - 8, 0, 0, 0, 0, 0, a128v},
               GsVtx{kOfx + kFbW * 16 - 8, kOfyFb0 + kFbH * 16 - 8, 0, 0, 0, 0, 0, a128v}};
    cx.out->push_back(d);
}

// ------------------------------------------------------------------ object walk (modesel_scene._walk)
void ModeSelectArt::walk(Ctx& cx, int pkid, int gid, double gx, double gy, double gsx, double gsy, double galpha) const {
    const UiPackage& pk = pkg(pkid);
    // Parts of group gid through the signed comps lookup: the root group is id -1 (group_parts() takes an unsigned id)
    std::vector<uint32_t> parts;
    if (const UiComp* row = pk.comp_of(gid)) {
        for (uint32_t q = row->first; q < row->first + row->n; ++q) parts.push_back(q);
    }
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        const uint32_t p = *it;
        int type = 0;
        uint32_t idx = 0;
        pk.part(p, type, idx);
        const std::map<int, double>& Pm = cx.ov[{pkid, p}];
        auto get = [&](int prop) {
            auto f = Pm.find(prop);
            return f != Pm.end() ? f->second : node_default(pkid, p, prop);
        };
        const double x = get(kPropX), y = get(kPropY), sx = get(kPropSx), sy = get(kPropSy), al = get(kPropAlpha);
        if (type == 1) {
            walk(cx, pkid, static_cast<int>(pk.groups[idx].id), gx + gsx * x, gy + gsy * y, gsx * sx, gsy * sy,
                 galpha * al);
        } else if (type == 0) {
            emit_sprite(cx, pkid, p, pk.sprites[idx], Pm, x, y, sx, sy, galpha * al, gx, gy, gsx, gsy);
        } else if (type == 2) {
            // the sub menu walk (modesel_submenu._walk) has no shape nodes
            if (pkid != static_cast<int>(kPkgMenu)) emit_shape(cx, pkid, pk.shapes[idx], galpha * al, gx, gy, gsx, gsy);
        } else if (type == 3 && pkid == static_cast<int>(kPkgIcons) && p == kTextBoxObj) {
            emit_text(cx, pk.others[idx], galpha * al);
        } else if (type == 3 && pkid == static_cast<int>(kPkgMenu) && cx.sub && cx.sub->text) {
            emit_sub_text(cx, pk.others[idx], p - kMenuText0, galpha * al, gx, gy);
        }
    }
}

// ------------------------------------------------------------------ label
void ModeSelectArt::label_draws(int64_t L, const Timeline& tl, const SubView& sv, const GpuTexture& fb,
                                std::vector<GsDraw>& out) {
    Ctx cx;
    cx.L = L;
    cx.c = L - tl.L0;
    cx.fb = &fb;
    cx.out = &out;
    cx.tl = &tl;
    cx.sub = &sv;
    if (cx.c < 0) return;
    cx.cursor = tl.start_cursor;
    for (const Move& m : tl.moves)
        if (L >= m.label) cx.cursor = m.new_cursor;
    for (const Move& m : tl.moves)
        if (L >= m.label) cx.mv = &m;  // the last move at or before L
    cx.front = kArtPic0 + static_cast<uint32_t>(cx.cursor);
    cx.back = kArtPic0 + static_cast<uint32_t>(cx.mv ? cx.mv->old_cursor : tl.start_cursor);

    overrides(cx);
    const int bd = static_cast<int>(kPkgBackdrop), ic = static_cast<int>(kPkgIcons), hp = static_cast<int>(kPkgHelp);
    walk(cx, bd, -1, 0.0, 0.0, 1.0, 1.0, 1.0);
    walk(cx, ic, -1, 0.0, 0.0, 1.0, 1.0, 1.0);
    walk(cx, hp, -1, 0.0, 0.0, 1.0, 1.0, 1.0);
    // sub menu (state 1, modesel_submenu.items): drawn after the icon row and the help bar
    if (sv.state1 && (sv.c_open >= 0 || sv.c_close >= 0)) walk(cx, static_cast<int>(kPkgMenu), -1, 0.0, 0.0, 1.0, 1.0, 1.0);
    (void)kTextBoxObj;

    if (sv.selected) {
        // item selected: 40-frame fade-out over everything (modesel_submenu.overlay_alpha), black from k = 40
        emit_black(cx, sub_fade_alpha(L - sv.sel_L));
    } else if (tl.option_L >= 0 && L >= tl.option_L) {
        // GAME OPTION selected: same 40-frame fade-out to black
        emit_black(cx, sub_fade_alpha(L - tl.option_L));
    } else if (cx.c < kFadeInLen - 1 && cx.c >= 0) {
        // select fade-in overlay: black over the whole frame, A = int(128 * (20 - c) / 20) for c < 19 (ALPHA_BLEND)
        emit_black(cx, static_cast<int>(128 * (kFadeInLen - cx.c) / static_cast<double>(kFadeInLen)));
    }
}

}  // namespace modesel
