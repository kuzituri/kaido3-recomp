#include "scenes/home_art.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/toc.h"
#include "game/new_game.h"
#include "scenes/event_popup.h"
#include "scenes/mode_select_submenu.h"
#include "scenes/test_run_art.h"
#include "platform/log.h"
#include "render/renderer.h"

namespace home {
namespace {

// ------------------------------------------------------------------ constants (home_scene.py)
constexpr uint32_t kTocBackdrop = 19329, kTocCar = 19304, kTocHeader = 19301, kTocHelp = 19241;
constexpr uint32_t kTocCarGarage = 19305;  // GARAGE stats block (UI object 4, garage_render.md 11.3): 19304 layout, own positions
constexpr uint32_t kTocIcons8 = 19673, kTocIcons7 = 19328;
constexpr uint32_t kTocMotion = 19297, kTocWidths = 19073, kTocMessages = 19075, kTocMessages0 = 19074;
constexpr uint32_t kTocAtlas = 19072, kTocGlyph68 = 19068, kTocGlyph69 = 19069, kTocSmall = 19067;
constexpr int kSeqBlink = 0, kSeqBuild = 55, kSeqIdle = 56, kSeqIcons8 = 773, kSeqIcons7 = 57;
constexpr int kPropX = 2, kPropY = 3, kPropWipe = 7, kPropSx = 12, kPropSy = 13, kPropRot = 14, kPropAlpha = 15, kPropBank = 23;
constexpr uint32_t kBackdropCursorA = 48, kBackdropCursorB = 49;   // art cross-fade parts (frame = cursor art)
constexpr uint32_t kBackdropCurtainA = 43, kBackdropCurtainB = 44; // FUN_002461C0: CLUT bank 1
constexpr uint32_t kBackdropMarker = 28;                           // marker sprite: hidden for the reference save
constexpr uint32_t kIconHighlight8 = 10, kIconHighlight7 = 9;      // gold highlight sprites (group 2): first + i
constexpr uint32_t kIconDisabledPart = 2 + 3;                      // TIE-UP SPONSOR (icon index 3)
constexpr double kDisabledAlpha = 0.3;
constexpr uint32_t kIconLabelBox8 = 27, kIconLabelBox7 = 24;
constexpr uint32_t kPartNickname = 29, kPartFan = 30;
constexpr uint32_t kPartCpBox = 11;
constexpr int kTextDy = 0;               // glyph cell top = text box y
constexpr int kKindLeft = 17, kKindCentre = 18, kKindRight = 20;
constexpr int kPitchSmall = 10;
constexpr int kPalDash = 22, kComma = 21, kCpCell = 33, kCpBank = 4;
constexpr int kHelpX = 24, kHelpY = 393;
constexpr int kLayerFb0Min = 0xC;
constexpr int kMaxMsgId = 709;

constexpr int kBlinkPeriod = 31;
constexpr int kSeqArt = 903;                                       // art cross-fade (cmd 48 alpha, c = 0..10 after a move)

const uint32_t kArtFrame8[8] = {2, 10, 4, 5, 6, 7, 9, 8};
const uint32_t kArtFrame7[7] = {2, 10, 4, 5, 6, 7, 8};
const uint32_t kArtFrameDay8[8] = {2, 3, 4, 5, 6, 7, 9, 8};
const uint32_t kArtFrameDay7[7] = {2, 3, 4, 5, 6, 7, 8};
const uint32_t kLabelMsg8[8] = {974, 980, 976, 977, 979, 997, 981, 982};
const uint32_t kLabelMsg7[7] = {974, 980, 976, 977, 979, 997, 982};
const uint32_t kLabelMsgDay8[8] = {0x3CE, 0x3CF, 0x3D0, 0x3D1, 0x3D2, 0x3E5, 0x3D5, 0x3D6};
const uint32_t kLabelMsgDay7[7] = {0x3CE, 0x3CF, 0x3D0, 0x3D1, 0x3D2, 0x3E5, 0x3D6};
const uint32_t kHelpMsg8[8] = {0x9EE, 0x9F5, 0x9F0, 0x9F1, 0x9F6, 0x9F3, 0x9F4, 0x9F8};
const uint32_t kHelpMsg7[7] = {0x9EE, 0x9F5, 0x9F0, 0x9F1, 0x9F6, 0x9F3, 0x9F8};
const uint32_t kHelpMsgDay8[8] = {0x9EE, 0x9EF, 0x9F0, 0x9F1, 0x9F2, 0x9F3, 0x9F4, 0x9F8};
const uint32_t kHelpMsgDay7[7] = {0x9EE, 0x9EF, 0x9F0, 0x9F1, 0x9F2, 0x9F3, 0x9F8};
const uint32_t kWeekdayFrame[7] = {33, 37, 38, 36, 32, 34, 35};

// GS geometry of the fb0 stage (as mode_select_art.cpp)
constexpr int32_t kOfx = 27648, kOfyFb0 = 29184;
constexpr int kFbW = 640, kFbH = 448;
constexpr uint32_t kTestGlyph = 0x3000D;  // ATE, ATST GREATER, AREF 0 (drops A == 0)

int a128(double alpha) { return static_cast<int>(alpha * 128.0 + 0.5); }

uint32_t u32_at(const std::vector<uint8_t>& d, size_t p) {
    uint32_t x = 0;
    if (p + 4 <= d.size()) std::memcpy(&x, &d[p], 4);
    return x;
}
float f32_at(const std::vector<uint8_t>& d, size_t p) {
    float f = 0;
    if (p + 4 <= d.size()) std::memcpy(&f, &d[p], 4);
    return f;
}
int64_t floordiv(int64_t a, int64_t b) {
    int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
    return q;
}

// TIM2 linear PSMT4 picture at 0x10 (fonts 19072 / 19067): indices (low nibble first) and `banks` CLUTs of 16 colours.
bool read_tim4(const std::vector<uint8_t>& d, std::vector<uint8_t>& idx, int& w, int& h, std::vector<uint8_t>& clut,
               int banks) {
    if (d.size() < 0x30 || std::memcmp(d.data(), "TIM2", 4) != 0) return false;
    const size_t pos = 0x10;
    const uint32_t img_size = u32_at(d, pos + 8);
    const uint16_t hdr = static_cast<uint16_t>(d[pos + 12] | (d[pos + 13] << 8));
    w = d[pos + 20] | (d[pos + 21] << 8);
    h = d[pos + 22] | (d[pos + 23] << 8);
    const size_t img_off = pos + hdr, clut_off = img_off + img_size;
    if (w <= 0 || h <= 0 || img_off + img_size > d.size()) return false;
    idx.assign(static_cast<size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t byte = d[img_off + size_t(y) * (w / 2) + x / 2];
            idx[size_t(y) * w + x] = (x & 1) ? (byte >> 4) : (byte & 15);
        }
    clut.assign(static_cast<size_t>(64 * banks), 0);
    for (size_t i = 0; i < clut.size() && clut_off + i < d.size(); ++i) clut[i] = d[clut_off + i];
    return true;
}

uint8_t rgba_of(const uint8_t* pal_bytes, uint32_t e, uint8_t* out) {
    std::memcpy(out, pal_bytes + 4 * e, 4);
    return 0;
}

}  // namespace

// ------------------------------------------------------------------ overrides / per-object state
const UiPackage& HomeArt::pkg(uint32_t toc_id) const { return pk_.at(toc_id); }

double HomeArt::node_default(uint32_t pkid, uint32_t p, int prop) const {
    const UiPackage& pk = pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(p, type, idx);
    if (type == 0) {
        const UiSprite& s = pk.sprites[idx];
        switch (prop) {
        case kPropX: return s.x;
        case kPropY: return s.y;
        case kPropSx: return s.sx;
        case kPropSy: return s.sy;
        case kPropRot: return s.rot;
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
        case kPropSx: return f32_at(pk.data, off + 0x30);
        case kPropSy: return f32_at(pk.data, off + 0x34);
        case kPropRot: return f32_at(pk.data, off + 0x38);
        case kPropAlpha: return f32_at(pk.data, off + 0x3C);
        default: return 0.0;
        }
    }
    // other records (text helpers): no position; getattr defaults of home_scene (scale 1, alpha 1, bank 0)
    switch (prop) {
    case kPropSx:
    case kPropSy:
    case kPropAlpha: return 1.0;
    default: return 0.0;
    }
}

// home_scene.play: each track of the sequence sets its property to the value at counter cc.
void HomeArt::play_seq(Ctx& cx, uint32_t pkid, int seq_id, int64_t cc, bool loop, bool tangents) const {
    const modesel::MotionSeq& sq = seqs_.at(seq_id);
    if (loop) cc %= static_cast<int64_t>(sq.length) + 1;  // the counter restarts one step after the last
    for (const modesel::MotionTrack& tr : sq.tracks) {
        auto& node = cx.ov[{pkid, tr.obj}];
        auto it = node.find(static_cast<int>(tr.prop));
        const double cur = it != node.end() ? it->second : node_default(pkid, tr.obj, static_cast<int>(tr.prop));
        node[static_cast<int>(tr.prop)] = tangents ? sq.value_bezier(tr.obj, tr.prop, cc, cur) : sq.value(tr.obj, tr.prop, cc, cur);
    }
}

void HomeArt::overrides(Ctx& cx) const {
    const uint32_t bd = kTocBackdrop, ip = cx.ip;
    const int64_t c = std::max<int64_t>(cx.L - cx.first, 0);
    play_seq(cx, bd, kSeqBuild, c, false, true);
    play_seq(cx, bd, kSeqIdle, c, true);
    play_seq(cx, ip, cx.n8 ? kSeqIcons8 : kSeqIcons7, c, false, true);
    const double curtain_bank = cx.night ? 1.0 : 0.0;  // FUN_002461C0 night bank 1, day_night.md 4.5 day bank 0
    cx.ov[{bd, kBackdropCurtainA}][kPropBank] = curtain_bank;
    cx.ov[{bd, kBackdropCurtainB}][kPropBank] = curtain_bank;
    const uint32_t n = cx.n8 ? 8 : 7;
    const uint32_t gold = cx.n8 ? kIconHighlight8 : kIconHighlight7;
    for (uint32_t i = 0; i < n; ++i) cx.ov[{ip, gold + i}][kPropAlpha] = 0.0;
    // highlight blink of the cursor icon: sequence 0 from label first + 1 + 61 (the reference's low point 0.3 gives v)
    // Art cross-fade after a move (home.md 10.4): cmd 48 alpha from sequence 903 at c = L - Lp.
    if (cx.st.art_c >= 0) play_seq(cx, bd, kSeqArt, cx.st.art_c, false);
    // Highlight blink of the cursor icon: sequence 0, phase reset at each move (origin = the last reset label).
    if (cx.st.blink_origin >= 0 && cx.st.hl_visible) {
        const int64_t k = (cx.st.blink_L - cx.st.blink_origin) % kBlinkPeriod;
        const double v = seqs_.at(kSeqBlink).value(0, kPropAlpha, k, 1.0);
        cx.ov[{ip, gold + static_cast<uint32_t>(cx.cursor)}][kPropAlpha] = 1.0 - (1.0 - v) * (1.0 - 0.30) / 0.7;
    }
    // greyed icon at night only: TIE-UP SPONSOR (enabled by day); while no_car_yet, every icon outside 0x62/0xA2.
    if (!cx.night && game::no_car_yet(save())) {
        const uint32_t mask = cx.n8 ? 0xA2u : 0x62u;
        for (uint32_t i = 0; i < n; ++i) {
            if (((mask >> i) & 1u) != 0) continue;
            auto& dis = cx.ov[{ip, 2u + i}];
            const double cur = dis.count(kPropAlpha) ? dis[kPropAlpha] : 1.0;
            dis[kPropAlpha] = kDisabledAlpha * cur;
        }
    } else if (cx.night) {
        auto& dis = cx.ov[{ip, kIconDisabledPart}];
        const double cur = dis.count(kPropAlpha) ? dis[kPropAlpha] : 1.0;
        dis[kPropAlpha] = kDisabledAlpha * cur;
    }
}

// ------------------------------------------------------------------ object walk (home_scene._walk)
bool HomeArt::frame_of(uint32_t pkid, uint32_t p, uint32_t sp_id, const HomeState& st, uint32_t& fidx) const {
    fidx = sp_id;
    const bool night = save().night();
    if (pkid == kTocBackdrop && (p == kBackdropCursorA || p == kBackdropCursorB)) {
        // cmd 49 = picture of the cursor item; cmd 48 = the picture before the last move (cross-fade old layer)
        const int item = (p == kBackdropCursorA && st.art_from >= 0) ? st.art_from : st.cursor;
        const uint32_t* frames = night ? (n8_ ? kArtFrame8 : kArtFrame7) : (n8_ ? kArtFrameDay8 : kArtFrameDay7);
        fidx = frames[item];
        return true;
    }
    if (pkid == kTocHeader) {
        const saveio::HeaderStrip h = save().header_strip();
        if (p == 12) { fidx = 18 + (night ? 1u : 0u); return true; }
        if (p == 13) { fidx = kWeekdayFrame[h.weekday]; return true; }
        if (p == 20) { fidx = 22 + (night ? 1u : 0u); return true; }
        int64_t value = 0;
        int k = -1;
        if (p <= 3) { value = h.days; k = static_cast<int>(p); }
        else if (p >= 4 && p <= 6) { value = h.month; k = static_cast<int>(p) - 4; }
        else if (p >= 7 && p <= 9) { value = h.week; k = 9 - static_cast<int>(p); }
        if (k >= 0) {
            int64_t div = 1;
            for (int i = 0; i < k; ++i) div *= 10;
            fidx = 8 + static_cast<uint32_t>((value / div) % 10);   // digit pictures 8..17
            return true;
        }
    }
    if (pkid == icons_pkg_ && p == 6) {
        fidx = night ? 9u : 5u;                                      // GO DAY TIME: sun by night, moon by day
        return true;
    }
    return false;
}

void HomeArt::walk(Ctx& cx, uint32_t pkid, int gid, double gx, double gy, double gsx, double gsy, double galpha,
                   bool shapes) const {
    const UiPackage& pk = pkg(pkid);
    std::vector<uint32_t> parts;
    if (const UiComp* row = pk.comp_of(gid)) {
        for (uint32_t q = row->first; q < row->first + row->n; ++q) parts.push_back(q);
    }
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        const uint32_t p = *it;
        int type = 0;
        uint32_t idx = 0;
        pk.part(p, type, idx);
        const std::map<int, double> P = cx.ov[{pkid, p}];
        auto get = [&](int prop) {
            auto f = P.find(prop);
            return f != P.end() ? f->second : node_default(pkid, p, prop);
        };
        const double x = get(kPropX), y = get(kPropY), sx = get(kPropSx), sy = get(kPropSy), al = get(kPropAlpha);
        if (type == 1) {
            walk(cx, pkid, static_cast<int>(pk.groups[idx].id), gx + gsx * x, gy + gsy * y, gsx * sx, gsy * sy,
                 galpha * al, shapes);
        } else if (type == 0) {
            // digit slots of the header: a value with fewer digits hides the higher slots
            bool visible = true;
            if (pkid == kTocHeader) {
                const saveio::HeaderStrip h = save().header_strip();
                int64_t value = 0;
                int k = -1;
                if (p <= 3) { value = h.days; k = static_cast<int>(p); }
                else if (p >= 4 && p <= 6) { value = h.month; k = static_cast<int>(p) - 4; }
                else if (p >= 7 && p <= 9) { value = h.week; k = 9 - static_cast<int>(p); }
                if (k > 0) {
                    int64_t div = 1;
                    for (int i = 0; i < k; ++i) div *= 10;
                    visible = value >= div;
                }
                if (p == 10) visible = save().usable() && save().u8(0xCE0) != 4 && save().u8(0xCDC) != 0;   // FUN_00227C50: DOLL mark
            }
            if (pkid == kTocBackdrop && p == kBackdropMarker) visible = false;   // flagged saves only
            if (visible) {
                const uint32_t layer = pk.sprites[idx].layer;
                if (cx.layer_filter == Ctx::LayerFilter::kOnly15 && layer != 0xFu) continue;
                if (cx.layer_filter == Ctx::LayerFilter::kSkip15 && layer == 0xFu) continue;
                emit_sprite(cx, pkid, p, pk.sprites[idx], P, x, y, sx, sy, galpha * al, gx, gy, gsx, gsy);
            }
        } else if (type == 2 && shapes) {
            const uint32_t layer = u32_at(pk.data, pk.shapes[idx] + 0x40);
            if (cx.layer_filter == Ctx::LayerFilter::kOnly15 && layer != 0xFu) continue;
            if (cx.layer_filter == Ctx::LayerFilter::kSkip15 && layer == 0xFu) continue;
            emit_shape(cx, pkid, p, pk.shapes[idx], galpha * al, x, y, get(kPropRot), sx, sy, gx, gy, gsx, gsy);
        }
    }
}

