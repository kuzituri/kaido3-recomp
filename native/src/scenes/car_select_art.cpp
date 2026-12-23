#include "scenes/car_select_art.h"

#include <algorithm>
#include <map>

#include "scenes/garage_state.h"
#include "scenes/test_run_art.h"

namespace garage {
namespace {

constexpr uint32_t kTocCars = 19324;      // number, arrows and dots
constexpr uint32_t kTocList = 19427;      // R1 CAR LIST, PLAYER'S CAR
constexpr uint32_t kTocMenu = 19428;      // CHANGE CAR, STATE CAR
constexpr uint32_t kTocNames = 19448;     // the name of each car as a picture
constexpr uint32_t kTocLoading = 19705;   // ring, title and cover
constexpr uint32_t kTocPopup = 19307, kTocHeader = 19301, kTocHelp = 19241;
constexpr int kSeqBlink = 0, kSeqArrows = 0x2B, kSeqName = 0x2C, kSeqDotsIn = 0x2D, kSeqDotsOut = 0x2E, kSeqList = 0xDA;
constexpr int kSeqMenuIn = 0xDB, kSeqMenuOut = 0xDC, kSeqPopupIn = 0xA, kSeqPopupOut = 0xB;
constexpr int kSeqLoadIn = 0x357, kSeqLoadOut = 0x358, kSeqLoad = 0x359;
constexpr uint32_t kCoverPart = 10;
constexpr int64_t kLoadInLen = 17, kLoadDelay = 1;
constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr uint32_t kNumberBox = 45, kArrows = 46, kEndCaps = 47;
constexpr uint32_t kLitDot0 = 4, kDot0 = 24;
constexpr int kDots = 20;
constexpr uint32_t kMenuIcon0 = 6, kMenuLight0 = 4, kMenuBox = 8;
constexpr uint32_t kMsgMenu = 0xE15, kMsgYes = 0x2C7, kMsgNo = 0x2C8, kMsgAsk = 0xE3D;
constexpr double kDisabledAlpha = 0.3;
constexpr int64_t kBlinkLabels = 31;
constexpr int64_t kPopupTexts = 26;       // the texts of the popup, from its first label
constexpr int kLatin = 2, kKanji = 1;

}  // namespace

void CarSelectArt::ui(const home::HomeArt& kit, int64_t L, const CarSelectView& v, const GpuTexture& fb,
                      std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.car_pkid = 19305;
    cx.car_index = v.index;
    cx.fb = &fb;
    cx.out = &out;
    const auto alpha = [&](uint32_t pk, uint32_t p, double a) { cx.ov[{pk, p}][kPropAlpha] = a; };
    const auto show = [&](uint32_t pk) { kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true); };
    const double blink = kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, L >= v.blink ? (L - v.blink) % kBlinkLabels : 0, 1.0);
    const auto latin = [&](uint32_t pk, uint32_t part, const std::vector<uint32_t>& codes) {
        std::vector<int> advs;
        for (uint32_t c : codes) advs.push_back(kit.adv(c));
        kit.line(cx, codes, advs, kit.box(pk, part), 32, 16, 0, kLatin, 0);
    };

    cx.frame_ov[{kTocNames, 0}] = kit.car(v.index).car_id;
    kit.play_seq(cx, kTocNames, kSeqName, std::max<int64_t>(L - v.logo, 0), false);
    alpha(kTocNames, 1, 0.0);
    show(kTocNames);

    if (v.cars >= 0) {
        const int64_t c = std::max<int64_t>(L - v.cars, 0);
        const bool leaving = v.cars_out >= 0;
        kit.play_seq(cx, kTocCars, leaving ? kSeqDotsOut : kSeqDotsIn, leaving ? L - v.cars_out : c, false);
        const int count = std::min(kit.save().owned_cars(), kDots);
        for (int i = 0; i < kDots; ++i) {
            const uint32_t n = static_cast<uint32_t>(i);
            alpha(kTocCars, kLitDot0 + n, i == v.index && !leaving && L >= v.blink ? blink : 0.0);
            if (i >= count || v.index < 0) alpha(kTocCars, kDot0 + n, 0.0);
        }
        alpha(kTocCars, kDot0 + kDots, 0.0);   // the next dot of a longer list
        alpha(kTocCars, kEndCaps, 0.0);
        const modesel::MotionSeq& arrows = kit.seqs_.at(kSeqArrows);
        alpha(kTocCars, kArrows, arrows.value(2, kPropAlpha, c % (static_cast<int64_t>(arrows.length) + 1), 1.0));
        show(kTocCars);
        // "No. 1/ 20", or dashes for the rival car.
        const auto two = [](int n, std::vector<uint32_t>& to) {
            to.push_back(n < 10 ? 0u : 1u + static_cast<uint32_t>(n / 10 % 10));
            to.push_back(1u + static_cast<uint32_t>(n % 10));
        };
        std::vector<uint32_t> no = {50, 77, 23};
        if (v.index >= 0) {
            two(v.index + 1, no);
            no.insert(no.end(), {24, 0});
            two(kit.save().owned_cars(), no);
        } else {
            no.insert(no.end(), {22, 22, 24, 0, 22, 22});
        }
        latin(kTocCars, kNumberBox, no);
        kit.play_seq(cx, kTocList, kSeqList, c, true);
        if (!v.is_current) alpha(kTocList, 1, 0.0);
        show(kTocList);
    }

    if (v.menu >= 0) {
        const bool leaving = v.menu_out >= 0;
        kit.play_seq(cx, kTocMenu, leaving ? kSeqMenuOut : kSeqMenuIn, std::max<int64_t>(L - (leaving ? v.menu_out : v.menu), 0), false);
        const bool open = !leaving && L >= v.menu + kCarSelMenuIn;
        for (uint32_t i = 0; i < 2; ++i)
            alpha(kTocMenu, kMenuLight0 + i, open && v.popup < 0 && static_cast<int>(i) == v.menu_cursor ? blink : 0.0);
        if (!v.can_change) alpha(kTocMenu, kMenuIcon0, kDisabledAlpha);
        show(kTocMenu);
        if (open) latin(kTocMenu, kMenuBox, kit.msg(kMsgMenu + static_cast<uint32_t>(v.menu_cursor)));
    }

    kit.car_block(cx);

    if (v.popup >= 0) {
        const bool leaving = v.popup_out >= 0;
        const int64_t c = L - (leaving ? v.popup_out : v.popup);
        kit.play_seq(cx, kTocPopup, leaving ? kSeqPopupOut : kSeqPopupIn, c, false);
        const bool texts = !leaving && c >= kPopupTexts;
        for (int i = 0; i < 2; ++i) alpha(kTocPopup, 8 + static_cast<uint32_t>(i), texts && v.popup_cursor == i ? blink : 0.0);
        show(kTocPopup);
        if (texts) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocPopup, -1, 0.0, 0.0, boxes);
            TestRunArt::text_at(kit, cx, kTocPopup, boxes, 0, kMsgYes, kLatin);
            TestRunArt::text_at(kit, cx, kTocPopup, boxes, 1, kMsgNo, kLatin);
            TestRunArt::question(kit, cx, kTocPopup, boxes, kMsgAsk);
        }
    }

    show(kTocHeader);
    kit.cp_text(cx);
    kit.help_panel(cx);
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off, as in GARAGE
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    int pen = 24;
    for (uint32_t code : kit.msg(v.help)) {
        kit.emit_glyph(cx, kit.cell_texture(kKanji, code, 0), pen, 393, 128);
        pen += code < 130 ? 11 : 22;
    }
    if (v.fade_in >= 0 && L - v.fade_in + 1 < kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - (L - v.fade_in) - 1) / kFadeInLen));
    if (v.fade_out >= 0 && L > v.fade_out) kit.emit_black(cx, static_cast<int>(128 * std::min(L - v.fade_out, kCancelFade) / kCancelFade));
}

