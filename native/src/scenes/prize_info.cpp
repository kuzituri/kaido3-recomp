#include "scenes/prize_info.h"

#include <cmath>

#include "input/pad_state.h"
#include "scenes/info_screens.h"
#include "scenes/info_text.h"

namespace garage {
namespace {

constexpr uint32_t kTocBack = 19397, kTocList = 19398, kTocPrize = 19399, kTocNone = 19400;
constexpr int kSeqBlink = 0, kSeqArrows = 0x2B;
constexpr int kSeqListIn = 0x198, kSeqListOut = 0x199, kSeqDown = 0x19E, kSeqUp = 0x19F;
constexpr int kSeqPrizeIn = 0x19A, kSeqPrizeOut = 0x19B, kSeqNext = 0x19C, kSeqPrevious = 0x19D;
constexpr int kPropX = 2, kPropY = 3, kPropSy = 13, kPropAlpha = 15;
constexpr int kBlue = 4, kRed = 3;
// Parts of 19398.
constexpr uint32_t kArrowUp = 0, kArrowDown = 1, kThumb = 2, kTrack = 5, kRowTexts = 27, kHighlights = 64;
constexpr uint32_t kPageDown = 113, kPageUp = 114, kArrows = 115, kTexts = 117, kBars = 119;
constexpr double kTextsX = 66.0;
constexpr double kTop = 96.0, kBottom = 376.0;          // the lines are cut off outside
constexpr double kTrackY = 32.0, kTrackLen = 32.0 * 7.75, kThumbLen = 16.0;
// Parts of 19399.
constexpr uint32_t kPrizeArrows = 12, kPrizeTexts = 13;
constexpr uint32_t kMsgName = 0x9C6, kMsgNone = 0x3F0, kMsgNumber = 0x3F1, kMsgNo = 0x3F2, kMsgNotOwned = 0xE68, kMsgDays = 0xE69,
                   kMsgNoDays = 0xE6A, kMsgRival = 0x43F, kMsgTeam = 0x6C0, kMsgCourse = 0x286;
constexpr size_t kPrizes = 0xCE5C, kPrizeSize = 12, kOwned = kPrizes + 0x1E0;   // records of the save

}  // namespace

bool PrizeInfo::owned(const saveio::SaveData& s, int n) {
    return (s.u8(kOwned + static_cast<size_t>(n) / 8) >> (n % 8) & 1) != 0;
}

void PrizeInfo::update(int64_t L) {
    if (page_out >= 0 && L >= next_from()) {
        page_from = next_from();
        page_out = turn = -1;
        page = page == Page::kList ? Page::kPrize : Page::kList;
        if (page == Page::kList) list.open(kCount, kLines, page_from + kListIn);
        else arrows = page_from + kPrizeIn;
    }
}

PrizeInfo::Event PrizeInfo::tick(int64_t L, uint16_t edges) {
    update(L);
    if (page_out >= 0 || L < input_from()) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross), cancel = pressed(pad::kTriangle);
    if (page == Page::kList) {
        if (cancel) return Event::kLeave;
        if (ok) {
            page_out = L;
            return Event::kOk;
        }
        const int step = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;
        if (step != 0) return list.step(step, L) ? Event::kMove : Event::kBlocked;
        const int page_step = pressed(pad::kR2) ? 1 : pressed(pad::kL2) ? -1 : 0;
        if (page_step != 0) return list.page(page_step, L) ? Event::kMove : Event::kBlocked;
        return Event::kNone;
    }
    if (ok || cancel) {
        page_out = L;
        return ok ? Event::kOk : Event::kCancel;
    }
    const int d = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    if (d == 0) return Event::kNone;
    before = list.cursor;
    list.cursor = (list.cursor + d + kCount) % kCount;
    turn = L;
    arrows = L + kTurn;
    turn_dir = d;
    return Event::kMove;
}

