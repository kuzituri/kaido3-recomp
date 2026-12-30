#include "scenes/tuning_dealer_state.h"

#include "game/new_game.h"
#include "input/pad_state.h"

namespace dayshop {
namespace {

int64_t panel_in_len(TuningDealerState s, const SeqLens& lens) {
    switch (s) {
    case TuningDealerState::kCarMenu: return lens.tuning_menu_in;
    case TuningDealerState::kPayment: return lens.pay_in;
    case TuningDealerState::kTradeChoice: return lens.trade_in;
    case TuningDealerState::kTradeConfirm: return lens.conf_in;
    case TuningDealerState::kNoMoney:
    case TuningDealerState::kGarageFull:
    case TuningDealerState::kNoMoneyTrade: return lens.notice_in;
    case TuningDealerState::kChangeCar:
    case TuningDealerState::kNumberPlate: return lens.ask_in;
    default: return 0;
    }
}

int64_t panel_out_len(TuningDealerState s, const SeqLens& lens) {
    switch (s) {
    case TuningDealerState::kCarMenu: return lens.tuning_menu_out;
    case TuningDealerState::kPayment: return lens.pay_out;
    case TuningDealerState::kTradeChoice: return lens.trade_out;
    case TuningDealerState::kTradeConfirm: return lens.conf_out;
    case TuningDealerState::kNoMoney:
    case TuningDealerState::kGarageFull:
    case TuningDealerState::kNoMoneyTrade: return lens.notice_out;
    case TuningDealerState::kChangeCar:
    case TuningDealerState::kNumberPlate: return lens.ask_out;
    default: return 0;
    }
}

bool is_panel_state(TuningDealerState s) {
    switch (s) {
    case TuningDealerState::kCarMenu:
    case TuningDealerState::kPayment:
    case TuningDealerState::kNoMoney:
    case TuningDealerState::kGarageFull:
    case TuningDealerState::kTradeChoice:
    case TuningDealerState::kTradeConfirm:
    case TuningDealerState::kNoMoneyTrade:
    case TuningDealerState::kChangeCar:
    case TuningDealerState::kNumberPlate:
        return true;
    default:
        return false;
    }
}

}  // namespace

void TuningDealer::open(int64_t from, const saveio::SaveData* save, const SeqLens& lens) {
    *this = TuningDealer{};
    first = from;
    enter_top(from, 0, save, lens);
}

void TuningDealer::enter_top(int64_t L, int cursor, const saveio::SaveData* save, const SeqLens& lens) {
    state = TuningDealerState::kTop;
    unshown_k = 0;
    entry_from = L;
    fade_in_from = L;
    fade_out_at = -1;
    pending_at = -1;
    pending = Pending::kNone;
    panel_from = panel_out = -1;
    col_from = col_out = -1;
    dots_from = dots_out = -1;
    top_cursor = std::clamp(cursor, 0, kTuningTopItems - 1);
    has_owned = save && save->usable() && save->owned_cars() > 0;
    stock = (save && save->usable()) ? game::tuning_stock(*save) : std::vector<game::UsedListing>{};
    blink_from = L + lens.tuning_top_in;
}

void TuningDealer::enter_car(int64_t L, const saveio::SaveData* save, const game::DealerData& data,
                             const SeqLens& lens) {
    state = TuningDealerState::kCar;
    entry_from = L;
    fade_in_from = L;
    fade_out_at = -1;
    pending_at = -1;
    pending = Pending::kNone;
    panel_from = panel_out = -1;
    col_from = col_out = -1;
    dots_from = L;
    dots_out = -1;
    name_from = L;
    car_ready = false;
    has_owned = save && save->usable() && save->owned_cars() > 0;
    stock = (save && save->usable()) ? game::tuning_stock(*save) : std::vector<game::UsedListing>{};
    if (const game::UsedListing* item = current_stock()) {
        selected_record = item->record;
    } else {
        selected_record = {};
    }
    colour = 0;
    colour_win = 0;
    apply_colour_to_selected();
    colour_count = std::max(1, game::colour_count(current_car_model(), data.car_db));
    base_price_k = game::tuning_price(selected_record, data);
    blink_from = L + lens.dots_in;
}

void TuningDealer::start_fade(int64_t L, int64_t delay, Pending next) {
    fade_out_at = L;
    pending_at = L + delay;
    pending = next;
}

void TuningDealer::open_panel(int64_t L, TuningDealerState target, const SeqLens& lens) {
    state = target;
    panel_from = L;
    panel_out = -1;
    blink_from = L + panel_in_len(target, lens);
}

void TuningDealer::resume(int64_t from, const SeqLens& lens) {
    fade_out_at = -1;
    fade_in_from = from;
    if (!(shows_r1())) open_panel(from, state, lens);
}

void TuningDealer::close_panel(int64_t L, TuningDealerState next) {
    panel_out = L;
    panel_next = next;
}

void TuningDealer::ensure_colour_window() {
    if (colour_count <= kVisibleColours) {
        colour_win = 0;
        return;
    }
    if (colour < colour_win) colour_win = colour;
    else if (colour >= colour_win + kVisibleColours) colour_win = colour - kVisibleColours + 1;
}

void TuningDealer::apply_colour_to_selected() {
    const uint16_t ucol = static_cast<uint16_t>(colour);
    selected_record[0] = static_cast<uint8_t>(ucol & 0xFFu);
    selected_record[1] = static_cast<uint8_t>((ucol >> 8) & 0xFFu);
}

void TuningDealer::commit_add_or_trade(saveio::SaveData* save, const game::DealerData& data, bool make_current) {
    if (commit_done || !save || !save->usable()) return;
    if (is_trade) {
        game::trade_car(*save, pending_record, trade_car_cursor, make_current, trade_all, data);
    } else {
        game::add_car(*save, pending_record, make_current, data.car_db);
    }
    commit_done = true;
}

void TuningDealer::after_plate(int64_t L, saveio::SaveData* save) {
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

bool TuningDealer::shows_car() const {
    return state != TuningDealerState::kTop;
}

bool TuningDealer::shows_owned_car() const {
    return state == TuningDealerState::kTradeCar || state == TuningDealerState::kTradeChoice ||
           state == TuningDealerState::kTradeConfirm || state == TuningDealerState::kNoMoneyTrade;
}

bool TuningDealer::shows_r1() const {
    return state == TuningDealerState::kTradeCar;
}

bool TuningDealer::hides_price() const {
    return state == TuningDealerState::kChangeCar || state == TuningDealerState::kNumberPlate;
}

const game::UsedListing* TuningDealer::current_stock() const {
    if (top_cursor < 0 || top_cursor >= static_cast<int>(stock.size())) return nullptr;
    return &stock[static_cast<size_t>(top_cursor)];
}

int TuningDealer::current_car_model() const {
    return static_cast<int>(selected_record[0x08] | (selected_record[0x09] << 8));
}

int TuningDealer::current_owned_index() const {
    return trade_car_cursor;
}

int TuningDealer::current_owned_model(const saveio::SaveData& save) const {
    const uint8_t* rec = game::owned_car_record(save, current_owned_index());
    if (!rec) return 0;
    return static_cast<int>(rec[0x08] | (rec[0x09] << 8));
}

int32_t TuningDealer::current_car_price(const game::DealerData& data) const {
    return game::tuning_price(selected_record, data);
}

int64_t TuningDealer::exit_label() const {
    if (leave_shop && fade_out_at >= 0) return fade_out_at + used_to_shop_delay();
    if (leave_home_first && fade_out_at >= 0) return fade_out_at + dealer_to_home_delay();
    return -1;
}

uint32_t TuningDealer::help_msg() const {
    switch (state) {
    case TuningDealerState::kTop: return 0xDCCu + static_cast<uint32_t>(std::clamp(top_cursor, 0, kTuningTopItems - 1));
    case TuningDealerState::kCar: return 0xD99u;
    case TuningDealerState::kColours: return 0xD9Au;
    case TuningDealerState::kCarMenu: return 0xDD0u + static_cast<uint32_t>(std::clamp(car_menu_cursor, 0, kTuningMenuItems - 1));
    case TuningDealerState::kPayment: return 0xD9Eu + static_cast<uint32_t>(std::clamp(pay_cursor, 0, 2));
    case TuningDealerState::kTradeCar: return 0xDACu;
    case TuningDealerState::kTradeChoice: return 0xDA9u + static_cast<uint32_t>(std::clamp(trade_choice_cursor, 0, 2));
    default: return 0x32Eu;
    }
}

bool TuningDealer::steady(int64_t L, const SeqLens& lens) const {
    if (leave_shop || leave_home_first || plate_pending) return false;
    if (fade_out_at >= 0 || pending_at >= 0) return false;
    if (panel_out >= 0 || col_out >= 0 || dots_out >= 0) return false;
    switch (state) {
    case TuningDealerState::kTop:
        return L >= entry_from + lens.tuning_top_in;
    case TuningDealerState::kCar:
    case TuningDealerState::kTradeCar:
        return L >= dots_from + lens.dots_in;
    case TuningDealerState::kColours:
        return L >= col_from + lens.col_in;
    default:
        return panel_from >= 0 && L >= panel_from + panel_in_len(state, lens);
    }
}

void TuningDealer::update(int64_t L, saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens) {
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
        case Pending::kCar:
            enter_car(L, save, data, lens);
            break;
        default:
            break;
        }
        return;
    }