void HomeArt::refresh_variant() {
    n8_ = save().eight_icons();
    icons_pkg_ = n8_ ? kTocIcons8 : kTocIcons7;
}

// ------------------------------------------------------------------ assets
bool HomeArt::load(Renderer& r, const IFileSource& game, std::shared_ptr<const saveio::SaveData> save, std::string& err) {
    save_ = std::move(save);
    refresh_variant();
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    const uint32_t pkgs[] = {kTocBackdrop, kTocIcons8, kTocIcons7, kTocCar, kTocHeader, kTocHelp};
    for (uint32_t id : pkgs) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !pk_[id].parse(std::move(data), err)) {
            err = "HOME package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    std::vector<uint8_t> data;
    if (!toc.read_entry(game, kTocMotion, data, err) || !modesel::parse_motion_bank(data, seqs_)) {
        err = "HOME motion bank (TOC 19297): " + err;
        return false;
    }
    data.clear();
    if (!toc.read_entry(game, kTocWidths, data, err)) {
        err = "HOME glyph widths (TOC 19073): " + err;
        return false;
    }
    widths_.resize(data.size() / 2);
    for (size_t i = 0; i < widths_.size(); ++i) widths_[i] = static_cast<uint16_t>(data[2 * i] | (data[2 * i + 1] << 8));
    data.clear();
    if (!toc.read_entry(game, kTocMessages, data, err) || !msgs_.load(data, err)) {
        err = "HOME messages (TOC 19075): " + err;
        return false;
    }
    data.clear();
    if (!toc.read_entry(game, kTocMessages0, data, err) || !msgs0_.load(data, err)) {
        err = "HOME messages (TOC 19074): " + err;
        return false;
    }
    data.clear();
    if (!toc.read_entry(game, kTocAtlas, data, err) || !read_tim4(data, atlas_idx_, atlas_w_, atlas_h_, atlas_clut_, 7)) {
        err = "HOME font atlas (TOC 19072): " + err;
        return false;
    }
    if (!toc.read_entry(game, kTocGlyph68, f68_, err)) return false;
    if (!toc.read_entry(game, kTocGlyph69, f69_, err)) return false;
    data.clear();
    if (!toc.read_entry(game, kTocSmall, data, err) || !read_tim4(data, small_idx_, small_w_, small_h_, small_clut_, 6)) {
        err = "HOME narrow font (TOC 19067): " + err;
        return false;
    }
    r_ = &r;
    game_ = &game;
    return true;
}