void CarSelectArt::loading(const home::HomeArt& kit, int64_t L, int64_t from, int64_t ready, const GpuTexture& fb,
                           std::vector<GsDraw>& out, bool cover, bool grown) const {
    const int64_t c = grown ? L - from + kLoadInLen + 1 : ready >= 0 ? std::max<int64_t>(L - from - kLoadDelay, L < from ? -1 : 0) : L - from - kLoadDelay;   // a car that is ready at once has its cover at once
    if (c < 0 || (ready >= 0 && L >= ready + kLoadingOutLen)) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;
    kit.play_seq(cx, kTocLoading, kSeqLoadIn, c, false);
    if (c > kLoadInLen) kit.play_seq(cx, kTocLoading, kSeqLoad, c - kLoadInLen, true);
    if (ready >= 0 && L >= ready) kit.play_seq(cx, kTocLoading, kSeqLoadOut, L - ready, false);
    if (!cover) cx.ov[{kTocLoading, kCoverPart}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocLoading, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

double CarSelectArt::cover_alpha(const home::HomeArt& kit, int64_t t) const {
    if (t < 0 || t >= kLoadingOutLen) return t < 0 ? 1.0 : 0.0;
    home::HomeArt::Ctx cx;
    kit.play_seq(cx, kTocLoading, kSeqLoadOut, t, false);
    return cx.ov[{kTocLoading, kCoverPart}][kPropAlpha];
}

}  // namespace garage
