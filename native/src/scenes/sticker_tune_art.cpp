#include "scenes/sticker_tune_art.h"

#include <algorithm>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "scenes/dress_up_art.h"
#include "scenes/info_text.h"
#include "scenes/parts_art.h"
#include "scenes/test_run_art.h"

namespace stickertune {
namespace {

using garage::InfoText;
using garage::TestRunArt;
using partslib::PartsArt;

// Package TOC ids (sticker_tune.md section 7). Package 19304 is not drawn on this screen.
constexpr uint32_t kTocNotice = 19306;    // inst 6: OK popup
constexpr uint32_t kTocAsk = 19307;       // inst 7: YES/NO popup
constexpr uint32_t kTocBg = 19390;        // inst 0xB2
constexpr uint32_t kTocBackdrop = 19391;  // inst 0xB3
constexpr uint32_t kTocPoints = 19627;    // inst 0xB6
constexpr uint32_t kTocList = 19628;      // inst 0xB7
constexpr uint32_t kTocBonus = 19734;     // inst 0xB8

constexpr uint32_t kPackages[] = {
    kTocNotice, kTocAsk, kTocBg, kTocBackdrop, kTocPoints, kTocList, kTocBonus,
};

// Sequences (sticker_tune.md section 7).
constexpr int kSeqBlink = 0;
constexpr int kSeqNoticeIn = 0x8, kSeqNoticeOut = 0x9;
constexpr int kSeqAskIn = 0xA, kSeqAskOut = 0xB;
constexpr int kSeqBgIn = 0x71, kSeqBgLoop = 0x72;
constexpr int kSeqBackIn = 0x73, kSeqBackLoop = 0x74;
constexpr int kSeqPointsIn = 0x2B1, kSeqPointsOut = 0x2B5, kSeqPointsExtra = 0x2B2;
constexpr int kSeqPointsNext = 0x2B3, kSeqPointsPrev = 0x2B4;
constexpr int kSeqR1 = 0x3A5, kSeqArrows = 0x2B;
constexpr int kSeqEquipIn = 0x2B6, kSeqEquipOut = 0x2B7;
constexpr int kSeqListIn = 0x2B8, kSeqListOut = 0x2B9;
constexpr int kSeqListNext = 0x2BA, kSeqListPrev = 0x2BB;
constexpr int kSeqBonusIn = 0x3A6;

// Node property ids.
constexpr int kPropAlpha = 15;

// Messages (sticker_tune.md sections 2, 7).
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8;
constexpr uint32_t kMsgPoint = 0x395, kMsgNumber = 0x326;
constexpr uint32_t kMsgAlreadyUsed = 0xC80;
constexpr uint32_t kMsgConfirmStrip = 0xC81;
constexpr int kLatin = 2;

constexpr uint32_t kMsgSpace = 0x32E;

// Right edge of the two carousels: x = 408 (the game cuts them there).
void clip_right(std::vector<GsDraw>& out, size_t first) {
    for (size_t i = first; i < out.size();) {
        GsDraw& d = out[i];
        const int32_t limit = d.ofx + 408 * 16 - 8;
        const auto [lo, hi] = std::minmax_element(d.verts.begin(), d.verts.end(),
                                                  [](const GsVtx& a, const GsVtx& b) { return a.x < b.x; });
        if (lo == d.verts.end() || hi->x <= limit) {
            ++i;
            continue;
        }
        if (lo->x >= limit) {
            out.erase(out.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        const GsVtx a = *lo, b = *hi;
        for (GsVtx& v : d.verts) {
            if (v.x <= limit) continue;
            v.u = a.u + static_cast<int32_t>(static_cast<int64_t>(b.u - a.u) * (limit - a.x) / (b.x - a.x));
            v.x = limit;
        }
        ++i;
    }
}

}  // namespace

bool StickerTuneArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : kPackages) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "STICKER TUNE package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void StickerTuneArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto len = [&](int seq, int64_t fb) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fb;
    };
    lens.bg_in = len(kSeqBgIn, lens.bg_in);
    lens.bg_loop = len(kSeqBgLoop, lens.bg_loop);
    lens.back_in = len(kSeqBackIn, lens.back_in);
    lens.back_loop = len(kSeqBackLoop, lens.back_loop);
    lens.points_in = len(kSeqPointsIn, lens.points_in);
    lens.points_out = len(kSeqPointsOut, lens.points_out);
    lens.points_extra = len(kSeqPointsExtra, lens.points_extra);
    lens.points_scroll = len(kSeqPointsNext, lens.points_scroll);
    lens.r1_loop = len(kSeqR1, lens.r1_loop);
    lens.arrows_loop = len(kSeqArrows, lens.arrows_loop);
    lens.equip_in = len(kSeqEquipIn, lens.equip_in);
    lens.equip_out = len(kSeqEquipOut, lens.equip_out);
    lens.list_in = len(kSeqListIn, lens.list_in);
    lens.list_out = len(kSeqListOut, lens.list_out);
    lens.list_scroll = len(kSeqListNext, lens.list_scroll);
    lens.bonus_in = len(kSeqBonusIn, lens.bonus_in);
    lens.notice_in = len(kSeqNoticeIn, lens.notice_in);
    lens.notice_out = len(kSeqNoticeOut, lens.notice_out);
    lens.ask_in = len(kSeqAskIn, lens.ask_in);
    lens.ask_out = len(kSeqAskOut, lens.ask_out);
}

