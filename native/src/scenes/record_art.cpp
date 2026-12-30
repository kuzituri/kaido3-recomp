#include "scenes/record_art.h"

#include <algorithm>

#include "formats/toc.h"
#include "scenes/info_screens.h"
#include "scenes/info_text.h"

namespace record {
namespace {

using garage::InfoText;

constexpr uint32_t kTocHelp = 19241, kTocBack = 19308, kTocMenu = 19309, kTocSub = 19310;
constexpr int kSeqBlink = 0, kSeqBackIn = 0xD, kSeqBack = 0xE, kSeqMenuIn = 0xF, kSeqMenuTitle = 0x10, kSeqMenuOut = 0x11, kSeqSubIn = 0x12, kSeqSubOut = 0x13;
constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr int64_t kOver = 1000;
constexpr uint32_t kPoints = 17, kMenuLabel = 23, kMenuHighlights = 9, kSubHighlights = 8;
constexpr double kSubTextX = 56.0, kSubTextY = 269.0;   // group 18 of 19310
constexpr uint32_t kMsgItem = 0xA27, kMsgHelp = 0xA2E, kMsgPrepare = 0xA35, kMsgRanking = 0x356, kMsgHelpPrepare = 0xA36, kMsgHelpRanking = 0xA39,
                   kMsgLeave = 0xA3A, kMsgSave = 0xA01, kMsgPoints = 0x326;
constexpr int kHelpX = 24, kHelpY = 393, kHelpFont = 1;
constexpr int kPointsAt = 0xEC68;

}  // namespace

bool RecordArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBack, kTocMenu, kTocSub}) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "RECORD CHALLENGE package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void RecordArt::draw(const home::HomeArt& kit, int64_t L, const Record& v, const GpuTexture& fb, std::vector<GsDraw>& out) {
    using Page = Record::Page;
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= kFadeOut) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;
    const auto put = [&](uint32_t pk, uint32_t part, const InfoText::Glyphs& text, double x = 0.0, double y = 0.0) {
        InfoText::put(kit, cx, pk, part, x, y, text, InfoText::font_of(kit, pk, part));
    };
    const auto blink = [&] {
        const modesel::MotionSeq& sq = kit.seqs_.at(kSeqBlink);
        return sq.value(0, kPropAlpha, std::max<int64_t>(L - v.blink, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    const bool sub = v.page == Page::kSub, out_now = v.out >= 0 && L > v.out;
    const bool open = L > v.page_from + v.length_in() && v.out < 0 && (v.leave < 0 || L <= v.leave);
    const int64_t in = L - v.page_from + 1;

    const int64_t since = L - v.first;   // the backdrop starts with the screen
    kit.play_seq(cx, kTocBack, kSeqBackIn, since, false, true);
    kit.play_seq(cx, kTocBack, kSeqBack, since - 1, true, true);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const int points = kit.save().usable() ? static_cast<int16_t>(kit.save().u8(kPointsAt) | kit.save().u8(kPointsAt + 1) << 8) : 0;
    if (since > 60) put(kTocBack, kPoints, InfoText::message(kit, kMsgPoints, {points}));

    // The menu; under the sub menu only its name plate is left.
    const bool menu_in = v.page == Page::kMenu && !v.still && !out_now;
    kit.play_seq(cx, kTocMenu, kSeqMenuIn, menu_in ? in : kOver, false, true);
    kit.play_seq(cx, kTocMenu, kSeqMenuTitle, menu_in && v.page_from <= v.first + 1 ? in : kOver, false, true);
    if (sub) kit.play_seq(cx, kTocMenu, kSeqMenuOut, kOver, false, true);
    else if (v.page == Page::kMenu && out_now && v.next == Page::kSub) kit.play_seq(cx, kTocMenu, kSeqMenuOut, L - v.out - 1, false, true);
    for (uint32_t i = 0; i < Record::kItems; ++i)
        cx.ov[{kTocMenu, kMenuHighlights + i}][kPropAlpha] = v.page == Page::kMenu && open && static_cast<int>(i) == v.item ? blink() : 0.0;
    kit.walk(cx, kTocMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.page != Page::kMenu || v.still || out_now || v.page_from > v.first + 1 || L > v.page_from + v.length_in())
        put(kTocMenu, kMenuLabel, InfoText::message(kit, kMsgItem + static_cast<uint32_t>(v.item)));
    if (sub) {
        kit.play_seq(cx, kTocSub, out_now ? kSeqSubOut : kSeqSubIn, out_now ? L - v.out - 1 : in, false, true);
        for (uint32_t i = 0; i < 2; ++i) cx.ov[{kTocSub, kSubHighlights + i}][kPropAlpha] = open && static_cast<int>(i) == v.sub ? blink() : 0.0;
        kit.walk(cx, kTocSub, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            put(kTocSub, 0, InfoText::message(kit, kMsgPrepare), kSubTextX, kSubTextY);
            put(kTocSub, 1, InfoText::message(kit, kMsgRanking), kSubTextX, kSubTextY);
        }
    }
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off
    kit.help_panel(cx);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    int pen = kHelpX;
    const uint32_t help = !sub ? kMsgHelp + static_cast<uint32_t>(v.item) : v.sub == 0 ? kMsgHelpPrepare + static_cast<uint32_t>(v.item) : kMsgHelpRanking;
    for (uint32_t code : kit.msg(help)) {
        kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
        pen += code < 130 ? 11 : 22;
    }
    if (v.asking()) garage::InfoArt::popup_yes_no(kit, cx, v.page_from, out_now ? v.out : -1, v.ask, v.blink, v.page == Page::kLeave ? kMsgLeave : kMsgSave);
    const int64_t c = L - v.first + 1;
    if (c < kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - c) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
}

}  // namespace record
