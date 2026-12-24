#include "scenes/tune_up_art.h"

#include <algorithm>
#include <cmath>

#include "scenes/info_text.h"

namespace garage {
namespace {

constexpr uint32_t kTocTuneUp = 19556;   // instance 0x151: the icon row (tune_up.md 8.2)
constexpr uint32_t kTocSub = 19568;      // instance 0x15F: PARTS LIBRARY sub list (tune_up.md 8.3)
constexpr uint32_t kTocNotice = 19306;   // OK-only dialog (instance 6)
constexpr uint32_t kTocHeader = 19301;   // top info panel (shared with HOME)
constexpr uint32_t kTocHelp = 19241;     // help bar (shared with HOME)

constexpr int kSeqIcons = 0x1E5;         // slot 0: icons + highlight entry, 33 labels (tune_up.md 8.5)
constexpr int kSeqIconsOut = 0x1E7;      // slot 2: icons exit, 17 labels
constexpr int kSeqSlideUp = 0x1E8;       // slot 3: title + label bar slide up, 10 labels
constexpr int kSeqSlideDown = 0x1E9;     // slot 4: title + label bar slide back down, 10 labels
constexpr int kSeqSubIn = 0x216;         // 19568 slot 0: plates entry, 18 labels
constexpr int kSeqSubOut = 0x217;        // 19568 slot 1: plates exit, 18 labels
constexpr int kSeqNoticeIn = 0x8;        // 19306 in, 17 labels
constexpr int kSeqNoticeOut = 0x9;       // 19306 out, 15 labels

constexpr uint32_t kTitleObj = 18, kBarObj = 19;  // seq 0x1E6 tracks (alpha keys end at 0.8 / 1.0)
constexpr double kTitleAlpha = 0.8, kBarAlpha = 1.0;
constexpr int kSeqBlink = 0;             // highlight blink (period 31), as GARAGE / HOME
constexpr int kPropY = 3, kPropAlpha = 15, kPropBank = 23;
constexpr uint32_t kHlPart0 = 7;         // group 2 (5 highlight frames): parts 7..11, row n = 7 + n (package dump)
constexpr uint32_t kSubLightGroup = 28;  // 19568 group 4: three highlight bars (group 8 = the plates)
constexpr uint32_t kLabelBoxPart = 17;   // text box p17 (kind left, x 32, y 249, 192 x 16)
constexpr uint32_t kNoticeTextPart = 17; // 19306 text box
constexpr uint32_t kLabelMsg0 = 0xB14;   // header label = message 0xB14 + row (SETTING .. TEST RUN)
constexpr uint32_t kHelpMsg0 = 0xB19;    // help line = message 0xB19 + row
constexpr uint32_t kSubRowMsg0 = 0xDDD;  // EQUIPMENT, SCRAP PARTS, TAKE OFF PARTS
constexpr uint32_t kSubHelpMsg0 = 0xDE0; // sub menu help line = 0xDE0 + row
constexpr int kLabelFont = 2;            // Latin atlas 19072 (as GARAGE / HOME labels)
constexpr int kHelpFont = 1;             // kanji / kana font 19068
constexpr int kHelpX = 24, kHelpY = 393; // help text pen (as GARAGE)
constexpr int kTextDy = 0;               // glyph cell top = text box y

}  // namespace

bool TuneUpArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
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

void TuneUpArt::light_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int active_idx, double a) {
    const UiPackage& pk = kit.pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(part_no, type, idx);
    if (type != 1) return;
    const UiComp* row = pk.comp_of(static_cast<int>(pk.groups[idx].id));
    if (row == nullptr) return;
    for (uint32_t i = 0; i < row->n; ++i) {
        cx.ov[{pkid, row->first + i}][kPropAlpha] = static_cast<int>(i) == active_idx ? a : 0.0;
    }
}

void TuneUpArt::question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid) {
    constexpr int kLine = 22;
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    const home::HomeArt::Box b = kit.box(pk, part);
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : InfoText::message(kit, mid)) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    y += (b.h - kLine * static_cast<int>(lines.size())) / 2;
    for (const InfoText::Glyphs& line : lines) {
        InfoText::put(kit, cx, pk, part, x + std::floor((b.w - InfoText::width(kit, line, InfoText::kBig)) / 2.0), y, line, InfoText::kBig);
        y += kLine;
    }
}

