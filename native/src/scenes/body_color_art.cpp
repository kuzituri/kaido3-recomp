#include "scenes/body_color_art.h"

#include <algorithm>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "scenes/day_shop_art.h"
#include "scenes/dress_up_art.h"
#include "scenes/info_text.h"
#include "scenes/parts_art.h"
#include "scenes/test_run_art.h"

namespace bodycolor {
namespace {

using garage::InfoText;
using garage::TestRunArt;
using partslib::PartsArt;

// Package TOC ids (body_color.md section 7).
constexpr uint32_t kTocCarTop = 19304;    // car figures (same as DRESS UP SHOP menus)
constexpr uint32_t kTocNotice = 19306;    // inst 6: OK popup
constexpr uint32_t kTocBg = 19390;        // inst 0xB2
constexpr uint32_t kTocBackdrop = 19391;  // inst 0xB3
constexpr uint32_t kTocColours = 19325;   // inst 0xB: dealer colour dots
constexpr uint32_t kTocDealer = 19630;    // inst 0xBA
constexpr uint32_t kTocMaziora = 19631;   // inst 0xBB
constexpr uint32_t kTocOptional = 19632;  // inst 0xBC
constexpr uint32_t kTocAsk = 19651;       // inst 0xBD

constexpr uint32_t kPackages[] = {
    kTocCarTop, kTocNotice, kTocBg, kTocBackdrop, kTocColours,
    kTocDealer, kTocMaziora, kTocOptional, kTocAsk,
};

// Sequences (body_color.md section 7).
constexpr int kSeqBlink = 0;
constexpr int kSeqNoticeIn = 0x8, kSeqNoticeOut = 0x9;
constexpr int kSeqBgIn = 0x71, kSeqBgLoop = 0x72;
constexpr int kSeqBackIn = 0x73, kSeqBackLoop = 0x74;
constexpr int kSeqColIn = 0x31, kSeqColOut = 0x32;
constexpr int kSeqDealerIn = 0x2BE;
constexpr int kSeqMazioraIn = 0x2BF;
constexpr int kSeqOptionalIn = 0x2C0;
constexpr int kSeqAskIn = 0x2E4, kSeqAskOut = 0x2E5;

// Messages (body_color.md section 2).
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8;
constexpr uint32_t kMsgSameColour = 0xC89;
constexpr uint32_t kMsgAskBuy = 0xC8A;
constexpr uint32_t kMsgNoMoney = 0x3F3;
constexpr int kLatin = 2;

}  // namespace

bool BodyColorArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : kPackages) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "BODY COLOR package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void BodyColorArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto len = [&](int seq, int64_t fb) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fb;
    };
    lens.bg_in = len(kSeqBgIn, lens.bg_in);
    lens.bg_loop = len(kSeqBgLoop, lens.bg_loop);
    lens.back_in = len(kSeqBackIn, lens.back_in);
    lens.back_loop = len(kSeqBackLoop, lens.back_loop);
    lens.dots_in = len(kSeqColIn, lens.dots_in);
    lens.dots_out = len(kSeqColOut, lens.dots_out);
    lens.dealer_in = len(kSeqDealerIn, lens.dealer_in);
    lens.maziora_in = len(kSeqMazioraIn, lens.maziora_in);
    lens.optional_in = len(kSeqOptionalIn, lens.optional_in);
    lens.ask_in = len(kSeqAskIn, lens.ask_in);
    lens.ask_out = len(kSeqAskOut, lens.ask_out);
    lens.notice_in = len(kSeqNoticeIn, lens.notice_in);
    lens.notice_out = len(kSeqNoticeOut, lens.notice_out);
}