// FUN_002C4FA0 (list) and FUN_002C4D30 (one prize).
size_t InfoArt::prize(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const PrizeInfo& v, bool leaving) const {
    using InfoText = garage::InfoText;
    const int64_t L = cx.L;
    const saveio::SaveData& s = kit.save();
    const auto blink = [&](int seq, uint32_t obj, int64_t from) {
        const modesel::MotionSeq& sq = kit.seqs_.at(seq);
        return sq.value(obj, kPropAlpha, std::max<int64_t>(L - from, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const size_t under = cx.out->size();   // the plates lie over the 3D layer
    const bool out = v.page_out >= 0;
    const int64_t t = out ? L - v.page_out - 1 : L - v.page_from;

    if (v.page == PrizeInfo::Page::kList) {
        const ListView& l = v.list;
        const bool open = !out && !leaving && t > PrizeInfo::kListIn;
        kit.play_seq(cx, kTocList, out ? kSeqListOut : kSeqListIn, t, false);
        const int moving = l.scrolled(L);
        if (moving >= 0) kit.play_seq(cx, kTocList, l.dir > 0 ? kSeqDown : kSeqUp, moving, false);
        const auto show = [&](uint32_t part, bool on) {
            if (!on) cx.ov[{kTocList, part}][kPropAlpha] = 0.0;
        };
        show(kPageDown, open && l.cursor < l.total - 1);
        show(kPageUp, open && l.cursor > 0);
        show(kArrowUp, l.first() > 0);
        show(kArrowDown, l.first() + l.lines < l.total);
        cx.ov[{kTocList, kArrows}][kPropAlpha] = open ? blink(kSeqArrows, 2, l.arrows) : 0.0;
        for (int i = 0; i < l.lines; ++i)
            cx.ov[{kTocList, kHighlights + static_cast<uint32_t>(i)}][kPropAlpha] = open && i == l.line ? blink(kSeqBlink, 0, l.blink) : 0.0;
        for (uint32_t k = 0; k < 2; ++k) {
            cx.ov[{kTocList, kThumb + k}][kPropSy] = kTrackLen / kThumbLen * l.lines / l.total;
            cx.ov[{kTocList, kThumb + k}][kPropY] = kTrackY + kTrackLen / l.total * l.bar(L);
            show(kThumb + k, open || leaving || out);
        }
        const size_t from = cx.out->size();
        kit.walk(cx, kTocList, 33, 40.0, cx.ov[{kTocList, kBars}].count(kPropY) != 0 ? cx.ov[{kTocList, kBars}][kPropY] : 96.0, 1.0, 1.0,
                 cx.ov[{kTocList, kBars}].count(kPropAlpha) != 0 ? cx.ov[{kTocList, kBars}][kPropAlpha] : 1.0, true);
        InfoText::cut(*cx.out, from, kTop, kBottom);
        cx.ov[{kTocList, kBars}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!open && !leaving) return under;
        const size_t texts = cx.out->size();
        const double y = kit_y(kit, cx, kTocList, kTexts);
        for (int i = 0; i <= l.lines; ++i) {
            const int n = l.entry(i, L);
            if (n < 0 || n >= l.total) continue;
            const uint32_t u = static_cast<uint32_t>(i);
            const double row = y + kit_y(kit, cx, kTocList, kRowTexts + u);
            InfoText::put(kit, cx, kTocList, 8 + 2 * u, kTextsX, row, InfoText::message(kit, kMsgNumber, {n + 1}, kBlue), InfoText::kLatin);
            InfoText::put(kit, cx, kTocList, 7 + 2 * u, kTextsX, row,
                          InfoText::message(kit, PrizeInfo::owned(s, n) ? kMsgName + static_cast<uint32_t>(n) : kMsgNone), InfoText::kLatin);
        }
        InfoText::cut(*cx.out, texts, kTop, kBottom);
        return under;
    }

    const bool open = !out && t > PrizeInfo::kPrizeIn;
    kit.play_seq(cx, kTocPrize, out ? kSeqPrizeOut : kSeqPrizeIn, t, false);
    if (v.turn >= 0 && !out) kit.play_seq(cx, kTocPrize, v.turn_dir > 0 ? kSeqNext : kSeqPrevious, L - v.turn, false);
    cx.ov[{kTocPrize, kPrizeArrows}][kPropAlpha] = open ? blink(kSeqArrows, 2, v.arrows) : 0.0;
    kit.walk(cx, kTocPrize, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const int n = v.shown(L);
    const bool have = PrizeInfo::owned(s, n);
    if (open) {
        const auto& node = cx.ov[{kTocPrize, kPrizeTexts}];
        const double x = node.count(kPropX) != 0 ? node.at(kPropX) : 0.0;
        const auto put = [&](uint32_t part, const InfoText::Glyphs& g) { InfoText::put(kit, cx, kTocPrize, part, x, 0.0, g, InfoText::kLatin); };
        const size_t rec = kPrizes + kPrizeSize * static_cast<size_t>(n);
        put(7, InfoText::message(kit, kMsgNo, {kBlue, n + 1}));
        put(6, InfoText::message(kit, have ? kMsgName + static_cast<uint32_t>(n) : kMsgNone));
        if (have) {
            put(5, InfoText::message(kit, kMsgDays, {static_cast<int>(s.u32(rec + 8)), kBlue}));
            const uint32_t id = s.u32(rec + 4);
            if (s.u8(rec) == 0) {
                put(2, InfoText::message(kit, kMsgRival + id, {}, kRed));
                put(3, InfoText::message(kit, kMsgTeam + id, {}, kRed));
            } else if (s.u8(rec) == 1) {
                put(4, InfoText::message(kit, kMsgCourse + id, {}, kRed));
            }
        } else {
            put(4, InfoText::message(kit, kMsgNone));
            put(5, InfoText::message(kit, kMsgNoDays, {kBlue}));
        }
    }
    if (!have) {
        kit.walk(cx, kTocNone, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) InfoText::put(kit, cx, kTocNone, 1, 0.0, 0.0, InfoText::message(kit, kMsgNotOwned), InfoText::kBig);
    }
    return under;
}

double InfoArt::kit_y(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part) {
    const auto& node = cx.ov[{pkid, part}];
    const auto it = node.find(kPropY);
    return it != node.end() ? it->second : kit.node_default(pkid, part, kPropY);
}

}  // namespace garage
