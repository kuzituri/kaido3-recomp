#include "scenes/car_pages_art.h"

#include <algorithm>

#include "scenes/info_text.h"

namespace garage {
namespace {

constexpr uint32_t kTocHeader = 19301, kTocHelp = 19241, kTocBack = 19425, kTocList = 19433, kTocSort = 19434;
constexpr int kSeqBlink = 0, kSeqArrows = 0x2B, kSeqBackIn = 0xF8;
constexpr int kSeqListIn = 0xFC, kSeqDown = 0xFE, kSeqUp = 0xFF, kSeqPlate = 0x100, kSeqSortIn = 0x101, kSeqSortOut = 0x102;
constexpr int kPropY = 3, kPropSy = 13, kPropAlpha = 15, kPropBank = 23;
constexpr int64_t kOver = 1000;   // the entry animation is over
constexpr int kBlue = 4, kRed = 3;

// Parts of 19433.
constexpr uint32_t kArrowUp = 0, kArrowDown = 1, kThumb = 2, kFirstText = 7, kFirstIcon = 55, kRowTexts = 47, kHighlights = 152;
constexpr uint32_t kArrows = 223, kSortPlate = 224, kPageDown = 225, kPageUp = 226, kTexts = 228, kIcons = 229, kLights = 230, kPlates = 231;
constexpr double kTextsX = 108.0, kRowsX = 40.0, kTop = 104.0, kBottom = 384.0;
constexpr double kTrackY = 32.0, kTrackLen = 280.0, kThumbLen = 16.0;
// Parts of 19434.
constexpr uint32_t kSortHighlights = 28;

constexpr uint32_t kMsgName = 0x16, kMsgGrade = 0x142, kMsgKm = 0x30A, kMsgTwo = 0x35F, kMsgSort = 0xE33;
constexpr uint32_t kSortNames[] = {0x349, 0x34A, 0x34B, 0x34D, 0xE32, 0x3BD, 0x377};

}  // namespace

void CarPagesArt::draw(const home::HomeArt& kit, int64_t L, const CarPages& v, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb;
    out.push_back(clear);
    const int64_t gone = v.leave >= 0 ? L - v.leave : v.fading() ? L - v.page_out : 0;
    if (gone >= kCancelFade) return;
    kit.play_seq(cx, kTocBack, kSeqBackIn, L - v.fade_from + 1, false, true);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.sheet) sheet(kit, cx, v);
    else list(kit, cx, v);
    if (v.page == CarPages::Page::kSort) sort_menu(kit, cx, v);
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off, as in GARAGE
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const int64_t in = L - v.fade_from;
    if (in + 1 < kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - in - 1) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kCancelFade));
}