void HomeArt::unload(Renderer& r) {
    for (auto& e : pic_tex_) r.release_texture(e.second);
    for (auto& e : cell_tex_) r.release_texture(e.second);
    pic_tex_.clear();
    cell_tex_.clear();
    r_ = nullptr;
}

const GpuTexture* HomeArt::picture_texture(uint32_t pkid, uint32_t pic, int bank) const {
    const auto key = std::make_tuple(pkid, pic, bank);
    auto it = pic_tex_.find(key);
    if (it != pic_tex_.end()) return &it->second;
    const UiPackage& pk = pkg(pkid);
    const UiPicture& p = pk.pictures[pic];
    std::vector<uint8_t> rgba;
    GpuTexture tex;
    std::string err;
    if (!modesel::decode_picture_rgba(pk, p, std::min(bank, p.banks - 1), rgba) ||
        !r_->create_texture(p.width, p.height, rgba.data(), tex, err)) {
        log_error("HOME: picture %u of %u not decoded (%s)", pic, pkid, err.c_str());
        const uint8_t zero[4] = {0, 0, 0, 0};
        r_->create_texture(1, 1, zero, tex, err);
    }
    return &(pic_tex_[key] = tex);
}

// Glyph cell of a text font: 0 = 19069 (16 px, 128-byte cells), 1 = 19068 (22 px, 352-byte cells), 2 = Latin atlas
// 19072 (32 x 16, bank as given), 3 = narrow font 19067 (24 x 16 cells, 10 per row, 6 banks).
const GpuTexture* HomeArt::cell_texture(int font, uint32_t code, int bank, int tint) const {
    const auto key = std::make_tuple(font, code, bank, tint);
    auto it = cell_tex_.find(key);
    if (it != cell_tex_.end()) return &it->second;
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (font == 0 || font == 1) {
        const std::vector<uint8_t>& d = font == 0 ? f69_ : f68_;
        const size_t cb = font == 0 ? 128 : 352;
        const int cw = font == 0 ? 16 : 32, ch = font == 0 ? 16 : 22, gw = font == 0 ? 16 : 22;
        w = gw;
        h = ch;
        rgba.assign(static_cast<size_t>(w) * h * 4, 0);
        const size_t o = 0x1B0 + cb * code;
        uint8_t pal[64] = {};
        if (d.size() >= 0x30 + 64) std::memcpy(pal, &d[0x30 + 64 * static_cast<size_t>(bank)], 64);
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < gw; ++x) {
                const size_t bi = o + size_t(y) * (cw / 2) + x / 2;
                const uint8_t byte = bi < d.size() ? d[bi] : 0;
                const uint32_t e = (x & 1) ? (byte >> 4) : (byte & 15);
                rgba_of(pal, e, &rgba[(size_t(y) * w + x) * 4]);
            }
    } else if (font == 2) {
        w = 32;
        h = 16;
        rgba.assign(32 * 16 * 4, 0);
        const int cy = static_cast<int>(code / 16), cx = static_cast<int>(code % 16);
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 32; ++x) {
                const size_t src = size_t(cy * 16 + y) * atlas_w_ + size_t(cx * 32 + x);
                if (src >= atlas_idx_.size()) continue;
                rgba_of(&atlas_clut_[64 * size_t(bank)], atlas_idx_[src] & 15, &rgba[(size_t(y) * 32 + x) * 4]);
            }
        if (tint >= 0) {  // text colour of the scene (oracle: label text navy 0x0B175E, coverage kept)
            for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
                if (rgba[i + 3] == 0) continue;
                rgba[i] = static_cast<uint8_t>((tint >> 16) & 0xFF);
                rgba[i + 1] = static_cast<uint8_t>((tint >> 8) & 0xFF);
                rgba[i + 2] = static_cast<uint8_t>(tint & 0xFF);
            }
        }
    } else {
        w = 24;
        h = 16;
        rgba.assign(24 * 16 * 4, 0);
        const int row = static_cast<int>(code / 10), col = static_cast<int>(code % 10);
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 24; ++x) {
                const size_t src = size_t(row * 16 + y) * small_w_ + size_t(col * 24 + x);
                if (src >= small_idx_.size()) continue;
                rgba_of(&small_clut_[64 * size_t(bank)], small_idx_[src] & 15, &rgba[(size_t(y) * 24 + x) * 4]);
            }
    }
    GpuTexture tex;
    std::string err;
    if (!r_->create_texture(w, h, rgba.data(), tex, err)) log_error("HOME: glyph %u (%s)", code, err.c_str());
    return &(cell_tex_[key] = tex);
}

