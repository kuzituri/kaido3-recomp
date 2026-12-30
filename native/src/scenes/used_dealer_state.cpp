#include "scenes/used_dealer_state.h"

#include "game/new_game.h"
#include "input/pad_state.h"

namespace dayshop {
namespace {

int64_t panel_in_len(UsedDealerState s, const SeqLens& lens) {
    switch (s) {
    case UsedDealerState::kCarMenu: return lens.used_buy_in;
    case UsedDealerState::kPayment: return lens.pay_in;
    case UsedDealerState::kTradeChoice: return lens.trade_in;
    case UsedDealerState::kTradeConfirm: return lens.conf_in;
    case UsedDealerState::kSellChoice: return lens.used_sell_in;
    case UsedDealerState::kEmptyMarket:
    case UsedDealerState::kNoMoney:
    case UsedDealerState::kGarageFull:
    case UsedDealerState::kNoMoneyTrade:
    case UsedDealerState::kOnlyOneCar:
    case UsedDealerState::kCannotSellCurrent:
    case UsedDealerState::kSoldNotice: return lens.notice_in;
    case UsedDealerState::kChangeCar:
    case UsedDealerState::kNumberPlate:
    case UsedDealerState::kSellConfirm: return lens.ask_in;
    default: return 0;
    }
}

int64_t panel_out_len(UsedDealerState s, const SeqLens& lens) {
    switch (s) {
    case UsedDealerState::kCarMenu: return lens.used_buy_out;
    case UsedDealerState::kPayment: return lens.pay_out;
    case UsedDealerState::kTradeChoice: return lens.trade_out;
    case UsedDealerState::kTradeConfirm: return lens.conf_out;
    case UsedDealerState::kSellChoice: return lens.used_sell_out;
    case UsedDealerState::kEmptyMarket:
    case UsedDealerState::kNoMoney:
    case UsedDealerState::kGarageFull:
    case UsedDealerState::kNoMoneyTrade:
    case UsedDealerState::kOnlyOneCar:
    case UsedDealerState::kCannotSellCurrent:
    case UsedDealerState::kSoldNotice: return lens.notice_out;
    case UsedDealerState::kChangeCar:
    case UsedDealerState::kNumberPlate:
    case UsedDealerState::kSellConfirm: return lens.ask_out;
    default: return 0;
    }
}

bool is_panel_state(UsedDealerState s) {
    switch (s) {
    case UsedDealerState::kEmptyMarket:
    case UsedDealerState::kCarMenu:
    case UsedDealerState::kPayment:
    case UsedDealerState::kNoMoney:
    case UsedDealerState::kGarageFull:
    case UsedDealerState::kTradeChoice:
    case UsedDealerState::kTradeConfirm:
    case UsedDealerState::kNoMoneyTrade:
    case UsedDealerState::kChangeCar:
    case UsedDealerState::kNumberPlate:
    case UsedDealerState::kOnlyOneCar:
    case UsedDealerState::kCannotSellCurrent:
    case UsedDealerState::kSellChoice:
    case UsedDealerState::kSellConfirm:
    case UsedDealerState::kSoldNotice:
        return true;
    default:
        return false;
    }
}

}  // namespace

void UsedDealer::open(int64_t from, const saveio::SaveData* save, const SeqLens& lens) {
    *this = UsedDealer{};
    first = from;
    enter_top(from, 0, save, lens);
}

void UsedDealer::enter_top(int64_t L, int cursor, const saveio::SaveData* save, const SeqLens& lens) {
    state = UsedDealerState::kTop;
    unshown_k = 0;
    entry_from = L;
    fade_in_from = L;
    fade_out_at = -1;
    pending_at = -1;
    pending = Pending::kNone;
    panel_from = panel_out = -1;
    dots_from = dots_out = -1;
    top_cursor = std::clamp(cursor, 0, 1);
    has_owned = save && save->usable() && save->owned_cars() > 0;
    listings = (save && save->usable()) ? game::used_listings(*save) : std::vector<game::UsedListing>{};
    blink_from = L + lens.used_icons_in;
}

void UsedDealer::enter_listings(int64_t L, const saveio::SaveData* save, const game::DealerData& data,
                                const SeqLens& lens) {
    state = UsedDealerState::kListings;
    entry_from = L;
    fade_in_from = L;
    fade_out_at = -1;
    pending_at = -1;
    pending = Pending::kNone;
    panel_from = panel_out = -1;
    dots_from = L;
    dots_out = -1;
    name_from = L;
    car_ready = false;
    has_owned = save && save->usable() && save->owned_cars() > 0;
    listings = (save && save->usable()) ? game::used_listings(*save) : std::vector<game::UsedListing>{};
    listing_cursor = 0;
    base_price_k = current_listing_price(data);
    blink_from = L + lens.dots_in;
}

void UsedDealer::enter_sell_list(int64_t L, const saveio::SaveData* save, const game::DealerData& data,
                                 const SeqLens& lens) {
    (void)data;
    state = UsedDealerState::kSellList;
    entry_from = L;
    fade_in_from = L;
    fade_out_at = -1;
    pending_at = -1;
    pending = Pending::kNone;
    panel_from = panel_out = -1;
    dots_from = L;
    dots_out = -1;
    name_from = L;
    car_ready = false;
    has_owned = save && save->usable() && save->owned_cars() > 0;
    sell_car_cursor = 0;
    blink_from = L + lens.dots_in;
}

void UsedDealer::start_fade(int64_t L, int64_t delay, Pending next) {
    fade_out_at = L;
    pending_at = L + delay;
    pending = next;
}

void UsedDealer::open_panel(int64_t L, UsedDealerState target, const SeqLens& lens) {
    state = target;
    panel_from = L;
    panel_out = -1;
    blink_from = L + panel_in_len(target, lens);
}

void UsedDealer::resume(int64_t from, const SeqLens& lens) {
    fade_out_at = -1;
    fade_in_from = from;
    list_after_pages = shows_r1();
    if (shows_r1()) return;
    open_panel(from, state, lens);
    if (state == UsedDealerState::kCarMenu) blink_from -= 4;   // FIT
}

void UsedDealer::close_panel(int64_t L, UsedDealerState next) {
    panel_out = L;
    panel_next = next;
}

void UsedDealer::commit_add_or_trade(saveio::SaveData* save, const game::DealerData& data, bool make_current) {
    if (commit_done || !save || !save->usable()) return;
    if (is_trade) {
        game::trade_car(*save, pending_listing.record, trade_car_cursor, make_current, trade_all, data);
    } else {
        game::add_car(*save, pending_listing.record, make_current, data.car_db);
    }
    commit_done = true;
}

void UsedDealer::after_plate(int64_t L, saveio::SaveData* save) {
    plate_pending = false;
    if (save && save->usable() && game::no_car_yet(*save)) {
        game::remove_dealer_event(*save, 9);
        bought_first_car = true;
    }
    if (bought_first_car) {
        leave_home_first = true;
        fade_out_at = L;
        pending_at = -1;
        pending = Pending::kNone;
    } else {
        leave_shop = true;
        fade_out_at = L;
        pending_at = -1;
        pending = Pending::kNone;
    }
}

bool UsedDealer::shows_car() const {
    return state != UsedDealerState::kTop && state != UsedDealerState::kEmptyMarket &&
           state != UsedDealerState::kOnlyOneCar;
}

bool UsedDealer::shows_owned_car() const {
    return state == UsedDealerState::kTradeCar || state == UsedDealerState::kTradeChoice ||
           state == UsedDealerState::kTradeConfirm || state == UsedDealerState::kNoMoneyTrade ||
           state == UsedDealerState::kSellList || state == UsedDealerState::kSellChoice ||
           state == UsedDealerState::kSellConfirm || state == UsedDealerState::kSoldNotice ||
           state == UsedDealerState::kCannotSellCurrent;
}

bool UsedDealer::shows_r1() const {
    return state == UsedDealerState::kTradeCar || state == UsedDealerState::kSellList;
}

bool UsedDealer::hides_price() const {
    return state == UsedDealerState::kChangeCar || state == UsedDealerState::kNumberPlate;
}

const game::UsedListing* UsedDealer::current_listing() const {
    if (listings.empty()) return nullptr;
    const int i = std::clamp(listing_cursor, 0, static_cast<int>(listings.size()) - 1);
    return &listings[static_cast<size_t>(i)];
}

int UsedDealer::current_listing_model() const {
    const game::UsedListing* l = current_listing();
    if (!l) return 0;
    return static_cast<int>(l->record[0x08] | (l->record[0x09] << 8));
}

int UsedDealer::current_owned_index() const {
    return (state == UsedDealerState::kSellList || state == UsedDealerState::kSellChoice ||
            state == UsedDealerState::kSellConfirm || state == UsedDealerState::kSoldNotice ||
            state == UsedDealerState::kCannotSellCurrent)
               ? sell_car_cursor
               : trade_car_cursor;
}

int UsedDealer::current_owned_model(const saveio::SaveData& save) const {
    const uint8_t* rec = game::owned_car_record(save, current_owned_index());
    if (!rec) return 0;
    return static_cast<int>(rec[0x08] | (rec[0x09] << 8));
}

int32_t UsedDealer::current_listing_price(const game::DealerData& data) const {
    const game::UsedListing* l = current_listing();
    if (!l) return 0;
    return game::used_price(*l, data);
}

int64_t UsedDealer::exit_label() const {
    if (leave_shop && fade_out_at >= 0) return fade_out_at + used_to_shop_delay();
    if (leave_home_first && fade_out_at >= 0) return fade_out_at + dealer_to_home_delay();
    return -1;
}

uint32_t UsedDealer::help_msg() const {
    switch (state) {
    case UsedDealerState::kTop: return 0xDB3u + static_cast<uint32_t>(std::clamp(top_cursor, 0, 1));
    case UsedDealerState::kListings: return 0xD99u;
    case UsedDealerState::kCarMenu: return 0xDB8u + static_cast<uint32_t>(std::clamp(car_menu_cursor, 0, 1));
    case UsedDealerState::kPayment: return 0xD9Eu + static_cast<uint32_t>(std::clamp(pay_cursor, 0, 2));
    case UsedDealerState::kTradeCar: return 0xDACu;
    case UsedDealerState::kTradeChoice: return 0xDA9u + static_cast<uint32_t>(std::clamp(trade_choice_cursor, 0, 2));
    case UsedDealerState::kSellList: return 0xDC2u;
    case UsedDealerState::kSellChoice: return 0xDBFu + static_cast<uint32_t>(std::clamp(sell_choice_cursor, 0, 2));
    default: return 0x32Eu;
    }
}

bool UsedDealer::steady(int64_t L, const SeqLens& lens) const {
    if (leave_shop || leave_home_first || plate_pending) return false;
    if (fade_out_at >= 0 || pending_at >= 0) return false;
    if (panel_out >= 0 || dots_out >= 0) return false;
    switch (state) {
    case UsedDealerState::kTop:
        return L >= entry_from + std::max(lens.used_icons_in, lens.used_title_in);
    case UsedDealerState::kListings:
    case UsedDealerState::kTradeCar:
    case UsedDealerState::kSellList:
        return L >= dots_from + lens.dots_in;
    default:
        return panel_from >= 0 && L >= panel_from + panel_in_len(state, lens);
    }
}

void UsedDealer::update(int64_t L, saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens) {
    if (leave_shop || leave_home_first || plate_pending) return;

    if (pending_at >= 0 && L >= pending_at) {
        const Pending next = pending;
        pending_at = -1;
        fade_out_at = -1;
        pending = Pending::kNone;
        switch (next) {
        case Pending::kTop:
            enter_top(L, top_cursor, save, lens);
            break;
        case Pending::kListings:
            enter_listings(L, save, data, lens);
            break;
        case Pending::kSellList:
            enter_sell_list(L, save, data, lens);
            break;
        case Pending::kCommitSaleToTop:
            if (save && save->usable()) {
                game::sell_car(*save, sell_car_cursor, sell_all, final_price_k, data);
            }
            enter_top(L, 1, save, lens);
            break;
        default:
            break;
        }
        return;
    }

    if (dots_out >= 0 && L >= dots_out + lens.dots_out + kNextPanelDelay) {
        dots_out = -1;
        car_menu_cursor = 0;
        open_panel(L, state == UsedDealerState::kTradeCar  ? UsedDealerState::kTradeChoice
                      : state == UsedDealerState::kSellList ? UsedDealerState::kSellChoice
                                                            : UsedDealerState::kCarMenu, lens);
        return;
    }

    if (panel_out >= 0 && L >= panel_out + panel_out_len(state, lens) + kNextPanelDelay) {
        const UsedDealerState from_st = state;
        const UsedDealerState next = panel_next;
        panel_out = -1;
        panel_from = -1;

        // Leave hooks (dealers.md 4.4).
        if (from_st == UsedDealerState::kPayment && next == UsedDealerState::kNumberPlate) {
            commit_add_or_trade(save, data, true);
        } else if (from_st == UsedDealerState::kTradeConfirm && next == UsedDealerState::kNumberPlate) {
            commit_add_or_trade(save, data, true);
        } else if (from_st == UsedDealerState::kChangeCar && next == UsedDealerState::kNumberPlate) {
            commit_add_or_trade(save, data, pending_make_current);
        }
        // The bought car comes back after the trade: its name fades in again.
        if (from_st == UsedDealerState::kTradeConfirm && (next == UsedDealerState::kChangeCar || next == UsedDealerState::kNumberPlate)) name_from = L;

        if (next == UsedDealerState::kListings) {
            state = UsedDealerState::kListings;
            dots_from = L;
            dots_out = -1;
            blink_from = L + lens.dots_in;
        } else if (next == UsedDealerState::kTradeCar) {
            state = UsedDealerState::kTradeCar;
            dots_from = L;
            dots_out = -1;
            trade_car_cursor = 0;
            name_from = L;
            blink_from = L + lens.dots_in;
        } else if (next == UsedDealerState::kSellList) {
            state = UsedDealerState::kSellList;
            dots_from = L;
            dots_out = -1;
            blink_from = L + lens.dots_in;
        } else if (next == UsedDealerState::kTop) {
            state = UsedDealerState::kTop;
            blink_from = L;
        } else if (is_panel_state(next)) {
            open_panel(L, next, lens);
        }
    }
}

UsedDealer::Event UsedDealer::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data,
                                   const SeqLens& lens) {
    if (!steady(L, lens)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    switch (state) {
    case UsedDealerState::kTop: {
        if (lr != 0) {
            const int next = std::clamp(top_cursor + lr, 0, 1);
            if (next == top_cursor) return Event::kBlocked;
            top_cursor = next;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            leave_shop = true;
            fade_out_at = L;
            return Event::kExitShop;
        }
        if (ok) {
            if (top_cursor == 0) {
                listings = (save && save->usable()) ? game::used_listings(*save) : std::vector<game::UsedListing>{};
                if (listings.empty()) {
                    open_panel(L, UsedDealerState::kEmptyMarket, lens);
                } else {
                    start_fade(L, dealer_to_cars_delay(), Pending::kListings);
                }
                return Event::kOk;
            }
            const int owned = (save && save->usable()) ? save->owned_cars() : 0;
            if (owned <= 0) return Event::kBlocked;
            if (owned == 1) {
                open_panel(L, UsedDealerState::kOnlyOneCar, lens);
            } else {
                start_fade(L, dealer_to_cars_delay(), Pending::kSellList);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case UsedDealerState::kEmptyMarket:
    case UsedDealerState::kOnlyOneCar:
        if (!ok && !cancel) return Event::kNone;
        close_panel(L, UsedDealerState::kTop);
        return ok ? Event::kOk : Event::kCancel;

    case UsedDealerState::kListings: {
        if (lr != 0) {
            const int n = static_cast<int>(listings.size());
            if (n <= 1) return Event::kBlocked;
            listing_cursor = (listing_cursor + lr + n) % n;
            base_price_k = current_listing_price(data);
            name_from = L;
            car_ready = false;
            blink_from = L;
            return Event::kLoadListing;
        }
        if (ok) {
            if (!car_ready || listings.empty()) return Event::kBlocked;
            dots_out = L;
            return Event::kOk;
        }
        if (cancel) {
            start_fade(L, dealer_to_makers_delay(), Pending::kTop);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case UsedDealerState::kCarMenu: {
        if (lr != 0) {
            const int next = std::clamp(car_menu_cursor + lr, 0, 1);
            if (next == car_menu_cursor) return Event::kBlocked;
            car_menu_cursor = next;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if (car_menu_cursor == 1) return save && game::no_car_yet(*save) ? Event::kBlocked : Event::kDemo;
            pay_cursor = 0;
            close_panel(L, UsedDealerState::kPayment);
            return Event::kOk;
        }
        if (cancel) {
            close_panel(L, UsedDealerState::kListings);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case UsedDealerState::kPayment: {
        const bool can_trade = has_owned;
        if (ud != 0) {
            int next = pay_cursor;
            for (int step = 0; step < 3; ++step) {
                next += ud;
                if (next < 0 || next > 2) break;
                if (next == 1 && !can_trade) continue;
                pay_cursor = next;
                blink_from = L;
                return Event::kMove;
            }
            return Event::kNone;
        }
        if (cancel) {
            if (pay_cursor != 2) {
                pay_cursor = 2;
                blink_from = L;
            }
            return Event::kCancel;
        }
        if (ok) {
            if (pay_cursor == 2) {
                close_panel(L, UsedDealerState::kCarMenu);
                return Event::kOk;
            }
            if (pay_cursor == 1) {
                if (!can_trade) return Event::kBlocked;
                is_trade = true;
                close_panel(L, UsedDealerState::kTradeCar);
                return Event::kOk;
            }
            // CASH
            const game::UsedListing* l = current_listing();
            if (!l) return Event::kBlocked;
            is_trade = false;
            commit_done = false;
            pending_listing = *l;
            final_price_k = game::used_price(*l, data);
            base_price_k = final_price_k;
            const int32_t money = (save && save->usable()) ? save->cp_k() : 0;
            const int owned = (save && save->usable()) ? save->owned_cars() : 0;
            if (money < final_price_k) {
                close_panel(L, UsedDealerState::kNoMoney);
            } else if (owned >= game::kDealerGarageCap) {
                close_panel(L, UsedDealerState::kGarageFull);
            } else if (owned == 0) {
                ask_cursor = 0;
                close_panel(L, UsedDealerState::kNumberPlate);
            } else {
                ask_cursor = 0;
                close_panel(L, UsedDealerState::kChangeCar);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case UsedDealerState::kNoMoney:
    case UsedDealerState::kGarageFull:
        if (!ok && !cancel) return Event::kNone;
        close_panel(L, UsedDealerState::kPayment);
        return ok ? Event::kOk : Event::kCancel;

    case UsedDealerState::kNoMoneyTrade:
        if (!ok && !cancel) return Event::kNone;
        close_panel(L, UsedDealerState::kTradeChoice);
        return ok ? Event::kOk : Event::kCancel;

    case UsedDealerState::kTradeCar: {
        const int owned = (save && save->usable()) ? save->owned_cars() : 0;
        if (pressed(pad::kR1)) return owned > 0 ? Event::kCarList : Event::kBlocked;
        if (lr != 0) {
            if (owned <= 1) return Event::kBlocked;
            list_after_pages = false;
            trade_car_cursor = (trade_car_cursor + lr + owned) % owned;
            name_from = L;
            car_ready = false;
            blink_from = L;
            return Event::kLoadOwnedCar;
        }
        if (ok && owned > 0) {
            const uint8_t* rec = game::owned_car_record(*save, trade_car_cursor);
            base_price_k = current_listing_price(data);
            list_after_pages = false;
            trade_val_all_k = game::trade_value(rec, true, data, 6);
            trade_val_car_k = game::trade_value(rec, false, data, 6);
            trade_choice_cursor = 0;
            dots_out = L;
            return Event::kOk;
        }
        if (cancel) {
            pay_cursor = 1;
            name_from = L;
            open_panel(L, UsedDealerState::kPayment, lens);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case UsedDealerState::kTradeChoice: {
        if (ud != 0) {
            const int next = std::clamp(trade_choice_cursor + ud, 0, 2);
            if (next == trade_choice_cursor) return Event::kNone;
            trade_choice_cursor = next;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if (trade_choice_cursor == 2) return Event::kStateCar;
            trade_all = (trade_choice_cursor == 0);
            const int32_t val = trade_all ? trade_val_all_k : trade_val_car_k;
            const int32_t diff = base_price_k - val;
            final_price_k = diff;
            const int32_t money = (save && save->usable()) ? save->cp_k() : 0;
            if (money - diff < 0) {
                close_panel(L, UsedDealerState::kNoMoneyTrade);
            } else {
                trade_confirm_cursor = 0;
                close_panel(L, UsedDealerState::kTradeConfirm);
            }
            return Event::kOk;
        }
        if (cancel) {
            close_panel(L, UsedDealerState::kTradeCar);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case UsedDealerState::kTradeConfirm: {
        if (ud != 0) {
            trade_confirm_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            if (trade_confirm_cursor != 1) {
                trade_confirm_cursor = 1;
                blink_from = L;
            }
            return Event::kCancel;
        }
        if (ok) {
            if (trade_confirm_cursor == 1) {
                close_panel(L, UsedDealerState::kTradeChoice);
                return Event::kOk;
            }
            const game::UsedListing* l = current_listing();
            if (!l) return Event::kBlocked;
            is_trade = true;
            commit_done = false;
            pending_listing = *l;
            const int current = (save && save->usable()) ? save->current_index() : -1;
            ask_cursor = 0;
            name_from = L;
            if (trade_car_cursor == current) {
                close_panel(L, UsedDealerState::kNumberPlate);
            } else {
                close_panel(L, UsedDealerState::kChangeCar);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case UsedDealerState::kChangeCar: {
        if (ud != 0) {
            ask_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            if (ask_cursor != 1) {
                ask_cursor = 1;
                blink_from = L;
            }
            return Event::kCancel;
        }
        if (ok) {
            pending_make_current = (ask_cursor == 0);
            ask_cursor = 0;
            close_panel(L, UsedDealerState::kNumberPlate);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case UsedDealerState::kNumberPlate: {
        if (ud != 0) {
            ask_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            if (ask_cursor != 1) {
                ask_cursor = 1;
                blink_from = L;
            }
            return Event::kCancel;
        }
        if (ok) {
            if (save && save->usable()) {
                game::pay(*save, final_price_k);
                game::remove_listing(*save, pending_listing.slot);
                bought_first_car = game::no_car_yet(*save);
            }
            if (ask_cursor == 0) {
                plate_pending = true;
                return Event::kOpenPlate;
            }
            if (save && save->usable() && game::no_car_yet(*save)) {
                game::remove_dealer_event(*save, 9);
                bought_first_car = true;
            }
            if (bought_first_car) {
                leave_home_first = true;
                fade_out_at = L;
                unshown_k = final_price_k;
                return Event::kPurchaseCommit;
            }
            leave_shop = true;
            fade_out_at = L;
            unshown_k = final_price_k;
            return Event::kPurchaseCommit;
        }
        return Event::kNone;
    }

    case UsedDealerState::kSellList: {
        const int owned = (save && save->usable()) ? save->owned_cars() : 0;
        if (pressed(pad::kR1)) return owned > 0 ? Event::kCarList : Event::kBlocked;
        if (lr != 0) {
            if (owned <= 1) return Event::kBlocked;
            sell_car_cursor = (sell_car_cursor + lr + owned) % owned;
            name_from = L;
            car_ready = false;
            blink_from = L;
            return Event::kLoadOwnedCar;
        }
        if (ok && owned > 0) {
            const int current = save->current_index();
            if (sell_car_cursor == current) {
                open_panel(L, UsedDealerState::kCannotSellCurrent, lens);
            } else {
                const uint8_t* rec = game::owned_car_record(*save, sell_car_cursor);
                list_after_pages = false;
                sell_val_all_k = game::trade_value(rec, true, data, 6);
                sell_val_car_k = game::trade_value(rec, false, data, 6);
                sell_choice_cursor = 0;
                dots_out = L;
            }
            return Event::kOk;
        }
        if (cancel) {
            top_cursor = 1;
            start_fade(L, dealer_to_makers_delay(), Pending::kTop);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case UsedDealerState::kCannotSellCurrent:
        if (!ok && !cancel) return Event::kNone;
        close_panel(L, UsedDealerState::kSellList);
        return ok ? Event::kOk : Event::kCancel;

    case UsedDealerState::kSellChoice: {
        if (ud != 0) {
            const int next = std::clamp(sell_choice_cursor + ud, 0, 2);
            if (next == sell_choice_cursor) return Event::kNone;
            sell_choice_cursor = next;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if (sell_choice_cursor == 2) return Event::kStateCar;
            sell_all = (sell_choice_cursor == 0);
            ask_cursor = 0;
            close_panel(L, UsedDealerState::kSellConfirm);
            return Event::kOk;
        }
        if (cancel) {
            close_panel(L, UsedDealerState::kSellList);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case UsedDealerState::kSellConfirm: {
        if (ud != 0) {
            ask_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            if (ask_cursor != 1) {
                ask_cursor = 1;
                blink_from = L;
            }
            return Event::kCancel;
        }
        if (ok) {
            if (ask_cursor == 1) {
                close_panel(L, UsedDealerState::kSellChoice);
                return Event::kOk;
            }
            final_price_k = sell_all ? sell_val_all_k : sell_val_car_k;
            close_panel(L, UsedDealerState::kSoldNotice);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case UsedDealerState::kSoldNotice: {
        if (!ok && !cancel) return Event::kNone;
        top_cursor = 1;
        start_fade(L, dealer_to_makers_delay(), Pending::kCommitSaleToTop);
        return Event::kSaleCommit;
    }
    }
    return Event::kNone;
}

}  // namespace dayshop