void StickerTuneArt::draw_points(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const StickerTune& v,
                                 const SeqLens& lens, bool under_dlg) {
    const bool listing = v.state == State::kStickerSelect || v.state == State::kAlreadyUsed;
    const bool leaving = v.state == State::kPointSelect && v.state_out >= 0;
    const bool turning = !listing && !leaving && !under_dlg && v.point_turn >= 0 && L < v.point_turn + lens.points_scroll;
    const int64_t t_in = (under_dlg || v.from_popup) ? lens.points_in : std::max<int64_t>(L - v.state_from, 0);
    const int64_t t_extra = std::max<int64_t>(L - v.fade_from, 0);

    kit.play_seq(cx, kTocPoints, kSeqPointsExtra, t_extra, false, true);
    std::vector<uint32_t> hide;
    if (listing) {
        // States 1 and 2: the carousel is gone, the title, the plate and the marks stay.
        cx.ov[{kTocPoints, 17u}][kPropAlpha] = 0.0;
    } else if (leaving) {
        kit.play_seq(cx, kTocPoints, kSeqPointsOut, std::max<int64_t>(L - v.state_out, 0), false, true);
    } else {
        kit.play_seq(cx, kTocPoints, kSeqPointsIn, t_in, false, true);
    }
    if (turning) {
        kit.play_seq(cx, kTocPoints, v.point_dir > 0 ? kSeqPointsNext : kSeqPointsPrev,
                     std::max<int64_t>(L - v.point_turn, 0), false, true);
    }

    const int shown = turning ? v.point_before : v.point;
    for (int i = 0; i < 4; ++i) {
        const int idx = (i == 3 && turning && v.point_dir < 0) ? shown - 2 : shown + i - 1;
        const int pt = (idx + kPointCount) % kPointCount;
        cx.frame_ov[{kTocPoints, static_cast<uint32_t>(7 + i)}] = static_cast<uint32_t>(10 + kPointPicFrame[pt]);
    }

    // Object 0xB: R1 STRIP mark, shown in state 0 only when the point has a sticker.
    const bool show_r1 = !listing && !under_dlg && !leaving && v.has_sticker(v.point) && t_in >= lens.points_in;
    if (show_r1) {
        kit.play_seq(cx, kTocPoints, kSeqR1, std::max<int64_t>(L - v.r1_from, 0), true, true);
    } else {
        cx.ov[{kTocPoints, 0xBu}][kPropAlpha] = 0.0;
    }

    // Object 0xC: left/right arrows.
    const bool show_arrows = !listing && !under_dlg && !leaving && t_in >= lens.points_in;
    if (show_arrows) {
        kit.play_seq(cx, kTocPoints, kSeqArrows, std::max<int64_t>(L - v.arrows_from, 0), true, true);
    } else {
        cx.ov[{kTocPoints, 0xCu}][kPropAlpha] = 0.0;
    }

    // The carousel lies under the plate of "POINT n" and ends at x = 408; the plate, the title and the marks do not.
    for (uint32_t p = 11; p <= 16; ++p) hide.push_back(p);
    const auto keep = cx.ov;
    for (uint32_t p : hide) cx.ov[{kTocPoints, p}][kPropAlpha] = 0.0;
    const size_t first = cx.out->size();
    kit.walk(cx, kTocPoints, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    clip_right(*cx.out, first);
    cx.ov = keep;
    cx.ov[{kTocPoints, 17u}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocPoints, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    if (t_extra >= lens.points_extra) {
        InfoText::Glyphs g = InfoText::message(kit, kMsgPoint);
        const InfoText::Glyphs gap = InfoText::message(kit, kMsgSpace);
        g.insert(g.end(), gap.begin(), gap.end());
        const InfoText::Glyphs num = InfoText::message(kit, kMsgNumber, {shown + 1});
        g.insert(g.end(), num.begin(), num.end());
        PartsArt::put_glyphs(kit, cx, kTocPoints, 14u, g);
    }
}

void StickerTuneArt::draw_equip_or_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                        const StickerTune& v, const SeqLens& lens, bool under_dlg) {
    const bool on_equip = (v.state == State::kPointSelect || v.state == State::kConfirmStrip);

    if (on_equip) {
        const bool leaving = v.state == State::kPointSelect && v.state_out >= 0;
        const int64_t t_in = (under_dlg || v.from_popup) ? lens.equip_in : std::max<int64_t>(L - v.state_from, 0);
        if (leaving) {
            kit.play_seq(cx, kTocList, kSeqEquipOut, std::max<int64_t>(L - v.state_out, 0), false, true);
        } else {
            kit.play_seq(cx, kTocList, kSeqEquipIn, t_in, false, true);
        }
        // Hide list carousel parts (arrows 2/3, logo slots 7..10).
        cx.ov[{kTocList, 2u}][kPropAlpha] = 0.0;
        cx.ov[{kTocList, 3u}][kPropAlpha] = 0.0;
        for (uint32_t i = 7; i <= 10; ++i) cx.ov[{kTocList, i}][kPropAlpha] = 0.0;

        // Part 0: equipped logo (empty box when the point has no sticker).
        const uint8_t sid = v.slot_sticker(v.point);
        if (sid != 0xFFu) {
            cx.frame_ov[{kTocList, 0u}] = static_cast<uint32_t>(5 + sid);
        } else {
            cx.ov[{kTocList, 0u}][kPropAlpha] = 0.0;
        }
        kit.walk(cx, kTocList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        return;
    }

    // State 1 or 2: sticker list carousel (EQUIPMENT box 1 and equipped logo 0 hidden).
    const bool leaving = v.state == State::kStickerSelect && v.state_out >= 0 && v.next == State::kPointSelect;
    const bool turning = !leaving && !under_dlg && v.list_turn >= 0 && L < v.list_turn + lens.list_scroll;
    const int64_t t_in = (under_dlg || v.from_popup) ? lens.list_in : std::max<int64_t>(L - v.state_from, 0);
    if (leaving) {
        kit.play_seq(cx, kTocList, kSeqListOut, std::max<int64_t>(L - v.state_out, 0), false, true);
    } else {
        kit.play_seq(cx, kTocList, kSeqListIn, t_in, false, true);
    }
    if (turning) {
        kit.play_seq(cx, kTocList, v.list_dir > 0 ? kSeqListNext : kSeqListPrev,
                     std::max<int64_t>(L - v.list_turn, 0), false, true);
    }

    cx.ov[{kTocList, 0u}][kPropAlpha] = 0.0;
    cx.ov[{kTocList, 1u}][kPropAlpha] = 0.0;

    const int total = static_cast<int>(v.sponsors.size());
    const int shown = turning ? v.list_before : v.list_cursor;
    for (int i = 0; i < 4; ++i) {
        const int idx = (i == 3 && turning && v.list_dir < 0) ? shown - 2 : shown + i - 1;
        const uint32_t part = static_cast<uint32_t>(7 + i);
        if (total <= 0) {
            cx.ov[{kTocList, part}][kPropAlpha] = 0.0;
        } else if (total < 3) {
            if (i == 3 || idx < 0 || idx >= total) {
                cx.ov[{kTocList, part}][kPropAlpha] = 0.0;
            } else {
                cx.frame_ov[{kTocList, part}] = static_cast<uint32_t>(5 + v.sponsors[static_cast<size_t>(idx)]);
            }
        } else {
            const int wrapped = ((idx % total) + total) % total;
            cx.frame_ov[{kTocList, part}] = static_cast<uint32_t>(5 + v.sponsors[static_cast<size_t>(wrapped)]);
        }
    }

    double arrow_a = 0.0;
    if (!leaving && !under_dlg && t_in >= lens.list_in && total > 1) {
        const modesel::MotionSeq& sq = kit.seqs_.at(kSeqArrows);
        arrow_a = sq.value(2, kPropAlpha, std::max<int64_t>(L - v.state_from, 0) % (static_cast<int64_t>(sq.length) + 1),
                           1.0);
    }
    const bool show_left = (total >= 3) || (total == 2 && v.list_cursor > 0);
    const bool show_right = (total >= 3) || (total == 2 && v.list_cursor < total - 1);
    cx.ov[{kTocList, 2u}][kPropAlpha] = show_left ? arrow_a : 0.0;
    cx.ov[{kTocList, 3u}][kPropAlpha] = show_right ? arrow_a : 0.0;

    const size_t first = cx.out->size();
    kit.walk(cx, kTocList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    clip_right(*cx.out, first);
}

void StickerTuneArt::draw_bonus(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const StickerTune& v,
                                const BonusTable& bonus, const SeqLens& lens) {
    const int64_t t = std::max<int64_t>(L - v.fade_from, 0);
    kit.play_seq(cx, kTocBonus, kSeqBonusIn, t, false, true);
    kit.walk(cx, kTocBonus, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (t >= lens.bonus_in) {
        PartsArt::put_glyphs(kit, cx, kTocBonus, 0u, InfoText::money(kit, v.bonus_all(bonus), 0, 4));
        PartsArt::put_glyphs(kit, cx, kTocBonus, 1u, InfoText::money(kit, v.bonus_point(bonus), 0, 4));
    }
}

void StickerTuneArt::draw_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const StickerTune& v,
                                const SeqLens& lens) {
    const bool leaving = v.state_out >= 0;
    const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);

    if (v.state == State::kAlreadyUsed) {
        kit.play_seq(cx, kTocNotice, leaving ? kSeqNoticeOut : kSeqNoticeIn, t, false);
        kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!leaving && t >= lens.notice_in) {
            PartsArt::question(kit, cx, kTocNotice, 17u, InfoText::message(kit, kMsgAlreadyUsed));
        }
        return;
    }

    kit.play_seq(cx, kTocAsk, leaving ? kSeqAskOut : kSeqAskIn, t, false);
    const bool texts = !leaving && t >= lens.ask_in;
    const int cur = std::clamp(v.ask, 0, 1);
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    for (int i = 0; i < 2; ++i) {
        cx.ov[{kTocAsk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = (texts && cur == i) ? bl : 0.0;
    }
    kit.walk(cx, kTocAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts) return;

    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, kTocAsk, -1, 0.0, 0.0, boxes);
    TestRunArt::text_at(kit, cx, kTocAsk, boxes, 0, kMsgYes, kLatin);
    TestRunArt::text_at(kit, cx, kTocAsk, boxes, 1, kMsgNo, kLatin);
    PartsArt::question(kit, cx, kTocAsk, 35u, InfoText::message(kit, kMsgConfirmStrip, {v.point + 1}));
}

size_t StickerTuneArt::draw(const home::HomeArt& kit, int64_t L, const StickerTune& v, const BonusTable& bonus,
                            const SeqLens& lens, const GpuTexture& fb, std::vector<GsDraw>& out) {
    if (!v.active(L)) return 0;
    const int64_t gone = v.leave_at >= 0 ? std::max<int64_t>(L - v.leave_at, 0) : 0;
    if (gone >= kFadeOut) return 0;

    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;

    const int64_t c = std::max<int64_t>(L - v.first, 0);
    const int64_t cb = std::max<int64_t>(L - v.fade_from, 0);
    const size_t base = out.size();

    // 19390 and 19391 lie behind the 3D car.
    kit.play_seq(cx, kTocBg, kSeqBgIn, c, false, true);
    kit.play_seq(cx, kTocBg, kSeqBgLoop, c, true, true);
    kit.walk(cx, kTocBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    kit.play_seq(cx, kTocBackdrop, kSeqBackIn, cb, false, true);
    kit.play_seq(cx, kTocBackdrop, kSeqBackLoop, cb, true, true);
    kit.walk(cx, kTocBackdrop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const size_t under = out.size() - base;

    const bool on_dlg = StickerTune::is_popup_state(v.state);
    draw_equip_or_list(kit, cx, L, v, lens, on_dlg);
    draw_points(kit, cx, L, v, lens, on_dlg);
    draw_bonus(kit, cx, L, v, bonus, lens);

    // Header (money only, no 19304 car figures) and help bar.
    dressup::DressUpArt::draw_header_and_help(kit, cx, true, true, true, v.help_bar_msg());

    if (on_dlg) draw_popup(kit, cx, L, v, lens);

    // Fade-in (20) on initial entry and after inner fade, inner fade-out (40), leave fade-out (40).
    if (v.fade_out_at >= 0) {
        const int64_t k = std::clamp<int64_t>(L - v.fade_out_at, 0, kFadeOut);
        kit.emit_black(cx, static_cast<int>(128 * k / kFadeOut));
    } else if (L - v.fade_from < kFadeInLen) {
        kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - (L - v.fade_from)) / kFadeInLen));
    }
    if (gone > 0) {
        kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
    }
    return under;
}

}  // namespace stickertune
