#include "scenes/doll_art.h"

#include <algorithm>
#include <cmath>

#include "formats/toc.h"
#include "scenes/info_text.h"

namespace doll {
namespace {

using garage::InfoText;
using garage::TextArg;

// Packages
constexpr uint32_t kTocDoll = 19513;     // instance 0x143
constexpr uint32_t kTocHeader = 19301;   // common header
constexpr uint32_t kTocHelp = 19241;     // common help bar
constexpr uint32_t kTocNotice = 19306;   // OK-only popup (instance 6)

// Sequences
constexpr int kSeqBlink = 0;
constexpr int kSeqEntry = 0x195;
constexpr int kSeqExit = 0x196;
constexpr int kSeqArtA = 0x197;
constexpr int kSeqArtB = 0x3B4;
constexpr int kSeqNoticeIn = 0x8;
constexpr int kSeqNoticeOut = 0x9;

// Node properties
constexpr int kPropAlpha = 15, kPropBank = 23;

// Help bar (same as GARAGE)
constexpr int kHelpFont = 1, kHelpX = 24, kHelpY = 393;

// Messages
constexpr uint32_t kMsgDollName0 = 0xE74;   // 0..3 FINE/CLOUDY/RAINY/STORMY, 4 = 0xE78 NO
constexpr uint32_t kMsgDollWord = 0xE79;    // "DOLL"
constexpr uint32_t kMsgPair = 0x35F;        // "{arg} {arg}"
constexpr uint32_t kNoticeText = 17;

// FUN_00256830: art index k for doll 0..4 (FINE, CLOUDY, RAINY, STORMY, NONE).
int art_index(int doll_id) {
    static constexpr int kMap[5] = {1, 0, 3, 4, 2};
    return kMap[std::clamp(doll_id, 0, 4)];
}

uint32_t doll_name_msg(int doll_id) {
    return kMsgDollName0 + static_cast<uint32_t>(std::clamp(doll_id, 0, 4));
}

}  // namespace

bool DollArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocDoll, kTocNotice}) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "DOLL package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void DollArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto seq_len = [&](int seq, int64_t fallback) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fallback;
    };
    lens.entry = seq_len(kSeqEntry, lens.entry);
    lens.exit = seq_len(kSeqExit, lens.exit);
    lens.art_a = seq_len(kSeqArtA, lens.art_a);
    lens.art_b = seq_len(kSeqArtB, lens.art_b);
    lens.notice_in = seq_len(kSeqNoticeIn, lens.notice_in);
    lens.notice_out = seq_len(kSeqNoticeOut, lens.notice_out);
}

double DollArt::blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const modesel::MotionSeq& sq = kit.seqs_.at(seq);
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

bool DollArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
    const UiPackage& pk = kit.pkg(pkid);
    const UiComp* row = pk.comp_of(gid);
    if (row == nullptr) return false;
    for (uint32_t p = row->first; p < row->first + row->n; ++p) {
        if (p == part) return true;
        int type = 0;
        uint32_t idx = 0;
        pk.part(p, type, idx);
        if (type != 1 || !origin(kit, pkid, part, static_cast<int>(pk.groups[idx].id), x, y)) continue;
        x += pk.groups[idx].x;
        y += pk.groups[idx].y;
        return true;
    }
    return false;
}

void DollArt::put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                      const std::vector<TextArg>& args, int bank, int alpha) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    InfoText::put(kit, cx, pk, part, x, y, InfoText::message(kit, mid, args, bank), InfoText::font_of(kit, pk, part), alpha);
}

void DollArt::question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                       const std::vector<TextArg>& args) {
    constexpr int kLine = 22;
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    const home::HomeArt::Box b = kit.box(pk, part);
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : InfoText::message(kit, mid, args)) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    y += (b.h - kLine * static_cast<int>(lines.size())) / 2;
    for (const InfoText::Glyphs& line : lines) {
        InfoText::put(kit, cx, pk, part, x + std::floor((b.w - InfoText::width(kit, line, InfoText::kBig)) / 2.0), y, line, InfoText::kBig);
        y += kLine;
    }
}

