#include "scenes/tuning_dealer_art.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "scenes/day_shop_art.h"

namespace dayshop {
namespace {

// Package TOC ids (dealers.md 5.1).
constexpr uint32_t kTocTuningBg = 19586;       // 0x176 (state 0 background)
constexpr uint32_t kTocTuningTop = 19585;      // 0x177 (state 0 drive type menu)
constexpr uint32_t kTocTuningBackdrop = 19587; // 0x178 (3D car backdrop)
constexpr uint32_t kTocTuningMenu = 19592;     // 0x179 (state 3 BUY/DEMO/STATE CAR)
constexpr uint32_t kTocCarName = 19448;        // 0x0E

// Sequences.
constexpr int kSeqBlink = 0;
constexpr int kSeqName = 0x2C;
constexpr int kSeqTuningBgIn = 0x5C;
constexpr int kSeqTuningBgLoop = 0x5D;
constexpr int kSeqTuningTopIn = 0x27C;
constexpr int kSeqTuningMenuIn = 0x27D;
constexpr int kSeqTuningMenuOut = 0x27E;

// Node properties.
constexpr int kPropAlpha = 15;

// Messages.
constexpr uint32_t kMsgTopLabel0 = 0xDC8;      // FF, FR, MR, 4WD
constexpr uint32_t kMsgMenuLabels[kTuningMenuItems] = {0xDB5u, 0xDB6u, 0xDB7u};
constexpr uint32_t kMsgNoMoney = 0xDA1;
constexpr uint32_t kMsgGarageFull = 0xDA2;
constexpr uint32_t kMsgNoMoneyTrade = 0xDAF;
constexpr uint32_t kMsgChangeCar = 0xDA4;
constexpr uint32_t kMsgPlate = 0xDA5;

}  // namespace

bool TuningDealerArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    const uint32_t pkgs[] = {
        kTocTuningBg, kTocTuningTop, kTocTuningBackdrop, kTocTuningMenu,
    };
    for (uint32_t id : pkgs) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "TUNING DEALER package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void TuningDealerArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto len = [&](int seq, int64_t fb) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fb;
    };
    lens.tuning_bg_in = len(kSeqTuningBgIn, lens.tuning_bg_in);
    lens.tuning_bg_loop = len(kSeqTuningBgLoop, lens.tuning_bg_loop);
    lens.tuning_top_in = len(kSeqTuningTopIn, lens.tuning_top_in);
    lens.tuning_menu_in = len(kSeqTuningMenuIn, lens.tuning_menu_in);
    lens.tuning_menu_out = len(kSeqTuningMenuOut, lens.tuning_menu_out);
}

