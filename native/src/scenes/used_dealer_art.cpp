#include "scenes/used_dealer_art.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "scenes/day_shop_art.h"
#include "scenes/info_text.h"

namespace dayshop {
namespace {

using garage::InfoText;
using garage::TextArg;

// Package TOC ids (dealers.md 4.2).
constexpr uint32_t kTocUsedBg = 19373;       // 0xA3
constexpr uint32_t kTocUsedIcons = 19374;    // 0xA4
constexpr uint32_t kTocUsedBackdrop = 19375; // 0xA6
constexpr uint32_t kTocUsedTitle = 19609;    // 0xA5
constexpr uint32_t kTocUsedBuy = 19591;      // 0xA7
constexpr uint32_t kTocUsedSell = 19593;     // 0x73
constexpr uint32_t kTocCarName = 19448;      // 0x0E

// Sequences.
constexpr int kSeqBlink = 0;
constexpr int kSeqName = 0x2C;
constexpr int kSeqUsedBgIn = 0x5C;
constexpr int kSeqUsedBgLoop = 0x5D;
constexpr int kSeqUsedIconsIn = 0x5E;
constexpr int kSeqUsedTitleIn = 0x27A;
constexpr int kSeqUsedBuyIn = 0x234;
constexpr int kSeqUsedBuyOut = 0x235;
constexpr int kSeqUsedSellIn = 0x232;
constexpr int kSeqUsedSellOut = 0x233;

// Node properties.
constexpr int kPropAlpha = 15;

// Messages.
constexpr uint32_t kMsgTopLabel0 = 0xDB1;      // BUY CAR / SELL CAR
constexpr uint32_t kMsgCarMenuLabel0 = 0xDB5;  // BUY / DEMONSTRATION MODEL
constexpr uint32_t kMsgEmptyMarket = 0xDBA;
constexpr uint32_t kMsgNoMoney = 0xDA1;
constexpr uint32_t kMsgGarageFull = 0xDA2;
constexpr uint32_t kMsgNoMoneyTrade = 0xDAF;
constexpr uint32_t kMsgChangeCar = 0xDA4;
constexpr uint32_t kMsgPlate = 0xDA5;
constexpr uint32_t kMsgOnlyOneCar = 0xDC7;
constexpr uint32_t kMsgCannotSellCurrent = 0xDC6;
constexpr uint32_t kMsgSellAll = 0xDBC;
constexpr uint32_t kMsgSellPanel = 0xDC3;
constexpr uint32_t kMsgSellConfirm = 0xDC4;
constexpr uint32_t kMsgSold = 0xDC5;

constexpr double kDisabledAlpha = 0.3;
constexpr int64_t kTopLabelFrom = 41;

}  // namespace

bool UsedDealerArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    const uint32_t pkgs[] = {
        kTocUsedBg, kTocUsedIcons, kTocUsedBackdrop, kTocUsedTitle, kTocUsedBuy, kTocUsedSell,
    };
    for (uint32_t id : pkgs) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "USED DEALER package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void UsedDealerArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto len = [&](int seq, int64_t fb) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fb;
    };
    lens.used_bg_in = len(kSeqUsedBgIn, lens.used_bg_in);
    lens.used_bg_loop = len(kSeqUsedBgLoop, lens.used_bg_loop);
    lens.used_title_in = len(kSeqUsedTitleIn, lens.used_title_in);
    lens.used_icons_in = len(kSeqUsedIconsIn, lens.used_icons_in);
    lens.used_buy_in = len(kSeqUsedBuyIn, lens.used_buy_in);
    lens.used_buy_out = len(kSeqUsedBuyOut, lens.used_buy_out);
    lens.used_sell_in = len(kSeqUsedSellIn, lens.used_sell_in);
    lens.used_sell_out = len(kSeqUsedSellOut, lens.used_sell_out);
}