// FUN_002BC770 with FUN_002BB8A0 (texts) and FUN_002BBE80 (icons).
void CarPagesArt::list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const {
    const int64_t L = cx.L;
    const ListView& l = v.list;
    const auto alpha = [&](uint32_t part, double a) { cx.ov[{kTocList, part}][kPropAlpha] = a; };
    const auto show = [&](uint32_t part, bool on) {
        if (!on) alpha(part, 0.0);
    };
    const auto y_of = [&](uint32_t part) {
        const auto& node = cx.ov[{kTocList, part}];
        return node.count(kPropY) != 0 ? node.at(kPropY) : kit.node_default(kTocList, part, kPropY);
    };
    const auto blink = [&](int seq, uint32_t obj, int64_t from) {
        const modesel::MotionSeq& sq = kit.seqs_.at(seq);
        return sq.value(obj, kPropAlpha, std::max<int64_t>(L - from, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    const bool on_list = v.page == CarPages::Page::kList;
    const bool texts = !on_list || L > v.page_from + v.length_in();
    kit.play_seq(cx, kTocList, kSeqListIn, on_list && !v.still ? L - v.page_from + 1 : kOver, false, true);
    kit.play_seq(cx, kTocList, kSeqPlate, std::max<int64_t>(L - v.first, 0), true, true);
    const int moving = l.scrolled(L);
    if (moving >= 0) kit.play_seq(cx, kTocList, l.dir > 0 ? kSeqDown : kSeqUp, moving, false, true);
    const bool marks = on_list && texts && v.leave < 0;
    show(kSortPlate, on_list);
    show(kPageDown, marks && l.cursor < l.total - 1);
    show(kPageUp, marks && l.cursor > 0);
    const int top = l.first() - (moving >= 0 ? l.dir : 0);   // the marks follow when the list stands
    show(kArrowUp, top > 0);
    show(kArrowDown, top + l.lines < l.total);
    alpha(kArrows, marks ? blink(kSeqArrows, 2, l.arrows) : 0.0);
    for (int i = 0; i < l.lines; ++i) alpha(kHighlights + static_cast<uint32_t>(i), marks && i == l.line ? blink(kSeqBlink, 0, l.blink) : 0.0);
    for (uint32_t k = 0; k < 2; ++k) {
        cx.ov[{kTocList, kThumb + k}][kPropSy] = kTrackLen / kThumbLen * std::min(1.0, static_cast<double>(l.lines) / std::max(l.total, 1));
        cx.ov[{kTocList, kThumb + k}][kPropY] = kTrackY + kTrackLen / std::max(l.total, 1) * l.bar(L);
        show(kThumb + k, texts);
    }
    const auto car_at = [&](int i) -> const OwnedCar* {
        const int n = l.entry(i, L);
        return n >= 0 && n < l.total ? &(*v.cars)[static_cast<size_t>(n)] : nullptr;
    };
    for (int i = 0; i <= l.lines; ++i) {
        const uint32_t part = kFirstIcon + 5 * static_cast<uint32_t>(i);
        const OwnedCar* c = car_at(i);
        show(part, texts && c != nullptr && l.entry(i, L) == v.current);
        show(part + 1, c != nullptr && c->paint == -1);
        show(part + 4, texts && c != nullptr);
        if (c == nullptr) continue;
        if (c->paint != -1)
            for (uint32_t k = 0; k < 2; ++k) cx.colour_ov[{kTocList, part + 2 + k}] = c->colour[k];
        cx.frame_ov[{kTocList, part + 4}] = c->drive == 4 ? 0u : static_cast<uint32_t>(c->drive) + 1u;
    }
    const auto group = [&](uint32_t part, int gid) {
        const auto& node = cx.ov[{kTocList, part}];
        const double a = node.count(kPropAlpha) != 0 ? node.at(kPropAlpha) : 1.0;
        kit.walk(cx, kTocList, gid, kRowsX, y_of(part), 1.0, 1.0, a, true);
        alpha(part, 0.0);
    };
    const double text_y = y_of(kTexts);
    const size_t from = cx.out->size();
    group(kPlates, 36);
    group(kLights, 27);
    group(kIcons, 19);
    if (texts) {
        for (int i = 0; i <= l.lines; ++i) {
            const OwnedCar* c = car_at(i);
            if (c == nullptr) continue;
            const uint32_t u = static_cast<uint32_t>(i), part = kFirstText + 5 * u;
            const double row = text_y + y_of(kRowTexts + u);
            const auto put = [&](uint32_t p, const InfoText::Glyphs& g) { InfoText::put(kit, cx, kTocList, part + p, kTextsX, row, g, InfoText::kNarrow); };
            put(0, InfoText::message(kit, static_cast<uint32_t>(c->maker)));
            put(1, InfoText::message(kit, kMsgGrade + c->car, {}, kBlue));
            put(2, InfoText::message(kit, kMsgName + c->car));
            InfoText::Glyphs km = InfoText::thousands(kit, static_cast<uint32_t>(std::max(c->mileage, 0.0f)));
            const InfoText::Glyphs unit = InfoText::message(kit, kMsgKm);
            km.insert(km.end(), unit.begin(), unit.end());
            put(3, km);
            put(4, InfoText::money(kit, c->price, kRed, kBlue));
        }
    }
    InfoText::cut(*cx.out, from, kTop, kBottom);
    kit.walk(cx, kTocList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

// FUN_002BC560.
void CarPagesArt::sort_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const {
    const int64_t L = cx.L;
    const bool closing = v.page_out >= 0 && !v.fading(), open = L > v.page_from + CarPages::kSortIn && !closing;
    const int64_t t = closing ? L - v.page_out - 1 : L - v.page_from;
    if (t < 0) return;
    kit.play_seq(cx, kTocSort, closing ? kSeqSortOut : kSeqSortIn, t, false, true);
    const modesel::MotionSeq& sq = kit.seqs_.at(kSeqBlink);
    for (uint32_t i = 0; i < CarCatalog::kSorts; ++i) {
        const bool on = open && !v.fading() && static_cast<int>(i) == v.sorts.cursor;
        cx.ov[{kTocSort, kSortHighlights + i}][kPropAlpha] = on ? sq.value(0, kPropAlpha, std::max<int64_t>(L - v.sorts.blink, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0) : 0.0;
    }
    kit.walk(cx, kTocSort, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;
    for (uint32_t i = 0; i < CarCatalog::kSorts; ++i)
        InfoText::put(kit, cx, kTocSort, i, 224.0, 133.0, InfoText::message(kit, kMsgTwo, {kit.msg(kSortNames[i]), kit.msg(kMsgSort)}), InfoText::kLatin);
}

}  // namespace garage
