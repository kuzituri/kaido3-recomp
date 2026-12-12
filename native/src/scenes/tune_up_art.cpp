#include "scenes/tune_up_art.h"

namespace garage {
namespace {

constexpr uint32_t kTocTuneUp = 19556;   // instance 0x151: the icon row (tune_up.md 8.2)
constexpr uint32_t kTocHeader = 19301;   // top info panel (shared with HOME)
constexpr uint32_t kTocHelp = 19241;     // help bar (shared with HOME)
constexpr int kSeqIcons = 0x1E5;         // slot 0: icons + highlight entry, 33 labels (tune_up.md 8.5)
constexpr uint32_t kTitleObj = 18, kBarObj = 19;  // seq 0x1E6 tracks (alpha keys end at 0.8 / 1.0)
constexpr double kTitleAlpha = 0.8, kBarAlpha = 1.0;
constexpr int kSeqBlink = 0;             // highlight blink (period 31), as GARAGE / HOME
constexpr int kPropAlpha = 15;
constexpr uint32_t kHlPart0 = 7;         // group 2 (5 highlight frames): parts 7..11, row n = 7 + n (package dump)
constexpr uint32_t kLabelBoxPart = 17;   // text box p17 (kind left, x 32, y 249, 192 x 16)
constexpr uint32_t kLabelMsg0 = 0xB14;   // header label = message 0xB14 + row (SETTING .. TEST RUN)
constexpr uint32_t kHelpMsg0 = 0xB19;    // help line = message 0xB19 + row
constexpr int kLabelFont = 2;            // Latin atlas 19072 (as GARAGE / HOME labels)
constexpr int kHelpFont = 1;             // kanji / kana font 19068
constexpr int kHelpX = 24, kHelpY = 394; // help text pen (as GARAGE)
constexpr int kTextDy = 1;               // glyph cell top = box y + 1 (home_art.cpp rule)

}  // namespace

void TuneUpArt::ui(const home::HomeArt& kit, int64_t L, int64_t build, const TuneUpState& st, const GpuTexture& fb,
                   std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = build;
    cx.cursor = st.cursor;
    cx.show = st.ui_visible;
    cx.fb = &fb;
    cx.out = &out;

    // Entry: icons, highlight frames and their second frames (slot 0), title word and bar (slot 1), from the build label.
    if (L >= build) {
        kit.play_seq(cx, kTocTuneUp, kSeqIcons, L - build, false);
        // Title word / bar: the oracle shows them at their final alpha from one label on (no fade; measured on the bar
        // strip, state step between F2409 and F2411), so the seq 0x1E6 tracks (objs 18, 19 alpha) are set to their last keys.
        const bool bar = L >= build;
        cx.ov[{kTocTuneUp, kTitleObj}][kPropAlpha] = bar ? kTitleAlpha : 0.0;
        cx.ov[{kTocTuneUp, kBarObj}][kPropAlpha] = bar ? kBarAlpha : 0.0;
    }
    // Highlight: child n of group 2 carries the blink alpha (phase reset at each move), the others are hidden.
    for (uint32_t i = 0; i < static_cast<uint32_t>(kTuneItems); ++i) cx.ov[{kTocTuneUp, kHlPart0 + i}][kPropAlpha] = 0.0;
    if (st.ui_visible && !st.hl_off && st.blink_origin >= 0) {
        const int64_t k = (st.blink_L - st.blink_origin) % kTuneBlinkPeriod;
        const double v = kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, k, 1.0);
        cx.ov[{kTocTuneUp, kHlPart0 + static_cast<uint32_t>(st.cursor)}][kPropAlpha] = v;
    }
    kit.walk(cx, kTocTuneUp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Header label (box p17) = message 0xB14 + row, written once the highlight is shown (as the GARAGE label).
    if (st.ui_visible) {
        const std::vector<uint32_t> codes = kit.msg(kLabelMsg0 + static_cast<uint32_t>(st.cursor));
        std::vector<int> advs;
        for (uint32_t c : codes) advs.push_back(kit.adv(c));
        kit.line(cx, codes, advs, kit.box(kTocTuneUp, kLabelBoxPart), 32, 16, kTextDy, kLabelFont, 0);
    }

    // Top info panel (header 19301, money) and the help bar (19241 + help text, message 0xB19 + row).
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    kit.help_panel(cx);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    int pen = kHelpX;
    for (uint32_t code : kit.msg(kHelpMsg0 + static_cast<uint32_t>(st.cursor))) {
        kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
        pen += code < 130 ? 11 : 22;
    }
}

}  // namespace garage