// ------------------------------------------------------------------ emitters (compose_modesel item_events, prog)
void HomeArt::emit_quad(Ctx& cx, bool field_stage, const GpuTexture* tex, double x0, double y0, double x1, double y1,
                        const double uv[4], const int rgba[4]) const {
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

void HomeArt::emit_sprite(Ctx& cx, uint32_t pkid, uint32_t p, const UiSprite& sp, const std::map<int, double>& P, double x,
                          double y, double sx, double sy, double alpha, double gx, double gy, double gsx, double gsy) const {
    if (a128(alpha) <= 0) return;
    const UiPackage& pk = pkg(pkid);
    uint32_t fidx = sp.id;
    const auto fit = cx.frame_ov.find({pkid, p});
    if (fit != cx.frame_ov.end()) fidx = fit->second;
    else frame_of(pkid, p, sp.id, cx.st, fidx);
    if (fidx >= pk.frames.size()) return;
    const UiFrame& fr = pk.frames[fidx];
    auto bank_it = P.find(kPropBank);
    const double bank_v = bank_it != P.end() ? bank_it->second : static_cast<double>(sp.clut_sel);
    int bank = static_cast<int>(bank_v);   // truncated like the game (the icon frames of 0x271 step through their banks)
    if (pkid == kTocHeader && p == 18) bank = (cx.header_night >= 0 ? cx.header_night != 0 : save().night()) ? 1 : 0;
    const GpuTexture* tex = picture_texture(pkid, fr.image, bank);
    const UiPicture& pp = pk.pictures[fr.image];
    const double left = gx + gsx * (x + sp.anchor_x * sx);
    const double top = gy + gsy * (y + sp.anchor_y * sy);
    // The countdown (19191; 19248 of the split screen) shows its digits as large as their pictures (80 x 96), not in the size of the sprite (80 x 104): SEEN in
    // PCSX2, reason unknown. Elsewhere the size of the sprite is right (pictures of 16 x 288 stretched to 640 x 288).
    const bool own = (pkid == 19191 || pkid == 19248) && sp.tw && sp.th;
    const double w = (own ? pp.width : sp.w) * sx * gsx;
    double h = (own ? pp.height : sp.h) * sy * gsy;
    if (w <= 0 || h <= 0) return;
    // Whole texels: the EE cuts the fraction off, and its products are never rounded up (0.175f * 320 gives 55).
    const auto texel = [](float t, int size) { return std::floor(static_cast<double>(t) * size); };
    double uv[4] = {texel(fr.u0, pp.width), texel(fr.v0, pp.height), texel(fr.u1, pp.width), texel(fr.v1, pp.height)};
    // The lower edge of a wipe, a line of the screen (sequence 0x214 of the shop).
    const auto wipe = P.find(kPropWipe);
    if (wipe != P.end() && top + h > wipe->second) {
        if (wipe->second <= top) return;
        uv[3] = uv[1] + (uv[3] - uv[1]) * (wipe->second - top) / h;
        h = wipe->second - top;
    }
    const bool field = sp.layer < kLayerFb0Min;
    const auto col = cx.colour_ov.find({pkid, p});
    const uint32_t color = col != cx.colour_ov.end() ? col->second : sp.color;
    const int rgba[4] = {static_cast<int>(color & 0xFF), static_cast<int>((color >> 8) & 0xFF), static_cast<int>((color >> 16) & 0xFF), a128(alpha)};
    // A frame wider or higher than its picture repeats it (REPEAT wrap in the game, e.g. the "+" pattern of 19603, the
    // switches of 19658): one quad per copy, each as large as the picture (the size of the sprite may be a few pixels off).
    const bool across = fr.u0 == 0.0f && fr.u1 > 1.0f, down = fr.v0 == 0.0f && fr.v1 > 1.0f;
    if (across || down) {
        const double nu = across ? fr.u1 : 1.0, nv = down ? fr.v1 : 1.0, cw = across ? pp.width * sx * gsx : w, ch = down ? pp.height * sy * gsy : h;
        for (int j = 0; j < nv; ++j) {
            const double pv = std::min(1.0, nv - j);
            for (int i = 0; i < nu; ++i) {
                const double pu = std::min(1.0, nu - i);
                const double cuv[4] = {across ? 0.0 : uv[0], down ? 0.0 : uv[1], across ? pu * pp.width : uv[2], down ? pv * pp.height : uv[3]};
                emit_quad(cx, field, tex, left + i * cw, top + j * ch, left + (i + pu) * cw, top + (j + pv) * ch, cuv, rgba);
            }
        }
        return;
    }
    const auto rot_it = P.find(kPropRot);
    const double rot = rot_it != P.end() ? rot_it->second : sp.rot;
    if (rot != 0.0) {
        // Turned about its position (the loading ring, the arrows of the lists).
        const size_t first = cx.out->size();
        emit_quad(cx, field, tex, left, top, left + w, top + h, uv, rgba);
        constexpr double kRad = 3.14159265358979323846 / 180.0;
        const double c = std::cos(rot * kRad), s = std::sin(rot * kRad);
        const double px = kOfx + gs_q16(gx + gsx * x - 0.5), py = kOfyFb0 + gs_q16(gy + gsy * y + prog_dy(field));
        for (size_t i = first; i < cx.out->size(); ++i) {
            for (GsVtx& v : (*cx.out)[i].verts) {
                const double dx = v.x - px, dy = v.y - py;
                v.x = static_cast<int32_t>(std::lround(px + dx * c - dy * s));
                v.y = static_cast<int32_t>(std::lround(py + dx * s + dy * c));
            }
        }
        return;
    }
    emit_quad(cx, field, tex, left, top, left + w, top + h, uv, rgba);
}

void HomeArt::emit_shape(Ctx& cx, uint32_t pkid, uint32_t p, size_t off, double alpha, double nx, double ny, double rot_deg,
                         double sx, double sy, double gx, double gy, double gsx, double gsy) const {
    if (a128(alpha) <= 0) return;
    const auto& d = pkg(pkid).data;
    const uint32_t nverts = u32_at(d, off);
    const uint32_t layer = u32_at(d, off + 0x40);
    const double dy = prog_dy(layer < kLayerFb0Min);
    double c = 1.0, s = 0.0;
    if (rot_deg != 0.0) {
        constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
        const double rad = rot_deg * kDegToRad;
        c = std::cos(rad);
        s = std::sin(rad);
    }
    const auto rgb_it = cx.shape_rgb_ov.find({pkid, p});
    const auto vtx_it = cx.shape_vtx_ov.find({pkid, p});
    std::vector<GsVtx> vs;
    for (uint32_t i = 0; i < nverts; ++i) {
        const size_t q = off + 0x4C + 12 * size_t(i);
        double vx = f32_at(d, q), vy = f32_at(d, q + 4);
        if (vtx_it != cx.shape_vtx_ov.end() && i < 16) {
            if (const auto fx = vtx_it->second.find(0x1C + static_cast<int>(i)); fx != vtx_it->second.end()) vx = fx->second;
            if (const auto fy = vtx_it->second.find(0x2C + static_cast<int>(i)); fy != vtx_it->second.end()) vy = fy->second;
        }
        const double px = sx * vx, py = sy * vy;
        const double rx = rot_deg != 0.0 ? (px * c - py * s) : px;
        const double ry = rot_deg != 0.0 ? (px * s + py * c) : py;
        const uint32_t col = u32_at(d, q + 8);
        const uint32_t a8 = (col >> 24) & 0xFF;
        const double X = gx + gsx * (nx + rx), Y = gy + gsy * (ny + ry);
        const int32_t a = static_cast<int32_t>(static_cast<double>((a8 + 1) >> 1) * alpha + 0.5);
        const int32_t cr = rgb_it != cx.shape_rgb_ov.end() ? static_cast<int32_t>((rgb_it->second >> 16) & 0xFF) : static_cast<int32_t>((col >> 16) & 0xFF);
        const int32_t cg = rgb_it != cx.shape_rgb_ov.end() ? static_cast<int32_t>((rgb_it->second >> 8) & 0xFF) : static_cast<int32_t>((col >> 8) & 0xFF);
        const int32_t cb = rgb_it != cx.shape_rgb_ov.end() ? static_cast<int32_t>(rgb_it->second & 0xFF) : static_cast<int32_t>(col & 0xFF);
        vs.push_back(GsVtx{kOfx + gs_q16(X - 0.5), kOfyFb0 + gs_q16(Y + dy), 0, 0, cr, cg, cb, a});
    }
    // +0x48 is the primitive: 4 = triangle strip, 6 = triangle fan (19373, 19586).
    const bool fan = u32_at(d, off + 0x48) == 6;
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
        dr.verts = {vs[fan ? 0 : i], vs[i + 1], vs[i + 2]};
        cx.out->push_back(dr);
    }
}