void TuningDealerArt::backdrop(const home::HomeArt& kit, int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out,
                               double weight) {
    const size_t from = out.size();
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;
    kit.walk(cx, kTocTuningBackdrop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (weight >= 1.0) return;
    for (size_t i = from; i < out.size(); ++i)
        for (GsVtx& p : out[i].verts) p.a = static_cast<int32_t>(std::floor(p.a * weight + 0.5));
}

void TuningDealerArt::draw_top(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const TuningDealer& v,
                               const SeqLens& lens) {
    const int64_t c = std::max<int64_t>(L - v.entry_from, 0);
    kit.play_seq(cx, kTocTuningBg, kSeqTuningBgIn, c, false, true);
    if (c >= lens.tuning_bg_in) {
        kit.play_seq(cx, kTocTuningBg, kSeqTuningBgLoop, c - lens.tuning_bg_in, true, true);
    }
    kit.walk(cx, kTocTuningBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 19585: seq 0x27C in (part 14 title, 16 bar, 17 icons, group 19 opening frames 10..13);
    // group 18 parts 6..9 gold cards; part 15 label text (0xDC8 + n) from end of 0x27C.
    kit.play_seq(cx, kTocTuningTop, kSeqTuningTopIn, c, false, true);
    const bool open = c >= lens.tuning_top_in;
    const bool show_light = open && v.fade_out_at < 0 && v.state == TuningDealerState::kTop;
    const double bl = DayShopArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    if (const UiComp* cards = DayShopArt::children(kit, kTocTuningTop, 18u)) {
        for (uint32_t i = 0; i < cards->n; ++i) {
            cx.ov[{kTocTuningTop, cards->first + i}][kPropAlpha] =
                (show_light && static_cast<int>(i) == v.top_cursor) ? bl : 0.0;
        }
    }
    kit.walk(cx, kTocTuningTop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open) {
        DayShopArt::put_msg(kit, cx, kTocTuningTop, 15u, kMsgTopLabel0 + static_cast<uint32_t>(v.top_cursor));
    }
}

void TuningDealerArt::draw_car_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const TuningDealer& v,
                                    const SeqLens& lens) {
    const bool closing = v.panel_out >= 0;
    const int64_t c = std::max<int64_t>(L - (closing ? v.panel_out : v.panel_from), 0);
    kit.play_seq(cx, kTocTuningMenu, closing ? kSeqTuningMenuOut : kSeqTuningMenuIn, c, false);
    const bool open = !closing && c >= lens.tuning_menu_in;
    const double bl = DayShopArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    // 19592: group 14 parts 5..7 gold cards; group 15 opening frames 8..10; 12 bar; 13 icons; 11 label text.
    if (const UiComp* cards = DayShopArt::children(kit, kTocTuningMenu, 14u)) {
        for (uint32_t i = 0; i < cards->n; ++i) {
            cx.ov[{kTocTuningMenu, cards->first + i}][kPropAlpha] =
                (open && static_cast<int>(i) == v.car_menu_cursor) ? bl : 0.0;
        }
    }
    kit.walk(cx, kTocTuningMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open) {
        const int idx = std::clamp(v.car_menu_cursor, 0, kTuningMenuItems - 1);
        DayShopArt::put_msg(kit, cx, kTocTuningMenu, 11u, kMsgMenuLabels[idx]);
    }
}

void TuningDealerArt::draw(const home::HomeArt& kit, int64_t L, const TuningDealer& v, const game::DealerData& data,
                           const SeqLens& lens, const GpuTexture& fb, std::vector<GsDraw>& out) {
    if (L < v.first) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.car_pkid = 19305;
    cx.cp_add = v.unshown_k;
    cx.fb = &fb;
    cx.out = &out;

    if (!v.shows_car()) {
        draw_top(kit, cx, L, v, lens);
    } else {
        const bool owned = v.shows_owned_car();
        const int owned_idx = v.current_owned_index();
        const int shown_model = owned ? v.current_owned_model(kit.save()) : v.current_car_model();

        cx.frame_ov[{kTocCarName, 0u}] = static_cast<uint32_t>(shown_model);
        kit.play_seq(cx, kTocCarName, kSeqName, std::max<int64_t>(L - v.name_from, 0), false);
        cx.ov[{kTocCarName, 1u}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocCarName, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        const int64_t row_from = v.dots_from >= 0 ? v.dots_from : v.entry_from;
        if (v.state == TuningDealerState::kCar) {
            DayShopArt::draw_car_list(kit, cx, L, 0, 1, row_from, v.dots_out, v.blink_from, false);
        } else if (v.state == TuningDealerState::kTradeCar) {
            DayShopArt::draw_car_list(kit, cx, L, owned_idx, std::max(1, kit.save().owned_cars()), row_from, v.dots_out,
                                      v.blink_from, true);
        }

        if (v.state == TuningDealerState::kColours || v.col_out >= 0) {
            DayShopArt::draw_colours(kit, cx, L, v.col_from, v.col_out, v.blink_from, v.current_car_model(), v.colour,
                                     v.colour_count, v.colour_win, data, lens);
        }

        // Stats block: figures of the record itself (stock record at sys+0x3880 or owned car), no comparison marks.
        cx.car_index = owned ? owned_idx : -1;
        kit.car_block(cx, nullptr, false);

        if (!v.hides_price()) {
            const int32_t price_shown = owned
                ? game::trade_value(game::owned_car_record(kit.save(), owned_idx), true, data, 5)
                : v.current_car_price(data);
            const bool is_cur = owned && owned_idx == kit.save().current_index();
            DayShopArt::draw_price(kit, cx, price_shown, is_cur, owned, v.shows_r1() ? row_from : -1);
        }
    }

    // Non-modal panels drawn over the 3D view and under the header/help bar.
    switch (v.state) {
    case TuningDealerState::kCarMenu:
        draw_car_menu(kit, cx, L, v, lens);
        break;
    case TuningDealerState::kPayment:
        DayShopArt::draw_payment_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.pay_cursor, v.has_owned,
                                       kit.car(-1).stats.maker_msg, v.current_car_model(), lens);
        break;
    case TuningDealerState::kTradeChoice:
        DayShopArt::draw_trade_choice_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.trade_choice_cursor,
                                            v.base_price_k, v.trade_val_all_k, v.trade_val_car_k, lens);
        break;
    case TuningDealerState::kTradeConfirm:
        DayShopArt::draw_trade_confirm_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from,
                                             v.trade_confirm_cursor, kit.car(v.current_owned_index()).stats.maker_msg,
                                             v.current_owned_model(kit.save()), kit.car(-1).stats.maker_msg,
                                             v.current_car_model(), lens);
        break;
    default:
        break;
    }

    // Header (day) and help bar: SELECT / SHORT CUT MENU greyed on every state.
    DayShopArt::draw_header_and_help(kit, cx, v.help_msg(), true);

    // Modal notices and YES/NO dialogs drawn over header and help bar.
    switch (v.state) {
    case TuningDealerState::kNoMoney:
        DayShopArt::draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgNoMoney);
        break;
    case TuningDealerState::kGarageFull:
        DayShopArt::draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgGarageFull);
        break;
    case TuningDealerState::kNoMoneyTrade:
        DayShopArt::draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgNoMoneyTrade);
        break;
    case TuningDealerState::kChangeCar:
        DayShopArt::draw_ask_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.fade_out_at, v.ask_cursor,
                                   lens, kMsgChangeCar);
        break;
    case TuningDealerState::kNumberPlate:
        DayShopArt::draw_ask_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.fade_out_at, v.ask_cursor,
                                   lens, kMsgPlate);
        break;
    default:
        break;
    }

    DayShopArt::draw_fade(kit, cx, L, v.fade_out_at, v.fade_in_from);
}

}  // namespace dayshop