    if (dots_out >= 0 &&
        L >= dots_out + (state == TuningDealerState::kTradeCar ? lens.dots_out : kDotsToColoursDelay) + kNextPanelDelay) {
        dots_out = -1;
        if (state == TuningDealerState::kTradeCar) {
            open_panel(L, TuningDealerState::kTradeChoice, lens);
            return;
        }
        state = TuningDealerState::kColours;
        col_from = L;
        col_out = -1;
        blink_from = L + lens.col_in;
        return;
    }

    if (col_out >= 0 && L >= col_out + lens.col_out + kNextPanelDelay) {
        col_out = -1;
        if (panel_next == TuningDealerState::kCarMenu) {
            car_menu_cursor = 0;
            open_panel(L, TuningDealerState::kCarMenu, lens);
        } else {
            state = TuningDealerState::kCar;
            dots_from = L;
            dots_out = -1;
            blink_from = L + lens.dots_in;
        }
        return;
    }

    if (panel_out >= 0 && L >= panel_out + panel_out_len(state, lens) + kNextPanelDelay) {
        const TuningDealerState from_st = state;
        const TuningDealerState next = panel_next;
        panel_out = -1;
        panel_from = -1;

        // Leave hooks (dealers.md 5.1, same as 4.4 without removing stock).
        if (from_st == TuningDealerState::kPayment && next == TuningDealerState::kNumberPlate) {
            commit_add_or_trade(save, data, true);
        } else if (from_st == TuningDealerState::kTradeConfirm && next == TuningDealerState::kNumberPlate) {
            commit_add_or_trade(save, data, true);
        } else if (from_st == TuningDealerState::kChangeCar && next == TuningDealerState::kNumberPlate) {
            commit_add_or_trade(save, data, pending_make_current);
        }
        // The bought car comes back after the trade: its name fades in again.
        if (from_st == TuningDealerState::kTradeConfirm && (next == TuningDealerState::kChangeCar || next == TuningDealerState::kNumberPlate)) name_from = L;

        if (next == TuningDealerState::kColours) {
            state = TuningDealerState::kColours;
            col_from = L;
            col_out = -1;
            blink_from = L + lens.col_in;
        } else if (next == TuningDealerState::kTradeCar) {
            state = TuningDealerState::kTradeCar;
            dots_from = L;
            dots_out = -1;
            trade_car_cursor = 0;
            name_from = L;
            blink_from = L + lens.dots_in;
        } else if (is_panel_state(next)) {
            open_panel(L, next, lens);
        }
    }
}