void UsedDealerArt::backdrop(const home::HomeArt& kit, int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out,
                             double weight) {
    const size_t from = out.size();
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;
    kit.walk(cx, kTocUsedBackdrop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (weight >= 1.0) return;
    for (size_t i = from; i < out.size(); ++i)
        for (GsVtx& p : out[i].verts) p.a = static_cast<int32_t>(std::floor(p.a * weight + 0.5));
}

void UsedDealerArt::draw_top(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const UsedDealer& v,
                             const SeqLens& lens) {
    const int64_t c = std::max<int64_t>(L - v.entry_from, 0);
    kit.play_seq(cx, kTocUsedBg, kSeqUsedBgIn, c, false, true);
    if (c >= lens.used_bg_in) {
        kit.play_seq(cx, kTocUsedBg, kSeqUsedBgLoop, c - lens.used_bg_in, true, true);
    }
    kit.walk(cx, kTocUsedBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Title and label bar 19609 (part 2 title, part 4 bar, part 3 label text from label 41).
    kit.play_seq(cx, kTocUsedTitle, kSeqUsedTitleIn, c, false, true);
    kit.walk(cx, kTocUsedTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (c >= kTopLabelFrom) {
        DayShopArt::put_msg(kit, cx, kTocUsedTitle, 3u, kMsgTopLabel0 + static_cast<uint32_t>(v.top_cursor));
    }

    // Icons 19374: parts 4, 5 opening frames, group 6 icons, group 7 parts 2, 3 gold cards.
    kit.play_seq(cx, kTocUsedIcons, kSeqUsedIconsIn, c, false, true);
    const bool open = c >= lens.used_icons_in;
    const bool show_light = open && v.fade_out_at < 0 && v.state == UsedDealerState::kTop;
    const double bl = DayShopArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    if (const UiComp* icons = DayShopArt::children(kit, kTocUsedIcons, 6u)) {
        if (icons->n >= 2 && !v.has_owned) {
            const uint32_t sell_part = icons->first + 1;
            auto& node = cx.ov[{kTocUsedIcons, sell_part}];
            const double cur = node.count(kPropAlpha) ? node[kPropAlpha] : kit.node_default(kTocUsedIcons, sell_part, kPropAlpha);
            node[kPropAlpha] = cur * kDisabledAlpha;
        }
    }
    if (const UiComp* cards = DayShopArt::children(kit, kTocUsedIcons, 7u)) {
        for (uint32_t i = 0; i < cards->n; ++i) {
            cx.ov[{kTocUsedIcons, cards->first + i}][kPropAlpha] =
                (show_light && static_cast<int>(i) == v.top_cursor) ? bl : 0.0;
        }
    }
    kit.walk(cx, kTocUsedIcons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

void UsedDealerArt::draw_car_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const UsedDealer& v,
                                  const SeqLens& lens) {
    const bool closing = v.panel_out >= 0;
    const int64_t c = std::max<int64_t>(L - (closing ? v.panel_out : v.panel_from), 0);
    kit.play_seq(cx, kTocUsedBuy, closing ? kSeqUsedBuyOut : kSeqUsedBuyIn, c, false);
    const bool open = !closing && c >= lens.used_buy_in;
    const double bl = DayShopArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    if (const UiComp* cards = DayShopArt::children(kit, kTocUsedBuy, 11u)) {
        for (uint32_t i = 0; i < cards->n; ++i) {
            cx.ov[{kTocUsedBuy, cards->first + i}][kPropAlpha] =
                (open && static_cast<int>(i) == v.car_menu_cursor) ? bl : 0.0;
        }
    }
    kit.walk(cx, kTocUsedBuy, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open) {
        DayShopArt::put_msg(kit, cx, kTocUsedBuy, 8u, kMsgCarMenuLabel0 + static_cast<uint32_t>(v.car_menu_cursor));
    }
}

void UsedDealerArt::draw_sell_choice(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const UsedDealer& v,
                                     const SeqLens& lens) {
    const bool closing = v.panel_out >= 0;
    const int64_t c = std::max<int64_t>(L - (closing ? v.panel_out : v.panel_from), 0);
    kit.play_seq(cx, kTocUsedSell, closing ? kSeqUsedSellOut : kSeqUsedSellIn, c, false);
    const bool open = !closing && c >= lens.used_sell_in;
    const double bl = DayShopArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    if (const UiComp* hl = DayShopArt::children(kit, kTocUsedSell, 50u)) {
        for (uint32_t i = 0; i < hl->n; ++i) {
            cx.ov[{kTocUsedSell, hl->first + i}][kPropAlpha] =
                (open && static_cast<int>(i) == v.sell_choice_cursor) ? bl : 0.0;
        }
    }
    kit.walk(cx, kTocUsedSell, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    const int model = v.current_owned_model(kit.save());
    const int maker_msg = kit.car(v.current_owned_index()).stats.maker_msg;
    const TextArg mk = InfoText::message(kit, static_cast<uint32_t>(maker_msg));
    const TextArg full = InfoText::message(kit, 0x16u + static_cast<uint32_t>(model));
    const TextArg shrt = InfoText::message(kit, 0x142u + static_cast<uint32_t>(model));
    DayShopArt::put_centred_lines(kit, cx, kTocUsedSell, 0u, InfoText::message(kit, kMsgSellPanel, {mk, full, shrt}));
    for (uint32_t i = 0; i < 3; ++i) {
        DayShopArt::put_msg(kit, cx, kTocUsedSell, 1u + i, kMsgSellAll + i);
    }
    DayShopArt::put_price_box(kit, cx, kTocUsedSell, 4u, v.sell_val_all_k);
    DayShopArt::put_price_box(kit, cx, kTocUsedSell, 5u, v.sell_val_car_k);
}

void UsedDealerArt::draw(const home::HomeArt& kit, int64_t L, const UsedDealer& v, const game::DealerData& data,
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
        const int shown_model = owned ? v.current_owned_model(kit.save()) : v.current_listing_model();

        cx.frame_ov[{kTocCarName, 0u}] = static_cast<uint32_t>(shown_model);
        kit.play_seq(cx, kTocCarName, kSeqName, std::max<int64_t>(L - v.name_from, 0), false);
        cx.ov[{kTocCarName, 1u}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocCarName, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        // Leaving the listings and the cars to sell hides the row at once; the cars to trade fade out.
        const int64_t row_from = v.dots_from >= 0 ? v.dots_from : v.entry_from;
        if (v.state == UsedDealerState::kListings && v.dots_out < 0) {
            DayShopArt::draw_car_list(kit, cx, L, v.listing_cursor, static_cast<int>(v.listings.size()), row_from, -1,
                                      v.blink_from, true, lens.dots_in);
        } else if (v.state == UsedDealerState::kTradeCar || (v.state == UsedDealerState::kSellList && v.dots_out < 0)) {
            DayShopArt::draw_car_list(kit, cx, L, owned_idx, std::max(1, kit.save().owned_cars()), row_from, v.dots_out,
                                      v.blink_from, true, v.state == UsedDealerState::kSellList ? lens.dots_in : 0);
        }

        // Stats block: figures of the record itself (listing at sys+0x3880 or owned car), no comparison marks.
        cx.car_index = owned ? owned_idx : -1;
        kit.car_block(cx, nullptr, false);

        if (!v.hides_price()) {
            const int32_t price_shown = owned
                ? game::trade_value(game::owned_car_record(kit.save(), owned_idx), true, data, v.list_after_pages ? 5 : 6)
                : v.current_listing_price(data);
            const bool is_cur = owned && owned_idx == kit.save().current_index();
            DayShopArt::draw_price(kit, cx, price_shown, is_cur, owned,
                                   v.shows_r1() ? (v.dots_from >= 0 ? v.dots_from : v.entry_from) : -1);
        }
    }

    // Non-modal panels drawn over the 3D view and under the header/help bar.
    switch (v.state) {
    case UsedDealerState::kCarMenu:
        draw_car_menu(kit, cx, L, v, lens);
        break;
    case UsedDealerState::kPayment:
        DayShopArt::draw_payment_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.pay_cursor, v.has_owned,
                                       kit.car(-1).stats.maker_msg, v.current_listing_model(), lens);
        break;
    case UsedDealerState::kTradeChoice:
        DayShopArt::draw_trade_choice_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.trade_choice_cursor,
                                            v.base_price_k, v.trade_val_all_k, v.trade_val_car_k, lens);
        break;
    case UsedDealerState::kTradeConfirm:
        DayShopArt::draw_trade_confirm_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from,
                                             v.trade_confirm_cursor, kit.car(v.current_owned_index()).stats.maker_msg,
                                             v.current_owned_model(kit.save()), kit.car(-1).stats.maker_msg,
                                             v.current_listing_model(), lens);
        break;
    case UsedDealerState::kSellChoice:
        draw_sell_choice(kit, cx, L, v, lens);
        break;
    default:
        break;
    }

    // Header (day) and help bar.
    DayShopArt::draw_header_and_help(kit, cx, v.help_msg(), true);

    // Modal notices and YES/NO dialogs drawn over header and help bar.
    switch (v.state) {
    case UsedDealerState::kEmptyMarket:
        DayShopArt::draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgEmptyMarket);
        break;
    case UsedDealerState::kNoMoney:
        DayShopArt::draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgNoMoney);
        break;
    case UsedDealerState::kGarageFull:
        DayShopArt::draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgGarageFull);
        break;
    case UsedDealerState::kNoMoneyTrade:
        DayShopArt::draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgNoMoneyTrade);
        break;
    case UsedDealerState::kOnlyOneCar:
        DayShopArt::draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgOnlyOneCar);
        break;
    case UsedDealerState::kCannotSellCurrent:
        DayShopArt::draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgCannotSellCurrent);
        break;
    case UsedDealerState::kSoldNotice: {
        const int model = v.current_owned_model(kit.save());
        const int maker_msg = kit.car(v.current_owned_index()).stats.maker_msg;
        const std::vector<TextArg> args = {
            InfoText::message(kit, static_cast<uint32_t>(maker_msg)),
            InfoText::message(kit, 0x16u + static_cast<uint32_t>(model)),
            InfoText::message(kit, 0x142u + static_cast<uint32_t>(model)),
        };
        DayShopArt::draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgSold, args);
        break;
    }
    case UsedDealerState::kChangeCar:
        DayShopArt::draw_ask_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.fade_out_at, v.ask_cursor,
                                   lens, kMsgChangeCar);
        break;
    case UsedDealerState::kNumberPlate:
        DayShopArt::draw_ask_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.fade_out_at, v.ask_cursor,
                                   lens, kMsgPlate);
        break;
    case UsedDealerState::kSellConfirm: {
        const int model = v.current_owned_model(kit.save());
        const int maker_msg = kit.car(v.current_owned_index()).stats.maker_msg;
        const std::vector<TextArg> args = {
            InfoText::message(kit, static_cast<uint32_t>(maker_msg)),
            InfoText::message(kit, 0x16u + static_cast<uint32_t>(model)),
            InfoText::message(kit, 0x142u + static_cast<uint32_t>(model)),
        };
        DayShopArt::draw_ask_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.fade_out_at, v.ask_cursor,
                                   lens, kMsgSellConfirm, args);
        break;
    }
    default:
        break;
    }

    DayShopArt::draw_fade(kit, cx, L, v.fade_out_at, v.fade_in_from);
}

}  // namespace dayshop