void DollArt::draw(const home::HomeArt& kit, int64_t L, const Doll& v, const SeqLens& lens,
                   const GpuTexture& fb, std::vector<GsDraw>& out) {
    if (L < v.first) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;

    const bool leaving = v.leave_at >= 0;
    const bool on_popup = v.state == Doll::State::kPopup;
    const bool show_texts = !leaving && v.entry_done(L, lens);
    const bool show_light = show_texts && !on_popup && v.fade_out_at < 0;

    // Entry sequence (0x195) and optional exit sequence (0x196).
    kit.play_seq(cx, kTocDoll, kSeqEntry, L - v.entry_from, false, true);
    if (leaving) kit.play_seq(cx, kTocDoll, kSeqExit, L - v.leave_at - 1, false, true);

    // Art crossfade (0x197, 0x3B4): group 6 (p24, p25) = previous, group 7 (p26, p27) = current.
    const int k_prev = art_index(v.prev_doll);
    const int k_cur = art_index(v.cursor_doll());
    cx.frame_ov[{kTocDoll, 24u}] = static_cast<uint32_t>(7 + 2 * k_prev);
    cx.frame_ov[{kTocDoll, 25u}] = static_cast<uint32_t>(8 + 2 * k_prev);
    cx.frame_ov[{kTocDoll, 26u}] = static_cast<uint32_t>(7 + 2 * k_cur);
    cx.frame_ov[{kTocDoll, 27u}] = static_cast<uint32_t>(8 + 2 * k_cur);
    // The new art lies opaque over the old one, which fades out below it: nothing of the old one is ever seen.
    cx.ov[{kTocDoll, 24u}][kPropAlpha] = 0.0;
    cx.ov[{kTocDoll, 25u}][kPropAlpha] = 0.0;

    // Icons (p7..p11), frames (p17..p21), placed marks (p0..p4, object 28), cursor highlight (p12..p16, object 36).
    const int placed_idx = v.placed_pos();
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    for (int i = 0; i < 5; ++i) {
        const uint32_t u = static_cast<uint32_t>(i);
        if (i < v.count) {
            const int d = v.items[u];
            cx.frame_ov[{kTocDoll, 7u + u}] = static_cast<uint32_t>(d + 2);
        } else {
            cx.ov[{kTocDoll, 7u + u}][kPropAlpha] = 0.0;
            cx.ov[{kTocDoll, 17u + u}][kPropAlpha] = 0.0;
        }
        cx.ov[{kTocDoll, u}][kPropAlpha] = (show_texts && i == placed_idx) ? 1.0 : 0.0;
        cx.ov[{kTocDoll, 12u + u}][kPropAlpha] = (show_light && i == v.cursor) ? bl : 0.0;
    }

    kit.walk(cx, kTocDoll, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    if (show_texts) {
        const int cur_doll = v.cursor_doll();
        const TextArg word_doll = InfoText::message(kit, kMsgDollWord);
        const TextArg cur_name = InfoText::message(kit, doll_name_msg(cur_doll));
        const TextArg placed_name = InfoText::message(kit, doll_name_msg(v.placed));
        put_msg(kit, cx, kTocDoll, 29u, kMsgPair, {cur_name, word_doll}, 0);
        put_msg(kit, cx, kTocDoll, 30u, kMsgPair, {placed_name, word_doll}, 0);
        put_msg(kit, cx, kTocDoll, 31u, kMsgPair, {cur_name, word_doll}, 3);
    }

    // Header (19301) and help bar (19241), as in GARAGE.
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    kit.help_panel(cx);
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    const uint32_t help = v.help_msg();
    if (help != 0) {
        int pen = kHelpX;
        for (uint32_t code : kit.msg(help)) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }

    // Popup 19306 drawn above everything.
    if (on_popup) {
        const bool closing = v.dlg_out >= 0;
        const int64_t c = L - (closing ? v.dlg_out : v.dlg_from);
        kit.play_seq(cx, kTocNotice, closing ? kSeqNoticeOut : kSeqNoticeIn, c, false);
        kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!closing && c >= lens.notice_in) {
            std::vector<TextArg> args;
            const int arg_doll = v.popup_arg_doll();
            if (arg_doll >= 0) args.push_back(InfoText::message(kit, doll_name_msg(arg_doll)));
            args.push_back(InfoText::message(kit, kMsgDollWord));
            question(kit, cx, kTocNotice, kNoticeText, v.popup_msg(), args);
        }
    }

    // Fade on doll change: 40 out, 20 in.
    if (v.fade_out_at >= 0) {
        const int64_t k = std::clamp<int64_t>(L - v.fade_out_at, 0, kFadeOut);
        kit.emit_black(cx, static_cast<int>(128 * k / kFadeOut));
    } else if (v.fade_in_from >= 0) {
        const int64_t c = L - v.fade_in_from;
        if (c < kFadeInLen) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - c) / kFadeInLen));
    }
}

}  // namespace doll