void BodyColorArt::draw_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const BodyColor& v,
                const SeqLens& lens) {
    const bool leaving = v.state_out >= 0;
    const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);

    if (v.state == State::kSameColour || v.state == State::kNoMoney) {
        kit.play_seq(cx, kTocNotice, leaving ? kSeqNoticeOut : kSeqNoticeIn, t, false);
        kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!leaving && t >= lens.notice_in) {
            const uint32_t msg = (v.state == State::kSameColour) ? kMsgSameColour : kMsgNoMoney;
            PartsArt::question(kit, cx, kTocNotice, 17u, InfoText::message(kit, msg));
        }
        return;
    }

    // 19651: YES = object 0, NO = object 1, 0x27 = price box, 0x28 = question, highlight group 0x2A.
    kit.play_seq(cx, kTocAsk, leaving ? kSeqAskOut : kSeqAskIn, t, false);
    const bool texts = !leaving && t >= lens.ask_in;
    const int cur = std::clamp(v.ask, 0, 1);
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    PartsArt::light_children(kit, cx, kTocAsk, 0x2Au, texts ? cur : -1, bl);
    kit.walk(cx, kTocAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts) return;

    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, kTocAsk, -1, 0.0, 0.0, boxes);
    TestRunArt::text_at(kit, cx, kTocAsk, boxes, 0, kMsgYes, kLatin);
    TestRunArt::text_at(kit, cx, kTocAsk, boxes, 1, kMsgNo, kLatin);
    dayshop::DayShopArt::put_price_box(kit, cx, kTocAsk, 0x27u, kPriceK);
    PartsArt::question(kit, cx, kTocAsk, 0x28u, InfoText::message(kit, kMsgAskBuy));
}

size_t BodyColorArt::draw(const home::HomeArt& kit, int64_t L, const BodyColor& v, const game::DealerData& data,
                          const SeqLens& lens, const dayshop::SeqLens& ds_lens, const GpuTexture& fb,
                          std::vector<GsDraw>& out) {
    if (!v.active(L)) return 0;
    const int64_t gone = v.leave_at >= 0 ? std::max<int64_t>(L - v.leave_at, 0) : 0;
    if (gone >= kFadeOut) return 0;

    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;

    const int64_t c = std::max<int64_t>(L - v.first, 0);
    const size_t base = out.size();

    // 19390 (0x71 in, 0x72 loop) and 19391 (0x73 in, 0x74 loop) lie behind the 3D car.
    kit.play_seq(cx, kTocBg, kSeqBgIn, c, false, true);
    kit.play_seq(cx, kTocBg, kSeqBgLoop, c, true, true);
    kit.walk(cx, kTocBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    kit.play_seq(cx, kTocBackdrop, kSeqBackIn, c, false, true);
    kit.play_seq(cx, kTocBackdrop, kSeqBackLoop, c, true, true);
    kit.walk(cx, kTocBackdrop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const size_t under = out.size() - base;

    const bool on_dlg = BodyColor::is_popup_state(v.state);
    if (v.kind == 0) {
        kit.play_seq(cx, kTocDealer, kSeqDealerIn, c, false, true);
        kit.walk(cx, kTocDealer, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        // 19325 dots: shown on page 0; close when going to popup 3 or 4, reopen on return.
        if (v.dots_from >= 0) {
            dayshop::DayShopArt::draw_colours(kit, cx, L, v.dots_from, v.dots_out, v.blink_from, v.model,
                                              v.colour_cursor, v.colour_count, v.colour_win, data, ds_lens);
        }
    } else if (v.kind == 1) {
        kit.play_seq(cx, kTocMaziora, kSeqMazioraIn, c, false, true);
        kit.walk(cx, kTocMaziora, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    } else {
        dressup::DressUpArt::draw_hsv_picker(kit, cx, L, kTocOptional, kSeqOptionalIn, kSeqOptionalIn,
                                             lens.optional_in, c, false,
                                             on_dlg ? -1 : v.picker_row, v.picker_h, v.picker_s, v.picker_v,
                                             v.blink_from);
    }

    // Car figures (19304), money header and help bar (SELECT greyed as in dress_up_art).
    cx.car_pkid = kTocCarTop;
    kit.car_block(cx, nullptr, false);
    dressup::DressUpArt::draw_header_and_help(kit, cx, true, true, true, v.help_bar_msg());

    if (on_dlg) draw_popup(kit, cx, L, v, lens);

    // Screen fade-in (20) and leave fade-out (40).
    if (L - v.first < kFadeInLen) {
        kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - (L - v.first)) / kFadeInLen));
    }
    if (gone > 0) {
        kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
    }
    return under;
}

}  // namespace bodycolor
