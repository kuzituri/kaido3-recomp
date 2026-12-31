#include "scenes/day_shop_state.h"

#include <cstring>

#include "formats/car_db.h"
#include "game/new_game.h"
#include "input/pad_state.h"

namespace dayshop {
namespace {

int64_t panel_in_len(DealerState s, const SeqLens& lens) {
    switch (s) {
    case DealerState::kPayment: return lens.pay_in;
    case DealerState::kTradeChoice: return lens.trade_in;
    case DealerState::kTradeConfirm: return lens.conf_in;
    case DealerState::kNoMoney:
    case DealerState::kGarageFull:
    case DealerState::kCarAdded:
    case DealerState::kCarShort:
    case DealerState::kNoMoneyTrade: return lens.notice_in;
    case DealerState::kChangeCar:
    case DealerState::kShift:
    case DealerState::kBuyCar:
    case DealerState::kNumberPlate: return lens.ask_in;
    default: return 0;
    }
}

int64_t panel_out_len(DealerState s, const SeqLens& lens) {
    switch (s) {
    case DealerState::kPayment: return lens.pay_out;
    case DealerState::kTradeChoice: return lens.trade_out;
    case DealerState::kTradeConfirm: return lens.conf_out;
    case DealerState::kNoMoney:
    case DealerState::kGarageFull:
    case DealerState::kCarAdded:
    case DealerState::kCarShort:
    case DealerState::kNoMoneyTrade: return lens.notice_out;
    case DealerState::kChangeCar:
    case DealerState::kShift:
    case DealerState::kBuyCar:
    case DealerState::kNumberPlate: return lens.ask_out;
    default: return 0;
    }
}

bool is_panel_state(DealerState s) {
    return s == DealerState::kPayment || s == DealerState::kNoMoney || s == DealerState::kGarageFull ||
           s == DealerState::kTradeChoice || s == DealerState::kTradeConfirm || s == DealerState::kNoMoneyTrade ||
           s == DealerState::kChangeCar || s == DealerState::kNumberPlate || s == DealerState::kShift || s == DealerState::kBuyCar || s == DealerState::kCarAdded || s == DealerState::kCarShort;
}

}  // namespace

uint32_t DayShop::menu_mask(const saveio::SaveData* save) const {
    if (!save || !save->usable()) return 0x03u;
    if (game::no_car_yet(*save)) return 0x03u;
    if (const uint8_t* rec = save->car_record()) {
        if (rec[0xC4] == 2 || rec[0xC4] == 3) return 0x0Fu;
    }
    return 0x1Fu;
}

int DayShop::current_maker() const {
    if (makers.empty()) return 0;
    return makers[static_cast<size_t>(std::clamp(maker_cursor, 0, static_cast<int>(makers.size()) - 1))];
}

int DayShop::current_model() const {
    if (models.empty()) return 0;
    return models[static_cast<size_t>(std::clamp(model_cursor, 0, static_cast<int>(models.size()) - 1))];
}

int32_t DayShop::car_price(const saveio::SaveData* save, const game::DealerData& data) const {
    if (!save || !save->usable() || models.empty()) return 0;
    return game::new_car_price(*save, current_model(), data.car_db);
}

int64_t DayShop::exit_label() const {
    if (record) return record_left != Left::kNo ? fade_out_at + dealer_to_makers_delay() + load_waits::frames(versus ? -1 : record_left == Left::kChosen ? 31 : 24) : -1;
    if (leave_home_cancel && fade_out_at >= 0) return fade_out_at + shop_to_home_delay();
    if (leave_home_first && fade_out_at >= 0) return fade_out_at + dealer_to_home_delay();
    return -1;
}

uint32_t DayShop::help_msg() const {
    if (mode == Mode::kMenu) {
        return 0xBE3u + static_cast<uint32_t>(std::clamp(menu_cursor, 0, kMenuItems - 1));
    }
    if (exchange) return state == DealerState::kMakers ? 0xA61u : state == DealerState::kCars ? 0xA62u : 0x32Eu;
    if (record) {
        switch (state) {
        case DealerState::kMakers: return 0x3BEu;
        case DealerState::kCars:
        case DealerState::kTradeCar: return 0x3BFu;
        case DealerState::kColours: return versus ? 0x2836u : 0x3CDu;
        default: if (versus) return 0x34Eu + static_cast<uint32_t>(ask_cursor);
            return record_category == 1 ? 0x3BFu : 0x32Eu;
        }
    }
    switch (state) {
    case DealerState::kMakers: return 0xDB0u;
    case DealerState::kCars: return 0xD99u;
    case DealerState::kColours: return 0xD9Au;
    case DealerState::kPayment: return 0xD9Eu + static_cast<uint32_t>(std::clamp(pay_cursor, 0, 2));
    case DealerState::kTradeCar: return 0xDACu;
    case DealerState::kTradeChoice: return 0xDA9u + static_cast<uint32_t>(std::clamp(trade_choice_cursor, 0, 2));
    default: return 0x32Eu; // empty behind popups / dialogs
    }
}

void DayShop::open(int64_t from, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens) {
    (void)data;
    *this = DayShop{};
    first = from;
    enter_menu(from, true, 0, save, lens);
}

void DayShop::open_record(int64_t from, int category, bool assist, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens) {
    *this = DayShop{};
    first = from;
    record = true;
    record_category = category;
    record_assist = assist;
    if (category == 0) {
        enter_makers(from, true, save, data, lens);
    } else {
        enter_cars(from, save, data, lens);
        state = DealerState::kTradeCar;
    }
}

void DayShop::open_exchange(int64_t from, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens) {
    *this = DayShop{};
    first = from;
    record = exchange = true;
    enter_makers(from, true, save, data, lens);
}

int DayShop::rp_price(const game::DealerData& data) const {
    const size_t m = static_cast<size_t>(current_model());
    return m < data.rp_price.size() ? data.rp_price[m] : 0;
}

void DayShop::take_car(saveio::SaveData* save) {
    if (bought >= 0 && save) game::exchange_car(*save, bought, bought_rp);
    bought = -1;
}

void DayShop::enter_menu(int64_t L, bool coming_from_home, int cursor, const saveio::SaveData* save, const SeqLens& lens) {
    mode = Mode::kMenu;
    unshown_k = 0;
    entry_from = L;
    fade_in_from = L;
    fade_out_at = -1;
    pending_mode_at = -1;
    from_home = coming_from_home;
    menu_cursor = std::clamp(cursor, 0, kMenuItems - 1);
    mask = menu_mask(save);
    has_owned = save && save->usable() && save->owned_cars() > 0;
    blink_from = L + lens.menu_ui_in;
}

void DayShop::refresh_maker_models(const saveio::SaveData* save, const game::DealerData& data) {
    models.clear();
    if (save && save->usable() && !makers.empty()) {
        models = exchange ? game::cars_to_exchange(*save, data.rp_price, current_maker(), data.car_db) : game::cars_on_sale(*save, current_maker(), data.car_db, record ? game::kPoolRecord : game::kPoolMain);
    }
    model_cursor = 0;
}

void DayShop::refresh_colours(const game::DealerData& data) {
    colour_count = models.empty() ? 1 : std::max(1, game::colour_count(current_model(), data.car_db));
    colour = 0;
    colour_win = 0;
}

void DayShop::ensure_maker_window() {
    const int n = static_cast<int>(makers.size());
    if (n <= kVisibleMakers) {
        maker_win = 0;
        return;
    }
    int rel = (maker_cursor - maker_win + n) % n;
    if (rel >= kVisibleMakers) {
        if (rel == kVisibleMakers) maker_win = (maker_win + 1) % n;
        else maker_win = maker_cursor;
    }
}

void DayShop::ensure_colour_window() {
    if (colour_count <= kVisibleColours) {
        colour_win = 0;
        return;
    }
    if (colour < colour_win) colour_win = colour;
    else if (colour >= colour_win + kVisibleColours) colour_win = colour - kVisibleColours + 1;
}

void DayShop::enter_makers(int64_t L, bool full_bg, const saveio::SaveData* save, const game::DealerData& data,
                           const SeqLens& lens) {
    mode = Mode::kNewCar;
    state = DealerState::kMakers;
    entry_from = L;
    fade_in_from = L;
    fade_out_at = -1;
    pending_mode_at = -1;
    replay_mk_bg = full_bg || exchange;   // RECORD POINT EXCHANGE plays it every time
    logo_change_from = -1;
    panel_from = panel_out = -1;
    col_from = col_out = -1;
    dots_from = dots_out = -1;
    if (save && save->usable()) {
        makers = exchange ? game::makers_to_exchange(*save, data) : game::makers_on_sale(*save, data.car_db, record ? game::kPoolRecord : game::kPoolMain);
    } else {
        makers.clear();
    }
    if (full_bg) {
        maker_cursor = 0;
        maker_prev = 0;
        maker_win = 0;
    } else {
        maker_cursor = std::clamp(maker_cursor, 0, std::max(0, static_cast<int>(makers.size()) - 1));
        ensure_maker_window();
    }
    blink_from = L + std::max(lens.mk_row_in, lens.mk_logo_in);
}

void DayShop::enter_cars(int64_t L, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens) {
    (void)lens;
    mode = Mode::kNewCar;
    state = DealerState::kCars;
    entry_from = L;
    fade_in_from = L;
    fade_out_at = -1;
    pending_mode_at = -1;
    dots_from = L;
    dots_out = -1;
    col_from = col_out = -1;
    panel_from = panel_out = -1;
    logo_name_from = L;
    car_ready = false;
    has_owned = save && save->usable() && save->owned_cars() > 0;
    refresh_maker_models(save, data);
    refresh_colours(data);
    base_price_k = car_price(save, data);
    blink_from = L + lens.dots_in;
}

void DayShop::start_fade(int64_t L, int64_t delay, Mode next_mode, DealerState next_state) {
    fade_out_at = L;
    pending_mode_at = L + delay;
    pending_mode = next_mode;
    pending_state = next_state;
}

void DayShop::open_panel(int64_t L, DealerState target, const SeqLens& lens) {
    state = target;
    panel_from = L;
    panel_out = -1;
    if (target == DealerState::kBuyCar) ask_cursor = 0;
    if (target == DealerState::kShift) ask_cursor = record_assist || !manual_ok ? 0 : 1;
    blink_from = L + panel_in_len(target, lens);
}

void DayShop::resume(int64_t from, const SeqLens& lens) {
    fade_out_at = -1;
    fade_in_from = from;
    if (!(state == DealerState::kTradeCar)) open_panel(from, state, lens);
}

void DayShop::close_panel(int64_t L, DealerState next) {
    panel_out = L;
    panel_next = next;
}

void DayShop::commit_car_add_or_trade(saveio::SaveData* save, const game::DealerData& data, bool make_current) {
    if (commit_done || !save || !save->usable()) return;
    const auto rec = game::new_car_record(pending_model, pending_colour, data.car_db);
    if (is_trade) {
        game::trade_car(*save, rec, trade_car_cursor, make_current, trade_all, data);
    } else {
        game::add_car(*save, rec, make_current, data.car_db);
    }
    commit_done = true;
}

void DayShop::after_plate(int64_t L, saveio::SaveData* save) {
    plate_pending = false;
    if (save && save->usable() && game::no_car_yet(*save)) {
        game::remove_dealer_event(*save, 9);
        bought_first_car = true;
    }
    if (bought_first_car) {
        leave_home_first = true;
        fade_out_at = L;
        pending_mode_at = -1;
    } else {
        // Return to SHOP menu with cursor on item 0.
        SeqLens def;
        enter_menu(L, false, 0, save, def);
    }
}

void DayShop::return_from_used_dealer(int64_t L, const saveio::SaveData* save, const SeqLens& lens, int cursor) {
    enter_used_pending = false;
    enter_used_ready = false;
    enter_tuning_pending = false;
    enter_tuning_ready = false;
    enter_parts_shop_pending = false;
    enter_parts_shop_ready = false;
    enter_dress_up_pending = false;
    enter_dress_up_ready = false;
    enter_menu(L, false, cursor, save, lens);
}

bool DayShop::consume_enter_used() {
    if (!enter_used_ready) return false;
    enter_used_ready = false;
    return true;
}

bool DayShop::consume_enter_tuning() {
    if (!enter_tuning_ready) return false;
    enter_tuning_ready = false;
    return true;
}

bool DayShop::consume_enter_parts_shop() {
    if (!enter_parts_shop_ready) return false;
    enter_parts_shop_ready = false;
    return true;
}

bool DayShop::consume_enter_dress_up() {
    if (!enter_dress_up_ready) return false;
    enter_dress_up_ready = false;
    return true;
}

bool DayShop::steady(int64_t L, const SeqLens& lens) const {
    if (leave_home_cancel || leave_home_first || plate_pending || record_left != Left::kNo) return false;
    if (fade_out_at >= 0 || pending_mode_at >= 0) return false;
    if (panel_out >= 0 || col_out >= 0 || dots_out >= 0) return false;
    if (mode == Mode::kMenu) return menu_ready(L, lens);

    switch (state) {
    case DealerState::kMakers:
        return L >= entry_from + std::max(lens.mk_row_in, lens.mk_logo_in) &&
               (logo_change_from < 0 || L >= logo_change_from + lens.mk_logo_change);
    case DealerState::kCars:
        return L >= dots_from + lens.dots_in;
    case DealerState::kColours:
        return L >= col_from + lens.col_in;
    case DealerState::kTradeCar:
        return L >= dots_from + lens.dots_in;
    default:
        return panel_from >= 0 && L >= panel_from + panel_in_len(state, lens);
    }
}

void DayShop::update(int64_t L, saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens) {
    if (leave_home_cancel || leave_home_first || plate_pending || record_left != Left::kNo) return;
    if (record) {
        int model = current_model();
        if (record_category == 1 && save && save->usable())
            if (const uint8_t* rec = game::owned_car_record(*save, trade_car_cursor)) model = rec[8] | rec[9] << 8;
        float automatic = 0.0f;
        const size_t at = static_cast<size_t>(model) * cardb::kCarDbRecBytes + 0x1A0;
        if (at + 4 <= data.car_db.size()) std::memcpy(&automatic, data.car_db.data() + at, 4);
        manual_ok = automatic <= 0.0f;
    }

    if (pending_mode_at >= 0 && L >= pending_mode_at) {
        take_car(save);
        if (enter_used_pending) {
            enter_used_pending = false;
            enter_used_ready = true;
            pending_mode_at = -1;
            fade_out_at = -1;
            return;
        }
        if (enter_tuning_pending) {
            enter_tuning_pending = false;
            enter_tuning_ready = true;
            pending_mode_at = -1;
            fade_out_at = -1;
            return;
        }
        if (enter_parts_shop_pending) {
            enter_parts_shop_pending = false;
            enter_parts_shop_ready = true;
            pending_mode_at = -1;
            fade_out_at = -1;
            return;
        }
        if (enter_dress_up_pending) {
            enter_dress_up_pending = false;
            enter_dress_up_ready = true;
            pending_mode_at = -1;
            fade_out_at = -1;
            return;
        }
        const Mode nm = pending_mode;
        const DealerState ns = pending_state;
        pending_mode_at = -1;
        fade_out_at = -1;
        if (nm == Mode::kMenu) {
            enter_menu(L, false, 0, save, lens);
        } else if (ns == DealerState::kMakers) {
            enter_makers(L, mode == Mode::kMenu || state == DealerState::kCarAdded, save, data, lens);
        } else if (ns == DealerState::kCars) {
            enter_cars(L, save, data, lens);
        }
        return;
    }

    if (dots_out >= 0 &&
        L >= dots_out + (state == DealerState::kTradeCar || exchange ? lens.dots_out : kDotsToColoursDelay) + kNextPanelDelay) {
        dots_out = -1;
        if (exchange) {
            open_panel(L, DealerState::kBuyCar, lens);
            return;
        }
        if (state == DealerState::kTradeCar) {
            open_panel(L, record ? DealerState::kShift : DealerState::kTradeChoice, lens);
            return;
        }
        state = DealerState::kColours;
        col_from = L;
        col_out = -1;
        blink_from = L + lens.col_in;
        return;
    }

    if (col_out >= 0 && L >= col_out + lens.col_out + kNextPanelDelay) {
        col_out = -1;
        if (panel_next == DealerState::kPayment) {
            pay_cursor = 0;
            open_panel(L, record ? DealerState::kShift : DealerState::kPayment, lens);
        } else {
            state = DealerState::kCars;
            dots_from = L;
            dots_out = -1;
            blink_from = L + lens.dots_in;
        }
        return;
    }

    if (panel_out >= 0 && L >= panel_out + panel_out_len(state, lens) + kNextPanelDelay) {
        const DealerState from_st = state;
        const DealerState next = panel_next;
        panel_out = -1;
        panel_from = -1;

        // Leave hooks (dealers.md 3.5).
        if (from_st == DealerState::kPayment && next == DealerState::kNumberPlate) {
            // Cash, no car owned yet: add car as current now.
            commit_car_add_or_trade(save, data, true);
        } else if (from_st == DealerState::kTradeConfirm && next == DealerState::kNumberPlate) {
            // Trading the current car: trade now with current = yes.
            commit_car_add_or_trade(save, data, true);
        } else if (from_st == DealerState::kChangeCar && next == DealerState::kNumberPlate) {
            // Answer on "change to this car?"
            commit_car_add_or_trade(save, data, pending_make_current);
        }
        // The bought car comes back after the trade: its name fades in again.
        if (from_st == DealerState::kTradeConfirm && (next == DealerState::kChangeCar || next == DealerState::kNumberPlate)) logo_name_from = L;

        if (next == DealerState::kColours) {
            state = DealerState::kColours;
            col_from = L;
            col_out = -1;
            blink_from = L + lens.col_in;
        } else if (next == DealerState::kCars) {
            state = DealerState::kCars;
            dots_from = L;
            dots_out = -1;
            blink_from = L + lens.dots_in;
        } else if (next == DealerState::kTradeCar) {
            state = DealerState::kTradeCar;
            dots_from = L;
            dots_out = -1;
            if (!record) trade_car_cursor = 0;
            blink_from = L + lens.dots_in;
        } else if (is_panel_state(next)) {
            open_panel(L, next, lens);
        }
    }
}

DayShop::Event DayShop::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data,
                             const SeqLens& lens) {
    if (!steady(L, lens)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    // ------------------------------------------------------------------ SHOP menu (0x27)
    if (mode == Mode::kMenu) {
        if (lr != 0) {
            const int next = std::clamp(menu_cursor + lr, 0, kMenuItems - 1);
            if (next == menu_cursor) return Event::kBlocked;
            menu_cursor = next;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if (((mask >> menu_cursor) & 1u) == 0) return Event::kBlocked;
            if (menu_cursor == 1) {
                enter_used_pending = true;
                start_fade(L, shop_to_used_delay(), Mode::kMenu, DealerState::kMakers);
                return Event::kOk;
            }
            if (menu_cursor == 2) {
                enter_tuning_pending = true;
                start_fade(L, shop_to_used_delay(), Mode::kMenu, DealerState::kMakers);
                return Event::kOk;
            }
            if (menu_cursor == 3) {
                enter_parts_shop_pending = true;
                start_fade(L, shop_to_used_delay(), Mode::kMenu, DealerState::kMakers);
                return Event::kOk;
            }
            if (menu_cursor == 4) {
                enter_dress_up_pending = true;
                start_fade(L, shop_to_used_delay(), Mode::kMenu, DealerState::kMakers);
                return Event::kOk;
            }
            if (menu_cursor != 0) return Event::kBlocked;
            const auto mk = (save && save->usable()) ? game::makers_on_sale(*save, data.car_db) : std::vector<int>{};
            if (mk.empty()) return Event::kBlocked;
            start_fade(L, shop_to_dealer_delay(), Mode::kNewCar, DealerState::kMakers);
            return Event::kOk;
        }
        if (cancel) {
            leave_home_cancel = true;
            fade_out_at = L;
            return Event::kExitHomeMenu;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ NEW CAR DEALER (0x14)
    switch (state) {
    case DealerState::kMakers: {
        if (lr != 0) {
            const int n = static_cast<int>(makers.size());
            if (n <= 1) return Event::kBlocked;
            int next = maker_cursor + lr;
            if (n > kVisibleMakers) {
                next = (next + n) % n;
            } else {
                next = std::clamp(next, 0, n - 1);
                if (next == maker_cursor) return Event::kBlocked;
            }
            maker_prev = maker_cursor;
            maker_cursor = next;
            ensure_maker_window();
            logo_change_from = L;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if (makers.empty()) return Event::kBlocked;
            start_fade(L, dealer_to_cars_delay() - (versus ? load_waits::frames(2) : 0), Mode::kNewCar, DealerState::kCars);
            return Event::kOk;
        }
        if (cancel && record) {
            record_left = Left::kCancel;
            fade_out_at = L;
            return Event::kCancel;
        }
        if (cancel) {
            start_fade(L, dealer_to_makers_delay(), Mode::kMenu, DealerState::kMakers);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case DealerState::kCars: {
        if (lr != 0) {
            const int n = static_cast<int>(models.size());
            if (n <= 1) return Event::kBlocked;
            model_cursor = (model_cursor + lr + n) % n;
            refresh_colours(data);
            base_price_k = car_price(save, data);
            logo_name_from = L;
            car_ready = false;
            blink_from = L;
            return Event::kLoadNewCar;
        }
        if (ok) {
            if (!car_ready || models.empty()) return Event::kBlocked;
            if (current_maker() == 17 && !exchange) {
                // Maker 17 skips colour selection.
                pay_cursor = 0;
                open_panel(L, record ? DealerState::kShift : DealerState::kPayment, lens);
            } else {
                dots_out = L;
            }
            return Event::kOk;
        }
        if (cancel) {
            start_fade(L, dealer_to_makers_delay() + (exchange ? load_waits::frames(9) : 0), Mode::kNewCar, DealerState::kMakers);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case DealerState::kColours: {
        if (lr != 0) {
            if (colour_count <= 1) return Event::kBlocked;
            colour = (colour + lr + colour_count) % colour_count;
            ensure_colour_window();
            blink_from = L;
            return Event::kSwapColour;
        }
        if (ok) {
            col_out = L;
            panel_next = DealerState::kPayment;
            return Event::kOk;
        }
        if (cancel) {
            col_out = L;
            panel_next = DealerState::kCars;
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case DealerState::kPayment: {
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
                close_panel(L, current_maker() == 17 ? DealerState::kCars : DealerState::kColours);
                return Event::kOk;
            }
            if (pay_cursor == 1) {
                if (!can_trade) return Event::kBlocked;
                is_trade = true;
                close_panel(L, DealerState::kTradeCar);
                return Event::kOk;
            }
            // CASH
            is_trade = false;
            commit_done = false;
            pending_model = current_model();
            pending_colour = colour;
            final_price_k = car_price(save, data);
            base_price_k = final_price_k;
            const int32_t money = (save && save->usable()) ? save->cp_k() : 0;
            const int owned = (save && save->usable()) ? save->owned_cars() : 0;
            if (money < final_price_k) {
                close_panel(L, DealerState::kNoMoney);
            } else if (owned >= game::kDealerGarageCap) {
                close_panel(L, DealerState::kGarageFull);
            } else if (owned == 0) {
                ask_cursor = 0;
                close_panel(L, DealerState::kNumberPlate);
            } else {
                ask_cursor = 0;
                close_panel(L, DealerState::kChangeCar);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case DealerState::kNoMoney:
    case DealerState::kGarageFull:
        if (!ok && !cancel) return Event::kNone;
        close_panel(L, DealerState::kPayment);
        return ok ? Event::kOk : Event::kCancel;

    case DealerState::kNoMoneyTrade:
        if (!ok && !cancel) return Event::kNone;
        close_panel(L, DealerState::kTradeChoice);
        return ok ? Event::kOk : Event::kCancel;

    case DealerState::kTradeCar: {
        const int owned = (save && save->usable()) ? save->owned_cars() : 0;
        if (pressed(pad::kR1)) return owned > 0 ? Event::kCarList : Event::kBlocked;
        if (lr != 0) {
            if (owned <= 1) return Event::kBlocked;
            trade_car_cursor = (trade_car_cursor + lr + owned) % owned;
            blink_from = L;
            return Event::kLoadOwnedCar;
        }
        if (ok && owned > 0) {
            if (record && !car_ready) return Event::kBlocked;
            const uint8_t* rec = game::owned_car_record(*save, trade_car_cursor);
            base_price_k = car_price(save, data);
            trade_val_all_k = game::trade_value(rec, true, data);
            trade_val_car_k = game::trade_value(rec, false, data);
            trade_choice_cursor = 0;
            dots_out = L;
            return Event::kOk;
        }
        if (cancel && record) {
            record_left = Left::kCancel;
            fade_out_at = L;
            return Event::kCancel;
        }
        if (cancel) {
            pay_cursor = 1;
            open_panel(L, DealerState::kPayment, lens);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case DealerState::kTradeChoice: {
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
                close_panel(L, DealerState::kNoMoneyTrade);
            } else {
                trade_confirm_cursor = 0;
                close_panel(L, DealerState::kTradeConfirm);
            }
            return Event::kOk;
        }
        if (cancel) {
            close_panel(L, DealerState::kTradeCar);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    case DealerState::kTradeConfirm: {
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
                close_panel(L, DealerState::kTradeChoice);
                return Event::kOk;
            }
            is_trade = true;
            commit_done = false;
            pending_model = current_model();
            pending_colour = colour;
            const int current = (save && save->usable()) ? save->current_index() : -1;
            ask_cursor = 0;
            if (trade_car_cursor == current) {
                close_panel(L, DealerState::kNumberPlate);
            } else {
                close_panel(L, DealerState::kChangeCar);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case DealerState::kBuyCar: {
        if (ud != 0) {
            ask_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {   // only moves to NO
            ask_cursor = 1;
            blink_from = L;
            return Event::kCancel;
        }
        if (ok) {
            const bool enough = save && save->usable() && save->s16(0xEC68) >= rp_price(data);
            close_panel(L, ask_cursor != 0 ? DealerState::kCars : enough ? DealerState::kCarAdded : DealerState::kCarShort);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case DealerState::kCarShort:
        if (!ok && !cancel) return Event::kNone;
        close_panel(L, DealerState::kCars);
        return ok ? Event::kOk : Event::kCancel;

    case DealerState::kCarAdded:   // the notice stays while the picture goes black
        if (!ok && !cancel) return Event::kNone;
        bought = current_model();
        bought_rp = rp_price(data);
        if (models.size() > 1) {
            start_fade(L, dealer_to_cars_delay(), Mode::kNewCar, DealerState::kCars);
        } else if (makers.size() > 1) {
            start_fade(L, dealer_to_makers_delay() + load_waits::frames(9), Mode::kNewCar, DealerState::kMakers);
        } else {
            record_left = Left::kCancel;
            fade_out_at = L;
        }
        return ok ? Event::kOk : Event::kCancel;

    case DealerState::kShift: {
        if (ud != 0) {
            if (!manual_ok) return Event::kBlocked;
            ask_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            close_panel(L, record_category == 1 ? DealerState::kTradeCar : current_maker() == 17 ? DealerState::kCars : DealerState::kColours);
            return Event::kCancel;
        }
        if (ok) {
            record_left = Left::kChosen;
            fade_out_at = L;
            return Event::kOk;
        }
        return Event::kNone;
    }

    case DealerState::kChangeCar: {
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
            close_panel(L, DealerState::kNumberPlate);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case DealerState::kNumberPlate: {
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
            // NO: remove type-9 event if queued, then fade out.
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
            start_fade(L, dealer_to_makers_delay(), Mode::kMenu, DealerState::kMakers);
            unshown_k = final_price_k;
            return Event::kPurchaseCommit;
        }
        return Event::kNone;
    }
    }
    return Event::kNone;
}

}  // namespace dayshop