TuningDealer::Event TuningDealer::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data,
                                       const SeqLens& lens) {
    if (!steady(L, lens)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    switch (state) {
    case TuningDealerState::kTop: {
        if (lr != 0) {
            const int next = std::clamp(top_cursor + lr, 0, kTuningTopItems - 1);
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
            if (!current_stock()) return Event::kBlocked;
            start_fade(L, dealer_to_cars_delay(), Pending::kCar);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case TuningDealerState::kCar: {
        if (lr != 0) return Event::kBlocked; // one car per drive type
        if (ok) {
            if (!car_ready || !current_stock()) return Event::kBlocked;
            dots_out = L;
            return Event::kOk;
        }
        if (cancel) {
            start_fade(L, dealer_to_makers_delay(), Pending::kTop);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case TuningDealerState::kColours: {
        if (lr != 0) {
            if (colour_count <= 1) return Event::kBlocked;
            colour = (colour + lr + colour_count) % colour_count;
            ensure_colour_window();
            apply_colour_to_selected();
            blink_from = L;
            return Event::kSwapColour;
        }
        if (ok) {
            apply_colour_to_selected();
            col_out = L;
            panel_next = TuningDealerState::kCarMenu;
            return Event::kOk;
        }
        if (cancel) {
            col_out = L;
            panel_next = TuningDealerState::kCar;
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case TuningDealerState::kCarMenu: {
        if (lr != 0) {
            const int next = std::clamp(car_menu_cursor + lr, 0, kTuningMenuItems - 1);
            if (next == car_menu_cursor) return Event::kBlocked;
            car_menu_cursor = next;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if (car_menu_cursor == 2) return Event::kStateCar;
            if (car_menu_cursor == 1) return Event::kDemo;
            pay_cursor = 0;
            close_panel(L, TuningDealerState::kPayment);
            return Event::kOk;
        }
        if (cancel) {
            close_panel(L, TuningDealerState::kColours);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case TuningDealerState::kPayment: {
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
                close_panel(L, TuningDealerState::kCarMenu);
                return Event::kOk;
            }
            if (pay_cursor == 1) {
                if (!can_trade) return Event::kBlocked;
                is_trade = true;
                close_panel(L, TuningDealerState::kTradeCar);
                return Event::kOk;
            }
            // CASH
            is_trade = false;
            commit_done = false;
            pending_record = selected_record;
            final_price_k = game::tuning_price(selected_record, data);
            base_price_k = final_price_k;
            const int32_t money = (save && save->usable()) ? save->cp_k() : 0;
            const int owned = (save && save->usable()) ? save->owned_cars() : 0;
            if (money < final_price_k) {
                close_panel(L, TuningDealerState::kNoMoney);
            } else if (owned >= game::kDealerGarageCap) {
                close_panel(L, TuningDealerState::kGarageFull);
            } else if (owned == 0) {
                ask_cursor = 0;
                close_panel(L, TuningDealerState::kNumberPlate);
            } else {
                ask_cursor = 0;
                close_panel(L, TuningDealerState::kChangeCar);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case TuningDealerState::kNoMoney:
    case TuningDealerState::kGarageFull:
        if (!ok && !cancel) return Event::kNone;
        close_panel(L, TuningDealerState::kPayment);
        return ok ? Event::kOk : Event::kCancel;

    case TuningDealerState::kNoMoneyTrade:
        if (!ok && !cancel) return Event::kNone;
        close_panel(L, TuningDealerState::kTradeChoice);
        return ok ? Event::kOk : Event::kCancel;

    case TuningDealerState::kTradeCar: {
        const int owned = (save && save->usable()) ? save->owned_cars() : 0;
        if (pressed(pad::kR1)) return owned > 0 ? Event::kCarList : Event::kBlocked;
        if (lr != 0) {
            if (owned <= 1) return Event::kBlocked;
            trade_car_cursor = (trade_car_cursor + lr + owned) % owned;
            name_from = L;
            car_ready = false;
            blink_from = L;
            return Event::kLoadOwnedCar;
        }
        if (ok && owned > 0) {
            const uint8_t* rec = game::owned_car_record(*save, trade_car_cursor);
            base_price_k = game::tuning_price(selected_record, data);
            trade_val_all_k = game::trade_value(rec, true, data, 5);
            trade_val_car_k = game::trade_value(rec, false, data, 5);
            trade_choice_cursor = 0;
            dots_out = L;
            return Event::kOk;
        }
        if (cancel) {
            pay_cursor = 1;
            name_from = L;
            open_panel(L, TuningDealerState::kPayment, lens);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case TuningDealerState::kTradeChoice: {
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
                close_panel(L, TuningDealerState::kNoMoneyTrade);
            } else {
                trade_confirm_cursor = 0;
                close_panel(L, TuningDealerState::kTradeConfirm);
            }
            return Event::kOk;
        }
        if (cancel) {
            close_panel(L, TuningDealerState::kTradeCar);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case TuningDealerState::kTradeConfirm: {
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
                close_panel(L, TuningDealerState::kTradeChoice);
                return Event::kOk;
            }
            is_trade = true;
            commit_done = false;
            pending_record = selected_record;
            const int current = (save && save->usable()) ? save->current_index() : -1;
            ask_cursor = 0;
            name_from = L;
            if (trade_car_cursor == current) {
                close_panel(L, TuningDealerState::kNumberPlate);
            } else {
                close_panel(L, TuningDealerState::kChangeCar);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case TuningDealerState::kChangeCar: {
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
            close_panel(L, TuningDealerState::kNumberPlate);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case TuningDealerState::kNumberPlate: {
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
    }
    return Event::kNone;
}

}  // namespace dayshop