void TuneUpArt::ui(const home::HomeArt& kit, int64_t L, int64_t build, const TuneUpState& st, const GpuTexture& fb,
                   std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = build;
    cx.cursor = st.cursor;
    cx.show = st.ui_visible;
    cx.fb = &fb;
    cx.out = &out;

    const bool in_sub = st.sub_mode != TuneUpSub::kIcons;
    const bool sub_exiting = st.sub_mode == TuneUpSub::kExit;
    // The help bar belongs to the sub menu from the end of the icons' exit to the end of the plates' exit.
    const bool sub_help = in_sub && (sub_exiting ? L <= st.sub_exit_from + kTuneSubPlatesOut : st.sub_return || L >= st.sub_from + kTuneSubIconsOut);

    // 19556 (icon row, title word and name bar)
    if (L >= build) {
        if (in_sub && !sub_exiting) {
            if (st.sub_return) {
                kit.play_seq(cx, kTocTuneUp, kSeqIconsOut, kTuneSubIconsOut, false, true);
                kit.play_seq(cx, kTocTuneUp, kSeqSlideUp, kTuneSubSlide, false, true);
            } else {
                kit.play_seq(cx, kTocTuneUp, kSeqIcons, kTuneInputC, false, true);
                kit.play_seq(cx, kTocTuneUp, kSeqIconsOut, L - st.sub_from, false, true);
                kit.play_seq(cx, kTocTuneUp, kSeqSlideUp, L - st.sub_from - kTuneSubIconsOut, false, true);
            }
        } else if (sub_exiting) {
            const int64_t t_back = L - (st.sub_exit_from + kTuneSubPlatesOut + 1);
            kit.play_seq(cx, kTocTuneUp, kSeqSlideDown, L - st.sub_exit_from, false, true);
            if (t_back >= 0) kit.play_seq(cx, kTocTuneUp, kSeqIcons, t_back, false, true);
            else kit.play_seq(cx, kTocTuneUp, kSeqIconsOut, kTuneSubIconsOut, false, true);
        } else {
            kit.play_seq(cx, kTocTuneUp, kSeqIcons, L - build, false);
        }
        // Title word / bar: the oracle shows them at their final alpha from one label on (no fade; measured on the bar
        // strip, state step between F2409 and F2411), so the seq 0x1E6 tracks (objs 18, 19 alpha) are set to their last keys.
        const bool bar = L >= build;
        cx.ov[{kTocTuneUp, kTitleObj}][kPropAlpha] = bar ? kTitleAlpha : 0.0;
        cx.ov[{kTocTuneUp, kBarObj}][kPropAlpha] = bar ? kBarAlpha : 0.0;
    }

    // Highlight: child n of group 2 carries the blink alpha (phase reset at each move), the others are hidden.
    for (uint32_t i = 0; i < static_cast<uint32_t>(kTuneItems); ++i) cx.ov[{kTocTuneUp, kHlPart0 + i}][kPropAlpha] = 0.0;
    if (st.ui_visible && !st.hl_off && !st.icon_popup && st.blink_origin >= 0) {
        const int64_t k = (st.blink_L - st.blink_origin) % kTuneBlinkPeriod;
        const double v = kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, k, 1.0);
        cx.ov[{kTocTuneUp, kHlPart0 + static_cast<uint32_t>(st.cursor)}][kPropAlpha] = v;
    }
    kit.walk(cx, kTocTuneUp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Header label (box p17) = message 0xB14 + row. Stays PARTS LIBRARY (0xB16) and slides with the bar in state 1.
    if (in_sub) {
        const double y0 = kit.box(kTocTuneUp, kLabelBoxPart).y;
        double dy = 0.0;
        if (sub_exiting) {
            const modesel::MotionSeq& sq = kit.seqs_.at(kSeqSlideDown);
            const int64_t t = std::clamp<int64_t>(L - st.sub_exit_from, 0, sq.length);
            dy = sq.value(kLabelBoxPart, kPropY, t, y0) - y0;
        } else if (st.sub_return) {
            const modesel::MotionSeq& sq = kit.seqs_.at(kSeqSlideUp);
            dy = sq.value(kLabelBoxPart, kPropY, sq.length, y0) - y0;
        } else {
            const modesel::MotionSeq& sq = kit.seqs_.at(kSeqSlideUp);
            const int64_t t = std::clamp<int64_t>(L - st.sub_from - kTuneSubIconsOut, 0, sq.length);
            dy = sq.value(kLabelBoxPart, kPropY, t, y0) - y0;
        }
        double x = 0.0, y = 0.0;
        origin(kit, kTocTuneUp, kLabelBoxPart, -1, x, y);
        InfoText::put(kit, cx, kTocTuneUp, kLabelBoxPart, x, y + dy, kit.msg(kLabelMsg0 + 2u), InfoText::kLatin);
    } else if (st.ui_visible) {
        const std::vector<uint32_t> codes = kit.msg(kLabelMsg0 + static_cast<uint32_t>(st.cursor));
        std::vector<int> advs;
        for (uint32_t c : codes) advs.push_back(kit.adv(c));
        kit.line(cx, codes, advs, kit.box(kTocTuneUp, kLabelBoxPart), 32, 16, kTextDy, kLabelFont, 0);
    }

    // 19568: PARTS LIBRARY sub menu plates, highlight bar (0x2B), row texts (0xDDD + i, centred).
    bool sub_ready = false;
    if (in_sub) {
        if (sub_exiting) {
            const int64_t t = L - st.sub_exit_from;
            if (t >= 0 && t <= kTuneSubPlatesOut) {
                kit.play_seq(cx, kTocSub, kSeqSubOut, t, false, true);
                light_children(kit, cx, kTocSub, kSubLightGroup, -1, 0.0);
                kit.walk(cx, kTocSub, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            }
        } else {
            const int64_t t = st.sub_return ? (L - build) : (L - st.sub_from - kTuneSubIconsOut);
            if (t >= 0) {
                kit.play_seq(cx, kTocSub, kSeqSubIn, t, false, true);
                sub_ready = t >= kTuneSubPlatesIn;
                const bool show_hl = sub_ready && !st.hl_off && st.sub_mode == TuneUpSub::kMenu;
                const modesel::MotionSeq& sq = kit.seqs_.at(kSeqBlink);
                const double bl = sq.value(0, kPropAlpha, std::max<int64_t>(L - st.sub_blink, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
                light_children(kit, cx, kTocSub, kSubLightGroup, show_hl ? st.sub_row : -1, bl);
                kit.walk(cx, kTocSub, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
                if (sub_ready) {
                    for (uint32_t i = 0; i < static_cast<uint32_t>(kTuneSubItems); ++i) {
                        double x = 0.0, y = 0.0;
                        origin(kit, kTocSub, i, -1, x, y);
                        InfoText::put(kit, cx, kTocSub, i, x, y, InfoText::message(kit, kSubRowMsg0 + i), InfoText::font_of(kit, kTocSub, i));
                    }
                }
            }
        }
    }

    // Top info panel (header 19301, money) and the help bar (19241 + help text).
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    if (sub_help) cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU grey while sub menu is open
    kit.help_panel(cx);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    const uint32_t help_msg = sub_help ? kSubHelpMsg0 + static_cast<uint32_t>(st.sub_row) : kHelpMsg0 + static_cast<uint32_t>(st.cursor);
    {
        int pen = kHelpX;
        for (uint32_t code : kit.msg(help_msg)) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }

    // OK-only popup 19306 (e.g., msg 0xB20 when store is empty, msg 0xB1F for rival car on NUMBER PLATE).
    if (st.sub_mode == TuneUpSub::kPopup || st.icon_popup) {
        const bool leaving = st.popup_out >= 0;
        const int64_t c = L - (leaving ? st.popup_out : st.popup_from);
        kit.play_seq(cx, kTocNotice, leaving ? kSeqNoticeOut : kSeqNoticeIn, c, false);
        kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!leaving && c >= kTunePopupIn && st.popup_msg != 0) {
            question(kit, cx, kTocNotice, kNoticeTextPart, st.popup_msg);
        }
    }
}

}  // namespace garage