// One glyph cell: prim 6 with the ATE test of the text pass; the field-stage offset (prog_dy) is applied here.
void HomeArt::emit_glyph(Ctx& cx, const GpuTexture* tex, double pen, double y_top, int a) const {
    const double X0 = pen - 0.5, X1 = pen + tex->w - 0.5;
    const double Y0 = y_top + prog_dy(true), Y1 = Y0 + tex->h;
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
    dr.verts = {GsVtx{vx0, vy0, 0, 0, 128, 128, 128, a}, GsVtx{vx1, vy1, tex->w * 16, tex->h * 16, 128, 128, 128, a}};
    cx.out->push_back(dr);
}

void HomeArt::emit_black(Ctx& cx, int a128v) const {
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

// home_scene._help_panel (TRACED draws 304-311): shadow gradient, grey panel, blue tab, dark line. Field stage.
void HomeArt::help_panel(Ctx& cx, HelpBar bar) const {
    auto quad = [&](double x0, double y0, double x1, double y1, uint32_t ctop, uint32_t cbot) {
        const double dy = prog_dy(true);
        const struct { double x, y; uint32_t col; } V[4] = {{x1, y0, ctop}, {x1, y1, cbot}, {x0, y0, ctop}, {x0, y1, cbot}};
        std::vector<GsVtx> vs;
        for (const auto& v : V) {
            vs.push_back(GsVtx{kOfx + gs_q16(v.x - 0.5), kOfyFb0 + gs_q16(v.y + dy), 0, 0,
                               static_cast<int32_t>(v.col & 0xFF), static_cast<int32_t>((v.col >> 8) & 0xFF),
                               static_cast<int32_t>((v.col >> 16) & 0xFF), static_cast<int32_t>((v.col >> 24) & 0xFF)});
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
    };
    // colours as packed 0xAABBGGRR of (r, g, b, a): the reference lists (r, g, b, a) per vertex
    auto rgba = [](uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return r | (g << 8) | (b << 16) | (a << 24); };
    if (bar == HelpBar::kClosed) {
        quad(0, 398, 640, 414, rgba(0, 0, 0, 0), rgba(0, 0, 0, 38));
        quad(0, 414, 640, 448, rgba(192, 192, 192, 128), rgba(192, 192, 192, 128));
        quad(0, 412, 640, 414, rgba(11, 23, 94, 128), rgba(11, 23, 94, 128));
        return;
    }
    quad(0, 376, 640, 392, rgba(0, 0, 0, 0), rgba(0, 0, 0, 38));
    if (bar == HelpBar::kTwoShadows) quad(0, 376, 640, 392, rgba(0, 0, 0, 0), rgba(0, 0, 0, 38));
    quad(0, 392, 640, 448, rgba(192, 192, 192, 128), rgba(192, 192, 192, 128));
    quad(16, 393, 24, 414, rgba(48, 69, 126, 128), rgba(48, 69, 126, 128));
    quad(0, 390, 640, 392, rgba(11, 23, 94, 128), rgba(11, 23, 94, 128));
}

// ------------------------------------------------------------------ texts
std::vector<uint16_t> HomeArt::raw_msg(uint32_t mid) const {
    const bool late = mid >= static_cast<uint32_t>(kMaxMsgId);
    const UiMessages& m = late ? msgs_ : msgs0_;
    const size_t index = late ? mid - kMaxMsgId : mid;
    return index < m.count() ? m.message(index) : std::vector<uint16_t>{};
}

std::vector<uint32_t> HomeArt::msg(uint32_t mid) const {
    std::vector<uint32_t> out;
    const UiMessages& m = mid >= static_cast<uint32_t>(kMaxMsgId) ? msgs_ : msgs0_;
    const size_t index = mid >= static_cast<uint32_t>(kMaxMsgId) ? mid - kMaxMsgId : mid;
    if (index >= m.count()) return out;
    const std::vector<uint16_t>& s = m.message(index);
    size_t i = 0;
    while (i < s.size()) {
        const uint16_t c = s[i++];
        if (c == 0xFFFF) break;
        if (c == 0xFFFD || c == 0xFFFC) {
            ++i;
        } else if (c >= 0xFFF0) {
            continue;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

int HomeArt::adv(uint32_t code) const {
    const size_t wi = 1 + static_cast<size_t>(code);
    return wi < widths_.size() ? widths_[wi] : 22;
}

int HomeArt::glyph_adv(uint32_t code, bool big) const {
    constexpr size_t kNarrow = 131, kSmallAt = 263, kBigAt = kSmallAt + kNarrow;   // tables of the TOC entry 19073
    const size_t at = (big ? kBigAt : kSmallAt) + code;
    return code < kNarrow && at < widths_.size() ? widths_[at] : big ? 22 : 16;
}

HomeArt::Box HomeArt::box(uint32_t pkid, uint32_t p) const {
    const UiPackage& pk = pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(p, type, idx);
    Box b;
    const size_t off = pk.others[idx];  // text helpers are "other" records
    b.x = static_cast<int>(f32_at(pk.data, off + 8));
    b.y = static_cast<int>(f32_at(pk.data, off + 12));
    b.kind = u32_at(pk.data, off + 4);
    b.w = static_cast<int>(u32_at(pk.data, off + 0x20));
    b.h = static_cast<int>(u32_at(pk.data, off + 0x24));
    return b;
}

// home_scene._line: pen from the alignment kind, one glyph per code, advance per code.
void HomeArt::line(Ctx& cx, const std::vector<uint32_t>& codes, const std::vector<int>& advs, const Box& b, int cw, int ch,
                   int ydy, int font, int bank, int tint) const {
    (void)cw;
    (void)ch;
    int total = 0;
    for (int a : advs) total += a;
    const int bx = b.x, by = b.y;
    int64_t pen = bx;
    if (static_cast<int>(b.kind) == kKindCentre) pen = bx + floordiv(b.w - total, 2);
    else if (static_cast<int>(b.kind) == kKindRight) pen = bx + b.w - total;
    for (size_t i = 0; i < codes.size(); ++i) {
        emit_glyph(cx, cell_texture(font, codes[i], bank, tint), static_cast<double>(pen), by + ydy, 128);
        pen += advs[i];
    }
}

void HomeArt::texts_19329(Ctx& cx) const {
    // nickname plate (cmd 29): two words, glyph font 19069 (advance 16); FAN number (cmd 30): digits 1 + d, advance 8
    const saveio::SaveData& sv = save();
    std::vector<uint32_t> codes = msg(0x650 + sv.nick_word(0));
    const std::vector<uint32_t> w2 = msg(0x688 + sv.nick_word(1));
    codes.insert(codes.end(), w2.begin(), w2.end());
    std::vector<int> advs(codes.size(), 16);
    line(cx, codes, advs, box(kTocBackdrop, kPartNickname), 16, 16, kTextDy, 0, 0);
    if (!cx.night && game::no_car_yet(sv)) return;  // day_night.md 4.5: no FAN number while type 9 is queued
    const std::string fan = std::to_string(sv.fan());
    std::vector<uint32_t> digits;
    for (char ch : fan) digits.push_back(static_cast<uint32_t>(1 + (ch - '0')));
    std::vector<int> dadv(digits.size(), 8);
    line(cx, digits, dadv, box(kTocBackdrop, kPartFan), 16, 16, kTextDy, 0, 0);
    // New information, new mail, new BBS posts: each line only when there are some (day_night.md 4.5).
    const std::array<int, 3> news = game::notice_counts(sv);
    for (uint32_t i = 0; i < 3; ++i) {
        if (news[i] == 0) continue;
        const uint32_t part = 31 + i;
        garage::InfoText::put(*this, cx, kTocBackdrop, part, 0.0, 0.0, garage::InfoText::message(*this, 0x9FD + i, {news[i]}, 0),
                              garage::InfoText::font_of(*this, kTocBackdrop, part), 128);
    }
}

void HomeArt::texts_icons(Ctx& cx) const {
    const uint32_t* labels = cx.night ? (cx.n8 ? kLabelMsg8 : kLabelMsg7) : (cx.n8 ? kLabelMsgDay8 : kLabelMsgDay7);
    const uint32_t mid = labels[cx.cursor];
    const std::vector<uint32_t> codes = msg(mid);
    std::vector<int> advs;
    for (uint32_t c : codes) advs.push_back(adv(c));
    line(cx, codes, advs, box(icons_pkg_, cx.n8 ? kIconLabelBox8 : kIconLabelBox7), 32, 16, kTextDy, 2, 0);
}

void HomeArt::small_row(Ctx& cx, uint32_t part, const std::vector<uint32_t>& codes, int bank) const {
    std::vector<int> advs;
    for (uint32_t c : codes) advs.push_back(c < 100 ? kPitchSmall : 24);
    line(cx, codes, advs, box(cx.car_pkid, part), 24, 16, 0, 3, bank);
}

const HomeArt::CarInfo& HomeArt::car(int index) const {
    const auto it = cars_.find(index);
    if (it != cars_.end()) {
        // The current car may have been changed by a menu (TUNE UP, the car of a rival): its record tells.
        const uint8_t* now = index == save().current_index() ? save().car_record() : nullptr;
        if (now == nullptr || std::equal(it->second.record.begin(), it->second.record.end(), now)) return it->second;
    }
    saveio::SaveData sv = save();
    sv.select_car(index);
    CarInfo& c = cars_[index];
    c = {};
    if (const uint8_t* rec = sv.car_record()) c.record.assign(rec, rec + 0xD8);
    c.car_id = static_cast<uint32_t>(static_cast<uint16_t>(sv.car_model()));
    std::string err;
    if (game_ && !game::car_stats(*game_, c.car_id, sv.car_record(), c.stats, err)) log_error("car %u: no numbers: %s", c.car_id, err.c_str());
    return c;
}

// FUN_00222AF0.
void HomeArt::car_block_draw(Ctx& cx, uint32_t car_id, const game::CarStats& s, const game::CarStats* base, bool marks) const {
    cx.frame_ov[{cx.car_pkid, 0}] = static_cast<uint32_t>(s.drive_icon);
    cx.frame_ov[{cx.car_pkid, 1}] = s.turbo ? 7u : 6u;
    walk(cx, cx.car_pkid, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    small_row(cx, 2, msg(static_cast<uint32_t>(s.maker_msg)), 0);
    small_row(cx, 3, msg(0x16 + car_id), 0);
    small_row(cx, 4, msg(0x142 + car_id), kCpBank);
    const auto number = [&](uint32_t part, int v, int decimals) {
        std::vector<uint32_t> codes(5, kPalDash);   // dashes: the numbers of a rival car are secret
        if (s.known) {
            codes.clear();
            for (char ch : std::to_string(decimals ? v / 10 : v)) codes.push_back(static_cast<uint32_t>(1 + (ch - '0')));
            if (decimals) codes.insert(codes.end(), {23u, static_cast<uint32_t>(1 + v % 10)});
        }
        small_row(cx, part, codes, 3);
    };
    number(6, s.weight_kg, 0);
    number(7, s.cc, 0);
    number(8, s.ps, 0);
    number(9, s.torque_x10, 1);
    number(10, s.ps_rpm, 0);
    number(11, s.torque_rpm, 0);
    small_row(cx, 12, {104}, kCpBank);
    small_row(cx, 13, {102}, kCpBank);
    small_row(cx, 14, {103, 24}, kCpBank);
    small_row(cx, 15, {108, 24}, kCpBank);
    small_row(cx, 16, {107}, kCpBank);
    small_row(cx, 17, {107}, kCpBank);
    if (base == nullptr || !s.known || !marks) return;
    // Up (0x313) or down (0x314) marks against the car as it is; a lighter car is the better one (FUN_00222AF0).
    const auto mark = [&](uint32_t part, double now, double then, bool less_is_better) {
        if (now == then) return;
        const bool down = then < now;
        small_row(cx, part, msg(down ? 0x314u : 0x313u), down != less_is_better ? 4 : 2);
    };
    mark(18, base->weight_kg, s.weight_kg, true);
    mark(20, base->ps, s.ps, false);
    mark(21, base->torque_x10, s.torque_x10, false);
}

void HomeArt::car_block(Ctx& cx, const game::CarStats* override_stats, bool marks) const {
    const CarInfo& c = car(cx.car_index == INT_MIN ? save().current_index() : cx.car_index);
    const game::CarStats& s = override_stats ? *override_stats : c.stats;
    car_block_draw(cx, c.car_id, s, override_stats ? &c.stats : nullptr, marks);
}

void HomeArt::car_block_of(Ctx& cx, uint32_t car_id, const uint8_t* record) const {
    game::CarStats s;
    std::string err;
    if (game_ && record && !game::car_stats(*game_, car_id, record, s, err)) {
        log_error("car %u: no numbers: %s", car_id, err.c_str());
    }
    car_block_draw(cx, car_id, s, nullptr, false);
}

void HomeArt::help_text(Ctx& cx) const {
    const uint32_t* helps = cx.night ? (cx.n8 ? kHelpMsg8 : kHelpMsg7) : (cx.n8 ? kHelpMsgDay8 : kHelpMsgDay7);
    const uint32_t mid = helps[cx.cursor];
    int pen = kHelpX;
    for (uint32_t code : msg(mid)) {
        emit_glyph(cx, cell_texture(1, code, 0), pen, kHelpY, 128);
        pen += code < 130 ? 11 : 22;
    }
}

void HomeArt::cp_text(Ctx& cx) const {
    // "{:,}".format(cp) + ",000": digits as 1 + d, comma = atlas cell 21, "CP" ligature = cell 33 (bank 4)
    const int64_t cp = save().cp_k() + cx.cp_add;
    std::string s = std::to_string(cp < 0 ? -cp : cp);
    std::string grouped;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i > 0 && (s.size() - i) % 3 == 0) grouped += ',';
        grouped += s[i];
    }
    if (cp < 0) grouped = "-" + grouped;
    grouped += ",000";
    std::vector<std::pair<uint32_t, int>> cells;
    for (char ch : grouped) cells.emplace_back(ch == ',' ? static_cast<uint32_t>(kComma) : static_cast<uint32_t>(1 + (ch - '0')), 0);
    cells.emplace_back(static_cast<uint32_t>(kCpCell), kCpBank);
    int total = 0;
    std::vector<int> advs;
    for (const auto& c : cells) {
        advs.push_back(adv(c.first));
        total += advs.back();
    }
    const Box b = box(kTocHeader, kPartCpBox);
    int64_t pen = static_cast<int>(b.kind) == kKindRight ? b.x + b.w - total : b.x;
    for (size_t i = 0; i < cells.size(); ++i) {
        emit_glyph(cx, cell_texture(2, cells[i].first, cells[i].second), static_cast<double>(pen), b.y + kTextDy, 128);
        pen += advs[i];
    }
}

// ------------------------------------------------------------------ one label
void HomeArt::label_draws(int64_t L, int64_t first, const HomeState& st, const GpuTexture& fb, std::vector<GsDraw>& out,
                          const EndGamePopup* popup, const evpopup::EventPopup* ev,
                          const evpopup::SeqLens* ev_lens) const {
    if (L < first) return;  // before the first HOME draw the frame is black (the caller)
    if (st.fade_k > HomeTimeline::kFadeLen) return;  // after the OK-fade: black, GARAGE placeholder (home.md 10.7)
    const bool has_popup = popup != nullptr && popup->active();
    const bool has_ev = ev != nullptr && ev->active();
    if (has_popup && popup->leave_at >= 0 && L - popup->leave_at > HomeTimeline::kFadeLen) return;  // black before mode select
    const bool no_car = !save().night() && game::no_car_yet(save());
    Ctx cx;
    cx.L = L;
    cx.first = first;
    cx.st = st;
    if (has_popup || has_ev) cx.st.hl_visible = false;  // icon row gold light is off while a popup is shown
    cx.cursor = st.cursor;
    cx.ip = icons_pkg_;
    cx.n8 = n8_;
    cx.night = save().night();
    cx.show = (L - first - 1) >= kTextShowC;
    cx.fb = &fb;
    cx.out = &out;
    overrides(cx);
    walk(cx, kTocBackdrop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (cx.show) texts_19329(cx);
    walk(cx, icons_pkg_, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (cx.show) texts_icons(cx);
    if (cx.show && !no_car) car_block(cx);
    walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    help_panel(cx);
    if (has_popup || has_ev || no_car) cx.ov[{kTocHelp, 0}][kPropBank] = 1.0;  // SELECT / SHORT CUT MENU greyed
    if (has_ev) cx.ov[{kTocHelp, 2}][kPropBank] = 1.0;  // CANCEL greyed during event popup
    walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    help_text(cx);
    cp_text(cx);
    // fade-in overlay: A = int(128 (20 - c) / 20) for c = 1..18, c = L - first + 1
    const int64_t c = L - first + 1;
    if (c >= 1 && c < kFadeLen - 1) emit_black(cx, static_cast<int>(128.0 * (kFadeLen - c) / static_cast<double>(kFadeLen)));
    if (has_ev && ev_lens != nullptr) {
        evpopup::EventPopupArt::draw(*this, cx, L, *ev, *ev_lens);
        return;
    }
    if (has_popup) {
        // Common YES / NO popup (TOC 19307, loaded by ShopArt::load into pk_).
        constexpr uint32_t kTocAsk = 19307, kAskText = 35;
        constexpr int kSeqAskIn = 0xA, kSeqAskOut = 0xB;
        constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8, kMsgEndAsk1 = 0xA00, kMsgEndAsk2 = 0xA01;
        const bool closing = popup->dlg_out >= 0;
        const int64_t pc = L - (closing ? popup->dlg_out : popup->dlg_from);
        play_seq(cx, kTocAsk, closing ? kSeqAskOut : kSeqAskIn, pc, false);
        const bool texts = !closing && pc >= popup->ask_in;
        const bool show_light = texts && popup->leave_at < 0;
        const modesel::MotionSeq& bsq = seqs_.at(kSeqBlink);
        const double ask_bl = bsq.value(0, kPropAlpha, std::max<int64_t>(L - popup->blink_from, 0) % (static_cast<int64_t>(bsq.length) + 1), 1.0);
        for (int i = 0; i < 2; ++i) {
            cx.ov[{kTocAsk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = (show_light && popup->cursor == i) ? ask_bl : 0.0;
        }
        walk(cx, kTocAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (texts) {
            garage::TestRunArt::Boxes boxes;
            garage::TestRunArt::collect_boxes(*this, kTocAsk, -1, 0.0, 0.0, boxes);
            garage::TestRunArt::text_at(*this, cx, kTocAsk, boxes, 0, kMsgYes, 2);
            garage::TestRunArt::text_at(*this, cx, kTocAsk, boxes, 1, kMsgNo, 2);
            const uint32_t msg_id = popup->state == EndGamePopup::State::kAsk2 ? kMsgEndAsk2 : kMsgEndAsk1;
            garage::TestRunArt::question(*this, cx, kTocAsk, boxes, msg_id, kAskText);
        }
        if (popup->leave_at >= 0 && L > popup->leave_at) emit_black(cx, modesel::sub_fade_alpha(L - popup->leave_at));
        return;
    }
    // OK-fade (select -> HOME rule, home.md 10.7): A = floor(128 k / 40), k = L - Lp, black from k = 40.
    if (st.fade_k >= 1) emit_black(cx, modesel::sub_fade_alpha(st.fade_k));
}

}  // namespace home
