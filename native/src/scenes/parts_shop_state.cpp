#include "scenes/parts_shop_state.h"

#include <cstring>

#include "game/part_change.h"
#include "input/pad_state.h"
#include "scenes/load_waits.h"

namespace partsshop {
namespace {

bool is_buy_notice_to_store(State s) {
    return s == State::kBoughtNotice || s == State::kBoughtNoticeSide || s == State::kEquipAsk ||
           s == State::kEquipTurboAsk || s == State::kMufflerBought || s == State::kMufflerEquipAsk;
}

bool is_buy_notice_equip(State s) {
    return s == State::kEquipped || s == State::kMufflerEquipped;
}

}  // namespace

bool PartsShop::is_popup_state(State s) {
    switch (s) {
    case State::kSellSpecialNotice:
    case State::kSellNoneFitted:
    case State::kSellStoreEmpty:
    case State::kSellConfirm:
    case State::kSellConfirmTurbo:
    case State::kSellConfirmSettings:
    case State::kSellConfirmRom:
    case State::kSellStoreConfirm:
    case State::kSellDone:
    case State::kBuySpecialNotice:
    case State::kBoltOnAsk:
    case State::kBoltOnDone:
    case State::kRemoveTurboAsk:
    case State::kRemoveTurboDone:
    case State::kTurboMoneyShort:
    case State::kMoneyShort:
    case State::kCannotFit:
    case State::kNeedsTurboKit:
    case State::kSameLevel:
    case State::kLowerLevel:
    case State::kBuyAsk:
    case State::kBoughtNotice:
    case State::kBoughtNoticeSide:
    case State::kEquipAsk:
    case State::kEquipTurboAsk:
    case State::kBothAsk:
    case State::kEquipped:
    case State::kMufflerMoneyShort:
    case State::kMufflerCannotFit:
    case State::kMufflerSameLevel:
    case State::kMufflerLowerLevel:
    case State::kMufflerBuyAsk:
    case State::kMufflerBought:
    case State::kMufflerEquipAsk:
    case State::kMufflerEquipped:
        return true;
    default:
        return false;
    }
}

bool PartsShop::is_yes_no_state(State s) {
    switch (s) {
    case State::kSellConfirm:
    case State::kSellConfirmTurbo:
    case State::kSellConfirmSettings:
    case State::kSellConfirmRom:
    case State::kSellStoreConfirm:
    case State::kBoltOnAsk:
    case State::kRemoveTurboAsk:
    case State::kNeedsTurboKit:
    case State::kSameLevel:
    case State::kLowerLevel:
    case State::kBuyAsk:
    case State::kEquipAsk:
    case State::kEquipTurboAsk:
    case State::kBothAsk:
    case State::kMufflerSameLevel:
    case State::kMufflerLowerLevel:
    case State::kMufflerBuyAsk:
    case State::kMufflerEquipAsk:
        return true;
    default:
        return false;
    }
}

bool PartsShop::is_help_state(State s) {
    return s == State::kHelpEngine || s == State::kHelpTurbo;
}

bool PartsShop::is_sell_state(State s) {
    return static_cast<int>(s) >= 0x01 && static_cast<int>(s) <= 0x0E;
}

bool PartsShop::has_turbo(const game::DealerData& data) const {
    return game::has_turbo(game::shop_db_rec(data, rec.data()), rec.data());
}

bool PartsShop::bolt_on_turbo(const game::DealerData& data) const {
    return game::is_bolt_on_turbo(game::shop_db_rec(data, rec.data()), rec.data());
}

bool PartsShop::uses_3d_preview() const {
    const State active = is_popup_state(state) ? under : state;
    if (active == State::kMufflerList || active == State::kMufflerTip) return true;
    if (active == State::kFixedItem) return true;
    if (active == State::kOptionList) return true;
    if (active == State::kWheelStrip || active == State::kWheelOffset || active == State::kWheelSide) return true;
    if (active == State::kWingPoint || active == State::kWingStay || active == State::kWingPlate) return true;
    if (active == State::kItemList && g == 7) return true;
    return false;
}

int PartsShop::preview_view_num() const {
    const State active = is_popup_state(state) ? under : state;
    if (active == State::kWheelStrip || active == State::kWheelOffset || active == State::kWheelSide) {
        return 0x0F + std::clamp(wheel_view, 0, 2);
    }
    if (active == State::kFixedItem && g == 7) {
        if (row == 0) return 0x0B;
        if (row == 4) return 0x0A;
        if (row == 6) return 0;
        if (row == 9) return 0x0C;
        return 0;
    }
    if (active == State::kItemList && g == 7) {
        if (row == 1) return 6;
        if (row == 3) return 8;
        if (row == 7) return 0x0D;
        if (row == 8) return 0x0E;
        return 0;
    }
    if (active == State::kWingPoint || active == State::kWingStay || active == State::kWingPlate) {
        return 0x0D;
    }
    if (g == 3 && row == 4) return 5;   // caliper
    return 0;
}

int PartsShop::hovered_id() const {
    if (is_popup_state(state) && selected_id >= 0) return selected_id;
    if (state == State::kFixedItem && !items.empty()) return items[0];
    if ((state == State::kItemList || state == State::kMufflerList || state == State::kWheelStrip) &&
        !items.empty() && item_cursor >= 0 && item_cursor < static_cast<int>(items.size())) {
        return items[static_cast<size_t>(item_cursor)];
    }
    return selected_id;
}

int32_t PartsShop::buy_price_k(const game::DealerData& data) const {
    if (state == State::kBoltOnAsk || state == State::kBoltOnDone) {
        return game::part_price_k(data, game::kBoltOnTurboId);
    }
    if (state == State::kRemoveTurboAsk || state == State::kRemoveTurboDone) {
        return game::kTurboRemoveCostK;
    }
    const State eff = is_popup_state(state) ? under : state;
    const int id = hovered_id();
    if (id < 0) return 0;
    const int32_t base = game::part_price_k(data, id);
    if ((eff == State::kTyreSide || eff == State::kWheelSide) && side == 0) {
        return base * 2;
    }
    return base;
}

int32_t PartsShop::sell_total_k() const {
    if (state == State::kSellSide) {
        return sell_unit_k * (sell_side == 0 ? 2 : 1);
    }
    if (state == State::kSellQty || state == State::kSellStoreConfirm) {
        return sell_unit_k * sell_qty;
    }
    if (state == State::kSellConfirm || state == State::kSellConfirmTurbo ||
        state == State::kSellConfirmSettings || state == State::kSellConfirmRom) {
        const bool pair = (selected_id >= 0x236 && selected_id < 0x24E) || (selected_id >= 0x26B && selected_id < 0x30E);
        return sell_unit_k * (sell_side == 0 && pair ? 2 : 1);
    }
    return sell_unit_k;
}

int PartsShop::help_bar_set() const {
    if (state == State::kTop) return 7;
    if (is_help_state(state)) return 2;
    return 6;
}

uint32_t PartsShop::help_bar_msg(const saveio::SaveData* save, const game::DealerData& data) const {
    (void)save;
    const State s = is_popup_state(state) ? under : state;
    if (s != state && (s == State::kMufflerList || s == State::kMufflerTip || (g == 7 && (row == 7 || row == 8)))) return 0x32Eu;
    switch (s) {
    case State::kTop: return 0xD43u + static_cast<uint32_t>(std::clamp(top_cursor, 0, 1));
    case State::kSellSub: return 0xD78u + static_cast<uint32_t>(std::clamp(sell_sub_cursor, 0, 1));
    case State::kSellFittedList: return 0x32Eu;
    case State::kSellStoreList: return 0xD7Au;
    case State::kCatIcons:
    case State::kPartRows:
    case State::kHelpEngine:
    case State::kHelpTurbo: {
        const bool turbo = has_turbo(data);
        if (turbo) return g == 0 ? 0xD45u : 0xD46u + static_cast<uint32_t>(std::clamp(g, 1, 7));
        return g < 2 ? 0xD45u + static_cast<uint32_t>(std::clamp(g, 0, 1))
                     : 0xD46u + static_cast<uint32_t>(std::clamp(g, 2, 7));
    }
    case State::kMakerList: return 0xD5Cu;
    case State::kItemList:
        if (g == 7) {
            if (row == 1 || row == 2) return 0xD94u;
            if (row == 3) return 0xD95u;
            if (row == 7) return 0xE01u;
            return 0xD5Du;
        }
        return 0xD5Du;
    case State::kMufflerList: return 0xD5Du;
    case State::kOptionList: return (g == 7 && row == 8) ? 0xD96u : 0xD6Eu;
    case State::kFixedItem: return 0x32Eu;
    case State::kTyreSide: return 0x3F8u + static_cast<uint32_t>(std::clamp(side, 0, 2));
    case State::kMufflerTip: return 0xD6Du;
    case State::kWheelBrands: return 0xD87u;
    case State::kWheelStrip: return 0xD88u;
    case State::kWheelOffset: return 0xD89u;
    case State::kWheelSide: return 0xD8Au;
    case State::kWingPoint: return 0xDFCu;
    case State::kWingStay: return 0xDFDu;
    case State::kWingPlate: return 0xDFEu;
    default: return 0x32Eu;
    }
}

int64_t PartsShop::length_in(State s, const SeqLens& lens) const {
    if (is_help_state(s)) return lens.help_in[s == State::kHelpTurbo ? 1 : 0];
    switch (s) {
    case State::kTop: return lens.top_in;
    case State::kSellSub: return lens.sell_sub_in;
    case State::kSellFittedList:
    case State::kSellStoreList: return lens.sell_list_in;
    case State::kSellSide: return lens.sell_side_in;
    case State::kSellQty: return lens.sell_qty_in;
    case State::kSellConfirm:
    case State::kSellStoreConfirm: return lens.sell_ask_in;
    case State::kSellConfirmTurbo:
    case State::kSellConfirmSettings:
    case State::kSellConfirmRom: return lens.sell_ask2_in;
    case State::kSellDone: return lens.sell_done_in;
    case State::kCatIcons: return lens.icons_in;
    case State::kPartRows:
        // From the icons the page already stands: only the other icons go dim.
        if (cat_page_from < state_from) return std::min<int64_t>(lens.page_in[std::clamp(g, 0, 7)], 16);
        return lens.page_in[std::clamp(g, 0, 7)];
    case State::kMakerList: return lens.maker_in;
    case State::kItemList:
    case State::kOptionList:
    case State::kTyreSide:
    case State::kFixedItem:
    case State::kMufflerList:
    case State::kMufflerTip: return lens.list_in;
    case State::kWheelBrands: return lens.brand_in;
    case State::kWheelStrip: return lens.wheel_in;
    case State::kWheelOffset:
    case State::kWheelSide: return lens.offset_in;
    case State::kWingPoint:
    case State::kWingStay:
    case State::kWingPlate: return lens.wing_in;
    case State::kEquipTurboAsk: return lens.turbo_ask_in;
    default:
        return is_yes_no_state(s) ? lens.ask_in : lens.notice_in;
    }
}

int64_t PartsShop::length_out(State s, const SeqLens& lens) const {
    if (is_help_state(s)) return lens.help_out[s == State::kHelpTurbo ? 1 : 0];
    switch (s) {
    case State::kTop: return lens.top_out;
    case State::kCatIcons: return next == State::kPartRows ? 0 : lens.notice_out;
    case State::kSellSub: return lens.sell_sub_out;
    case State::kSellSide: return lens.sell_side_out;
    case State::kSellQty: return lens.sell_qty_out;
    case State::kSellConfirm:
    case State::kSellStoreConfirm: return lens.sell_ask_out;
    case State::kSellConfirmTurbo:
    case State::kSellConfirmSettings:
    case State::kSellConfirmRom: return lens.sell_ask2_out;
    case State::kSellDone: return lens.sell_done_out;
    case State::kMakerList: return lens.maker_out;
    case State::kItemList:
    case State::kOptionList:
    case State::kTyreSide:
    case State::kFixedItem:
    case State::kMufflerList:
    case State::kMufflerTip: return lens.list_out;
    case State::kWheelStrip: return lens.wheel_out;
    case State::kWheelOffset:
    case State::kWheelSide: return lens.offset_out;
    case State::kWingPoint:
    case State::kWingStay:
    case State::kWingPlate: return lens.wing_out;
    case State::kEquipTurboAsk: return lens.turbo_ask_out;
    default:
        return is_yes_no_state(s) ? lens.ask_out : lens.notice_out;
    }
}

bool PartsShop::list_scrolling(int64_t L, const SeqLens& lens) const {
    if (item_scroll_from < 0) return false;
    const int64_t slen = state == State::kWheelStrip ? lens.wheel_scroll : lens.list_scroll;
    return L >= item_scroll_from && L < item_scroll_from + slen;
}

bool PartsShop::dress_scrolling(int64_t L, const SeqLens& lens) const {
    return row_scroll_from >= 0 && L >= row_scroll_from && L < row_scroll_from + lens.dress_scroll;
}

bool PartsShop::help_turning(int64_t L, const SeqLens& lens) const {
    return help_turn_from >= 0 && L >= help_turn_from && L < help_turn_from + lens.help_turn;
}

bool PartsShop::steady(int64_t L, const SeqLens& lens) const {
    if (leave_at >= 0 || fade_out_at >= 0 || state_out >= 0 || help_out_from >= 0) return false;
    if (is_help_state(state)) {
        // Block input for the whole page turn: turn (20) + text animation 0x298 / 0x297 (20).
        if (help_turn_from >= 0 && L >= help_turn_from && L < help_turn_from + lens.help_turn + 20) return false;
        return L >= help_enter_from + length_in(state, lens);
    }
    if ((state == State::kSellFittedList || state == State::kSellStoreList) && sell_list.scrolled(L) >= 0) return false;
    if (list_scrolling(L, lens)) return false;
    if (dress_scrolling(L, lens)) return false;
    return L >= state_from + length_in(state, lens);
}

void PartsShop::sync_rec(const saveio::SaveData* save) {
    if (save && save->usable()) {
        if (const uint8_t* r = save->car_record()) std::memcpy(rec.data(), r, rec.size());
    }
    preview_record = rec;
}

void PartsShop::refresh_preview(const saveio::SaveData* save, const game::DealerData& data) {
    preview_record = rec;
    if (!uses_3d_preview() || !data.valid || !save || !save->usable()) return;
    const int id = hovered_id();
    if (id < 0) return;

    saveio::SaveData sv = *save;
    for (size_t i = 0; i < preview_record.size(); ++i) sv.set_car_byte(i, preview_record[i]);
    const game::Part p = data.parts.part(id);
    if (p.cat == 0) return;

    if (g == 6) {
        const int off = state == State::kWheelOffset ? std::clamp(opt_cursor[0], 0, 2) : 0;
        const int s = (state == State::kWheelSide) ? side : 0;
        const auto put = [&](bool rear) {
            preview_record[rear ? 0x2F : 0x2B] = static_cast<uint8_t>(p.level);
            preview_record[rear ? 0x30 : 0x2C] = static_cast<uint8_t>(off);
        };
        if (s == 0 || s == 1) put(false);
        if (s == 0 || s == 2) put(true);
    } else {
        data.parts.fit(preview_record.data(), p);
        if (g == 7 && row == 4) preview_record[0x36] = static_cast<uint8_t>(opt_cursor[0]);
        else if (g == 7 && row == 8) preview_record[0x3E] = static_cast<uint8_t>(opt_cursor[0]);
        else if (g == 7 && row == 7) {
            preview_record[0x3B] = static_cast<uint8_t>(opt_cursor[0]); // stay
            preview_record[0x3A] = static_cast<uint8_t>(opt_cursor[1]); // install point
            preview_record[0x3C] = static_cast<uint8_t>(opt_cursor[2]); // end plate
        } else if (g == 3 && row == 4) {
            preview_record[0x26] = static_cast<uint8_t>(opt_cursor[0]);
        }
    }
}

void PartsShop::rebuild_sell_list(const saveio::SaveData* save, const game::DealerData& data, bool from_store, bool keep_pos) {
    const int old_cur = sell_list.cursor;
    const int old_line = sell_list.line;
    sell_from_store = from_store;
    if (!data.valid || !save || !save->usable()) {
        sell_entries.clear();
    } else if (from_store) {
        sell_entries = game::shop_sell_store(data, *save);
    } else {
        sell_entries = game::shop_sell_fitted(data, rec.data());
    }
    const int n = static_cast<int>(sell_entries.size());
    sell_list.total = n;
    sell_list.lines = kSellLines;
    sell_list.scroll = -1;
    if (keep_pos && n > 0) {
        sell_list.cursor = std::clamp(old_cur, 0, n - 1);
        sell_list.line = std::clamp(old_line, 0, std::min(kSellLines, n) - 1);
    } else {
        sell_list.cursor = 0;
        sell_list.line = 0;
    }
    sell_list.open(n, kSellLines, state_from);
}

void PartsShop::open(int64_t from, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens) {
    *this = PartsShop{};
    first = state_from = from;
    top_icons_from = from;
    top_icons_out = -1;
    cat_enter_from = from;
    cat_page_from = from;
    state = prev = under = next = State::kTop;
    sync_rec(save);
    (void)data;
    blink_from = arrow_from = from + length_in(State::kTop, lens);
}

void PartsShop::fade_to(int64_t L, State to, bool is_push) {
    fade_out_at = L;
    // The dress-up pages with the 3D car start when the car is there.
    const bool dress = to == State::kFixedItem || (to == State::kItemList && g == 7);
    fade_in_at = L + kFadeOut + (dress ? load_waits::frames(18, 1) : 0);
    fade_target = to;
    fade_is_push = is_push;
}

void PartsShop::push_state(int64_t L, State to, bool fade) {
    stack.push_back(state);
    goto_state(L, to, fade);
}

void PartsShop::pop_state(int64_t L) {
    if (stack.empty()) {
        leave_at = L;
        return;
    }
    const State to = stack.back();
    stack.pop_back();
    goto_state(L, to, false);
}

void PartsShop::goto_state(int64_t L, State to, bool fade) {
    if (fade) {
        fade_to(L, to, false);
    } else {
        out_to(L, to);
    }
}

void PartsShop::out_to(int64_t L, State to) {
    prev = state;
    next = to;
    state_out = L;
    if (state == State::kTop && to == State::kSellSub) {
        top_icons_out = L;
    }
}

void PartsShop::enter_popup(int64_t L, State dlg, int preset_ask, bool keep_ask) {
    under = state;
    prev = state;
    state = dlg;
    state_from = L;
    state_out = -1;
    if (!keep_ask) ask = preset_ask;
    blink_from = L + (is_yes_no_state(dlg) ? 26 : 17);
}

void PartsShop::close_popup(int64_t L, State back_to) {
    next = back_to;
    state_out = L;
}

void PartsShop::step_list(int64_t L, int ud, int count, int vis, int& cur, int& top) {
    if (count <= 0) return;
    const int ncur = std::clamp(cur + ud, 0, count - 1);
    if (ncur == cur) return;
    const int old_top = top;
    cur = ncur;
    if (cur < top) top = cur;
    if (cur >= top + vis) top = cur - vis + 1;
    if (top != old_top) {
        item_prev_top = old_top;
        item_scroll_dir = top > old_top ? 1 : -1;
        item_scroll_from = L;
        arrow_from = L;
    }
    blink_from = L;
}

State PartsShop::next_equip_step(const game::DealerData& data) const {
    if (g == 6) return State::kWheelSide;
    if (g == 5) return State::kTyreSide;
    if (g == 7) {
        if (row == 7) return State::kWingPoint;
        if (row == 4 || row == 8) return State::kOptionList;
        return State::kEquipped;
    }
    if (g == 3 && row == 4) {
        const uint8_t* db = game::shop_db_rec(data, rec.data());
        if (db && (db[0x114] != 0 || db[0x124] != 0)) return State::kOptionList;
        return State::kEquipped;
    }
    if (g == 2 && row == 0) return State::kMufflerTip;
    return State::kEquipped;
}

void PartsShop::prepare_state(State s, const saveio::SaveData* save, const game::DealerData& data, bool keep_pos) {
    item_scroll_from = -1;
    row_scroll_from = -1;
    came_from_sell_sub = (prev == State::kSellSub);
    if (!data.valid || !save || !save->usable()) return;

    switch (s) {
    case State::kTop:
        sync_rec(save);
        if (prev == State::kSellSub) top_icons_from = state_from;
        top_icons_out = -1;
        break;
    case State::kCatIcons:
        sync_rec(save);
        if (prev == State::kBoltOnDone || prev == State::kRemoveTurboDone) {
            cat_page_from = state_from;
        } else if (prev != State::kPartRows && !is_popup_state(prev)) {
            cat_enter_from = state_from;
            cat_page_from = state_from;
            icon_move_from = -1;
        }
        break;
    case State::kPartRows: {
        sync_rec(save);
        if (prev != State::kCatIcons && prev != State::kRemoveTurboAsk && prev != State::kHelpEngine &&
            prev != State::kHelpTurbo) {
            cat_enter_from = state_from - 1000;
            cat_page_from = state_from - 1000;
            icon_move_from = -1;
        }
        const int n = game::shop_row_count(g);
        if (n > 0) row = std::clamp(row, 0, n - 1);
        if (g == 7) {
            row_top = std::clamp(row_top, 0, std::max(0, n - kDressVisible));
            if (row < row_top) row_top = row;
            if (row >= row_top + kDressVisible) row_top = row - kDressVisible + 1;
        } else {
            row_top = 0;
        }
        break;
    }
    case State::kMakerList:
        if (!keep_pos) maker = 0;
        break;
    case State::kItemList:
    case State::kMufflerList:
        items = game::shop_candidates(data, *save, rec.data(), g, row, maker);
        if (!keep_pos) { item_cursor = 0; item_top = 0; }
        item_cursor = std::clamp(item_cursor, 0, std::max(0, static_cast<int>(items.size()) - 1));
        item_top = std::clamp(item_top, 0, std::max(0, static_cast<int>(items.size()) - kListVisible));
        refresh_preview(save, data);
        break;
    case State::kFixedItem:
        items = game::shop_candidates(data, *save, rec.data(), g, row, 0);
        item_cursor = 0;
        item_top = 0;
        selected_id = items.empty() ? -1 : items[0];
        refresh_preview(save, data);
        break;
    case State::kWheelBrands:
        if (!keep_pos) brand = brand_top = 0;
        item_cursor = brand;   // the strip of the maker uses the same list fields
        item_top = item_prev_top = brand_top;
        item_scroll_from = -1;
        break;
    case State::kWheelStrip:
        items = game::shop_candidates(data, *save, rec.data(), 6, 0, brand);
        if (!keep_pos) { item_cursor = 0; item_top = 0; }
        item_cursor = std::clamp(item_cursor, 0, std::max(0, static_cast<int>(items.size()) - 1));
        item_top = std::clamp(item_top, 0, std::max(0, static_cast<int>(items.size()) - kWheelVisible));
        selected_id = items.empty() ? -1 : items[static_cast<size_t>(item_cursor)];
        refresh_preview(save, data);
        break;
    case State::kWheelOffset:
        if (!keep_pos) opt_cursor[0] = 0;
        refresh_preview(save, data);
        break;
    case State::kWheelSide:
    case State::kTyreSide:
        if (!keep_pos) side = 0;
        refresh_preview(save, data);
        break;
    case State::kOptionList:
        if (!keep_pos) { opt_cursor[0] = 0; opt_top[0] = 0; }
        refresh_preview(save, data);
        break;
    case State::kMufflerTip:
        if (!keep_pos) { opt_cursor[0] = 0; opt_top[0] = 0; }
        break;
    case State::kWingPoint:
        if (!keep_pos) { opt_cursor[1] = 0; opt_top[1] = 0; }
        refresh_preview(save, data);
        break;
    case State::kWingStay:
        if (!keep_pos) { opt_cursor[0] = 0; opt_top[0] = 0; }
        refresh_preview(save, data);
        break;
    case State::kWingPlate:
        if (!keep_pos) { opt_cursor[2] = 0; opt_top[2] = 0; }
        refresh_preview(save, data);
        break;
    case State::kSellFittedList:
        rebuild_sell_list(save, data, false, keep_pos);
        break;
    case State::kSellStoreList:
        rebuild_sell_list(save, data, true, keep_pos);
        break;
    default:
        break;
    }
}

void PartsShop::commit_pending_write(State from_st, State to_st, saveio::SaveData* save, const game::DealerData& data) {
    if (!save || !save->usable() || !data.valid) return;

    if (from_st == State::kBoltOnDone) {
        game::shop_install_bolt_on_turbo(data, *save, rec.data());
        ++written;
        sync_rec(save);
        return;
    }
    if (from_st == State::kRemoveTurboDone) {
        game::shop_remove_bolt_on_turbo(data, *save, rec.data());
        ++written;
        sync_rec(save);
        return;
    }
    if (from_st == State::kSellDone) {
        if (sell_from_store) {
            game::shop_sell_from_store(data, *save, selected_id, sell_qty);
        } else {
            game::shop_sell_fitted(data, *save, rec.data(), selected_id, sell_side);
        }
        ++written;
        sync_rec(save);
        return;
    }
    if (is_buy_notice_equip(from_st)) {
        game::shop_buy_and_equip(data, *save, rec.data(), g, row, selected_id, opt_cursor, side);
        ++written;
        sync_rec(save);
        return;
    }
    if (is_buy_notice_to_store(from_st) && (to_st == State::kCatIcons || to_st == State::kPartRows)) {
        game::shop_buy_to_store(data, *save, rec.data(), g, row, selected_id);
        ++written;
        sync_rec(save);
    }
}

void PartsShop::update(int64_t L, saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens) {
    if (leave_at >= 0) return;

    if (fade_out_at >= 0 && L >= fade_in_at) {
        const int64_t at = fade_in_at;
        fade_out_at = -1;
        fade_in_at = -1;
        const State was = state;
        const State target = fade_target;
        if (leaving_to_write) {
            leaving_to_write = false;
            commit_pending_write(was, target, save, data);
        }
        prev = was;
        state = target;
        under = target;
        state_from = at;
        state_out = -1;
        icon_move_from = -1;
        // After a sale, rebuild list and return to kSellSub if it became empty.
        if (was == State::kSellDone && (target == State::kSellFittedList || target == State::kSellStoreList)) {
            rebuild_sell_list(save, data, sell_from_store, true);
            if (sell_entries.empty()) {
                if (!stack.empty() && stack.back() == State::kSellSub) stack.pop_back();
                state = State::kSellSub;
                under = State::kSellSub;
            }
        } else {
            prepare_state(state, save, data, false);
        }
        blink_from = arrow_from = at + length_in(state, lens);
        return;
    }

    if (is_help_state(state) && help_out_from >= 0 && L >= help_out_from + length_out(state, lens)) {
        help_out_from = -1;
        prev = state;
        state = State::kPartRows;
        state_from = L;
        blink_from = L;
        return;
    }

    if (state_out >= 0 && L >= state_out + length_out(state, lens)) {
        const State was = state;
        const State to = next;
        state_out = -1;
        if (leaving_to_write) {
            leaving_to_write = false;
            commit_pending_write(was, to, save, data);
        }
        prev = was;
        state = to;
        state_from = L;
        if (is_popup_state(to)) {
            if (!is_popup_state(was)) under = was;
            // Preserve shared ask cursor for 0x17, 0x19, 0xD (parts_shop.md 7).
            blink_from = L + length_in(to, lens);
        } else {
            prepare_state(to, save, data, to == State::kPartRows || to == State::kSellFittedList || to == State::kSellStoreList ||
                                               (is_popup_state(was) && to == under));
            blink_from = arrow_from = L + length_in(to, lens);
        }
    }
}

PartsShop::Event PartsShop::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data,
                                 const SeqLens& lens) {
    if (leave_at >= 0 || fade_out_at >= 0 || state_out >= 0 || help_out_from >= 0) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    // LEFT / RIGHT in 0x10 are accepted while the page animation runs; only OK waits for it.
    if (state == State::kCatIcons && lr != 0) {
        g = (g + lr + 8) % 8;
        row = 0;
        row_top = 0;
        icon_move_from = L;
        cat_page_from = L;
        state_from = L;
        blink_from = L;
        return Event::kMove;
    }

    if (!steady(L, lens)) return Event::kNone;

    // ------------------------------------------------------------------ Help overlay (0x3B..0x4A)
    if (is_help_state(state)) {
        if (cancel) return Event::kNone;   // In help states CANCEL does nothing.
        if (ok) {
            const int pages = state == State::kHelpTurbo ? kHelpTurboPages : kHelpEnginePages;
            if (help_page + 1 < pages) {
                help_prev = help_page;
                ++help_page;
                help_turn_from = L;
                return Event::kOk;
            }
            help_out_from = L;
            return Event::kOk;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ YES/NO states (shared ask cursor)
    if (is_yes_no_state(state)) {
        if (ud != 0) {
            ask ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            if (ask != 1) {
                ask = 1;
                blink_from = L;
            }
            return Event::kCancel;
        }
        if (ok) {
            const bool yes = (ask == 0);
            const int32_t money = header_money_k(save);
            switch (state) {
            case State::kBoltOnAsk:
                if (!yes) { close_popup(L, State::kCatIcons); return Event::kCancel; }
                close_popup(L, money < game::part_price_k(data, game::kBoltOnTurboId) ? State::kTurboMoneyShort : State::kBoltOnDone);
                return Event::kOk;
            case State::kRemoveTurboAsk:
                if (!yes) { close_popup(L, State::kPartRows); return Event::kCancel; }
                close_popup(L, money < game::kTurboRemoveCostK ? State::kTurboMoneyShort : State::kRemoveTurboDone);
                return Event::kOk;
            case State::kNeedsTurboKit:
                if (!yes) { close_popup(L, under); return Event::kCancel; }
                from_needs_turbo = true;
                from_equip_no = false;
                close_popup(L, (g == 5 || g == 6) ? State::kEquipAsk : State::kBoughtNotice);
                return Event::kOk;
            case State::kSameLevel:
            case State::kLowerLevel:
                if (!yes) { close_popup(L, under); return Event::kCancel; }
                from_needs_turbo = false;
                from_equip_no = false;
                close_popup(L, State::kBoughtNotice);
                return Event::kOk;
            case State::kBuyAsk:
                if (!yes) { close_popup(L, under); return Event::kCancel; }
                from_needs_turbo = false;
                from_equip_no = false;
                close_popup(L, (g == 5 || g == 6) ? State::kEquipAsk : State::kBoughtNotice);
                return Event::kOk;
            case State::kMufflerSameLevel:
            case State::kMufflerLowerLevel:
            case State::kMufflerBuyAsk:
                if (!yes) { close_popup(L, under); return Event::kCancel; }
                from_needs_turbo = false;
                from_equip_no = false;
                close_popup(L, State::kMufflerBought);
                return Event::kOk;
            case State::kEquipAsk:
                if (yes) {
                    const State nxt = next_equip_step(data);
                    if (is_popup_state(nxt)) close_popup(L, nxt);
                    else out_to(L, nxt);
                    return Event::kOk;
                }
                if (g == 5 || g == 6) {
                    from_equip_no = true;
                    close_popup(L, from_side_screen ? State::kBoughtNoticeSide : State::kBoughtNotice);
                } else {
                    leaving_to_write = true;
                    stack = {State::kTop, State::kCatIcons};
                    close_popup(L, State::kPartRows);
                }
                return Event::kCancel;
            case State::kEquipTurboAsk:
                if (yes) {
                    const State nxt = next_equip_step(data);
                    if (is_popup_state(nxt)) close_popup(L, nxt);
                    else out_to(L, nxt);
                    return Event::kOk;
                }
                leaving_to_write = true;
                stack = {State::kTop, State::kCatIcons};
                close_popup(L, State::kPartRows);
                return Event::kCancel;
            case State::kMufflerEquipAsk:
                if (yes) {
                    out_to(L, State::kMufflerTip);
                    return Event::kOk;
                }
                leaving_to_write = true;
                stack = {State::kTop, State::kCatIcons};
                close_popup(L, State::kPartRows);
                return Event::kCancel;
            case State::kBothAsk:
                if (!yes) { close_popup(L, under); return Event::kCancel; }
                close_popup(L, State::kEquipped);
                return Event::kOk;
            case State::kSellConfirm:
            case State::kSellConfirmTurbo:
            case State::kSellConfirmSettings:
            case State::kSellConfirmRom:
            case State::kSellStoreConfirm:
                if (!yes) { close_popup(L, under); return Event::kCancel; }
                close_popup(L, State::kSellDone);
                return Event::kOk;
            default:
                break;
            }
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ OK-only notice states
    if (is_popup_state(state)) {
        if (!ok && !cancel) return Event::kNone;
        switch (state) {
        case State::kBuySpecialNotice:
            close_popup(L, State::kTop);
            return ok ? Event::kOk : Event::kCancel;
        case State::kSellSpecialNotice:
        case State::kSellNoneFitted:
        case State::kSellStoreEmpty:
            close_popup(L, State::kSellSub);
            return ok ? Event::kOk : Event::kCancel;
        case State::kBoltOnDone:
        case State::kRemoveTurboDone:
            leaving_to_write = true;
            stack = {State::kTop};
            close_popup(L, State::kCatIcons);
            return Event::kWrite;
        case State::kTurboMoneyShort:
            close_popup(L, State::kCatIcons);
            return ok ? Event::kOk : Event::kCancel;
        case State::kMoneyShort:
        case State::kCannotFit:
        case State::kMufflerMoneyShort:
        case State::kMufflerCannotFit:
            close_popup(L, under);
            return ok ? Event::kOk : Event::kCancel;
        case State::kBoughtNotice:
        case State::kBoughtNoticeSide:
            if (g == 6) {
                leaving_to_write = true;
                stack = {State::kTop};
                close_popup(L, State::kCatIcons);
                return Event::kWrite;
            }
            if (from_needs_turbo || g == 5 || (g == 7 && (row == 6 || row == 9))) {
                leaving_to_write = true;
                stack = {State::kTop, State::kCatIcons};
                close_popup(L, State::kPartRows);
                return Event::kWrite;
            }
            if (g == 1 && row == 0) {
                ask = 0;
                close_popup(L, State::kEquipTurboAsk);
                return ok ? Event::kOk : Event::kCancel;
            }
            ask = 0;
            close_popup(L, State::kEquipAsk);
            return ok ? Event::kOk : Event::kCancel;
        case State::kMufflerBought:
            if (cancel) {
                leaving_to_write = true;
                stack = {State::kTop, State::kCatIcons};
                close_popup(L, State::kPartRows);
                return Event::kWrite;
            }
            ask = 0;
            close_popup(L, State::kMufflerEquipAsk);
            return Event::kOk;
        case State::kEquipped:
        case State::kMufflerEquipped:
            leaving_to_write = true;
            stack = (g == 6) ? std::vector<State>{State::kTop} : std::vector<State>{State::kTop, State::kCatIcons};
            close_popup(L, g == 6 ? State::kCatIcons : State::kPartRows);
            return Event::kWrite;
        case State::kSellDone:
            leaving_to_write = true;
            stack = {State::kTop, State::kSellSub};
            fade_to(L, sell_from_store ? State::kSellStoreList : State::kSellFittedList, false);
            return Event::kWrite;
        default:
            close_popup(L, under);
            return ok ? Event::kOk : Event::kCancel;
        }
    }

    // ------------------------------------------------------------------ Normal states
    switch (state) {
    case State::kTop:
        if (lr != 0) {
            top_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            leave_at = L;
            return Event::kExitShop;
        }
        if (ok) {
            if (top_cursor == 0) {
                if (rec[0xC4] != 0) {
                    enter_popup(L, State::kBuySpecialNotice, 0);
                } else {
                    g = 0;
                    push_state(L, State::kCatIcons, false);
                }
            } else {
                sell_sub_cursor = 0;
                push_state(L, State::kSellSub, false);
            }
            return Event::kOk;
        }
        return Event::kNone;

    case State::kSellSub:
        if (ud != 0) {
            sell_sub_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ok) {
            if (sell_sub_cursor == 1) {
                const auto list = (save && save->usable()) ? game::shop_sell_store(data, *save) : std::vector<game::SellEntry>{};
                if (list.empty()) {
                    enter_popup(L, State::kSellStoreEmpty, 0);
                } else {
                    sell_from_store = true;
                    push_state(L, State::kSellStoreList, false);
                }
            } else {
                if (rec[0xC4] != 0) {
                    enter_popup(L, State::kSellSpecialNotice, 0);
                } else if (game::shop_sell_fitted(data, rec.data()).empty()) {
                    enter_popup(L, State::kSellNoneFitted, 0);
                } else {
                    sell_from_store = false;
                    push_state(L, State::kSellFittedList, false);
                }
            }
            return Event::kOk;
        }
        return Event::kNone;

    case State::kSellFittedList: {
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ud != 0 && !sell_entries.empty()) {
            return sell_list.step(ud, L) ? Event::kMove : Event::kBlocked;
        }
        const int page_step = pressed(pad::kR2) ? 1 : pressed(pad::kL2) ? -1 : 0;
        if (page_step != 0 && !sell_entries.empty()) {
            return sell_list.page(page_step, L) ? Event::kMove : Event::kBlocked;
        }
        if (ok) {
            if (sell_entries.empty()) return Event::kBlocked;
            sell_selected_idx = std::clamp(sell_list.cursor, 0, static_cast<int>(sell_entries.size()) - 1);
            const game::SellEntry& e = sell_entries[static_cast<size_t>(sell_selected_idx)];
            selected_id = e.id;
            sell_unit_k = e.sell_k;
            sell_side = e.side;
            sell_from_store = false;
            if (e.cat == game::PartList::kTurboKit) {
                enter_popup(L, State::kSellConfirmTurbo, 0);
            } else if ((e.cat == game::PartList::kTyre || e.cat == game::PartList::kWheel) && e.count == 2) {
                sell_side = 0;
                push_state(L, State::kSellSide, false);
            } else if (game::is_settings_cat(e.cat)) {
                enter_popup(L, e.cat == 0x0D ? State::kSellConfirmRom : State::kSellConfirmSettings, 0);
            } else {
                enter_popup(L, State::kSellConfirm, 0);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kSellSide:
        if (ud != 0) {
            const int ns = std::clamp(sell_side + ud, 0, 2);
            if (ns == sell_side) return Event::kBlocked;
            sell_side = ns;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ok) {
            enter_popup(L, State::kSellConfirm, 0);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kSellStoreList: {
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ud != 0 && !sell_entries.empty()) {
            return sell_list.step(ud, L) ? Event::kMove : Event::kBlocked;
        }
        const int page_step = pressed(pad::kR2) ? 1 : pressed(pad::kL2) ? -1 : 0;
        if (page_step != 0 && !sell_entries.empty()) {
            return sell_list.page(page_step, L) ? Event::kMove : Event::kBlocked;
        }
        if (ok) {
            if (sell_entries.empty()) return Event::kBlocked;
            sell_selected_idx = std::clamp(sell_list.cursor, 0, static_cast<int>(sell_entries.size()) - 1);
            const game::SellEntry& e = sell_entries[static_cast<size_t>(sell_selected_idx)];
            selected_id = e.id;
            sell_unit_k = e.sell_k;
            sell_max_qty = std::max(1, e.count);
            sell_qty = 1;
            sell_from_store = true;
            push_state(L, State::kSellQty, false);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kSellQty:
        if (lr != 0) {
            if (sell_max_qty <= 1) return Event::kBlocked;
            // Wraps 1..count (parts_shop.md 2).
            sell_qty = ((sell_qty - 1 + lr + sell_max_qty) % sell_max_qty) + 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ok) {
            // 0xD does NOT reset ask cursor (parts_shop.md 7).
            enter_popup(L, State::kSellStoreConfirm, 0, true);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kCatIcons:
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ok) {
            if (g == 6) {
                brand = 0;
                push_state(L, State::kWheelBrands, true);
                return Event::kOk;
            }
            if (g == 1 && !has_turbo(data)) {
                // 0x17 does NOT reset ask cursor (parts_shop.md 7).
                enter_popup(L, State::kBoltOnAsk, 0, true);
                return Event::kOk;
            }
            row = 0;
            row_top = 0;
            push_state(L, State::kPartRows, false);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kPartRows: {
        const int n = game::shop_row_count(g);
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (pressed(pad::kR1) && (g == 0 || g == 1)) {
            help_page = 0;
            help_prev = 0;
            help_turn_from = -1;
            help_out_from = -1;
            help_enter_from = L;
            prev = state;
            state = g == 1 ? State::kHelpTurbo : State::kHelpEngine;
            return Event::kOk;
        }
        if (ud != 0 && n > 0) {
            const int nr = std::clamp(row + ud, 0, n - 1);
            if (nr == row) return Event::kBlocked;
            row = nr;
            if (g == 7) {
                const int old_top = row_top;
                if (row < row_top) row_top = row;
                if (row >= row_top + kDressVisible) row_top = row - kDressVisible + 1;
                if (row_top != old_top) {
                    row_prev_top = old_top;
                    row_scroll_dir = row_top > old_top ? 1 : -1;
                    row_scroll_from = L;
                    arrow_from = L;
                }
            }
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if (!game::shop_row_enabled(data, game::shop_db_rec(data, rec.data()), rec.data(), g, row)) {
                return Event::kBlocked;
            }
            from_side_screen = false;
            if (g == 0) {
                maker = 0;
                push_state(L, State::kMakerList, true);
            } else if (g == 1) {
                if (row == 0) {
                    push_state(L, State::kItemList, true);
                } else if (row >= 1 && row <= 3) {
                    maker = 0;
                    push_state(L, State::kMakerList, true);
                } else if (row == 4) {
                    // 0x19 does NOT reset ask cursor (parts_shop.md 7).
                    enter_popup(L, State::kRemoveTurboAsk, 0, true);
                }
            } else if (g == 2 && row == 0) {
                push_state(L, State::kMufflerList, false);
            } else if (g == 7 && (row == 0 || row == 4 || row == 5 || row == 6 || row == 9)) {
                push_state(L, State::kFixedItem, true);
            } else {
                push_state(L, State::kItemList, true);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kMakerList:
        if (ud != 0) {
            const int nm = std::clamp(maker + ud, 0, kMakerCount - 1);
            if (nm == maker) return Event::kBlocked;
            maker = nm;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ok) {
            if (save && save->usable() && game::shop_candidates(data, *save, rec.data(), g, row, maker).empty()) {
                return Event::kBlocked;
            }
            push_state(L, State::kItemList, true);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kItemList:
    case State::kMufflerList: {
        const bool is_muffler = (state == State::kMufflerList);
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ud != 0 && !items.empty()) {
            const int before = item_cursor;
            step_list(L, ud, static_cast<int>(items.size()), kListVisible, item_cursor, item_top);
            if (item_cursor != before) {
                selected_id = items[static_cast<size_t>(item_cursor)];
                refresh_preview(save, data);
                return Event::kMove;
            }
            return Event::kBlocked;
        }
        if (ok) {
            if (items.empty() || !save || !save->usable()) return Event::kBlocked;
            selected_id = items[static_cast<size_t>(std::clamp(item_cursor, 0, static_cast<int>(items.size()) - 1))];
            const game::BuyDecision dec = game::shop_decide_purchase(
                data, *save, game::shop_db_rec(data, rec.data()), rec.data(), g, row, selected_id);
            switch (dec) {
            case game::BuyDecision::kMoneyShort:
                enter_popup(L, is_muffler ? State::kMufflerMoneyShort : State::kMoneyShort, 0);
                break;
            case game::BuyDecision::kCannotFit:
                enter_popup(L, is_muffler ? State::kMufflerCannotFit : State::kCannotFit, 0);
                break;
            case game::BuyDecision::kNeedsTurboKit:
                enter_popup(L, State::kNeedsTurboKit, 0);
                break;
            case game::BuyDecision::kSameLevel:
                enter_popup(L, is_muffler ? State::kMufflerSameLevel : State::kSameLevel, 1);
                break;
            case game::BuyDecision::kLowerLevel:
                enter_popup(L, is_muffler ? State::kMufflerLowerLevel : State::kLowerLevel, 1);
                break;
            case game::BuyDecision::kBuy:
                enter_popup(L, is_muffler ? State::kMufflerBuyAsk : State::kBuyAsk, 0);
                break;
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kFixedItem: {
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ok) {
            if (items.empty() || !save || !save->usable()) return Event::kBlocked;
            selected_id = items[0];
            const game::BuyDecision dec = game::shop_decide_purchase(
                data, *save, game::shop_db_rec(data, rec.data()), rec.data(), g, row, selected_id);
            switch (dec) {
            case game::BuyDecision::kMoneyShort: enter_popup(L, State::kMoneyShort, 0); break;
            case game::BuyDecision::kCannotFit: enter_popup(L, State::kCannotFit, 0); break;
            case game::BuyDecision::kNeedsTurboKit: enter_popup(L, State::kNeedsTurboKit, 0); break;
            case game::BuyDecision::kSameLevel: enter_popup(L, State::kSameLevel, 1); break;
            case game::BuyDecision::kLowerLevel: enter_popup(L, State::kLowerLevel, 1); break;
            case game::BuyDecision::kBuy: enter_popup(L, State::kBuyAsk, 0); break;
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kOptionList: {
        const int count = g == 3 ? 4 : 3;
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int before = opt_cursor[0];
            step_list(L, ud, count, kListVisible, opt_cursor[0], opt_top[0]);
            if (opt_cursor[0] != before) {
                refresh_preview(save, data);
                return Event::kMove;
            }
            return Event::kBlocked;
        }
        if (ok) {
            out_to(L, State::kEquipped);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kMufflerTip:
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int before = opt_cursor[0];
            step_list(L, ud, 9, kListVisible, opt_cursor[0], opt_top[0]);
            return opt_cursor[0] != before ? Event::kMove : Event::kBlocked;
        }
        if (ok) {
            out_to(L, State::kMufflerEquipped);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kTyreSide:
    case State::kWheelSide:
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int ns = std::clamp(side + ud, 0, 2);
            if (ns == side) return Event::kBlocked;
            side = ns;
            blink_from = L;
            refresh_preview(save, data);
            return Event::kMove;
        }
        if (ok) {
            from_side_screen = true;
            if (side == 0) {
                const int32_t price = game::part_price_k(data, selected_id) * 2;
                if (header_money_k(save) < price) {
                    enter_popup(L, State::kMoneyShort, 0);
                } else {
                    enter_popup(L, State::kBothAsk, 0);
                }
            } else {
                out_to(L, State::kEquipped);
            }
            return Event::kOk;
        }
        return Event::kNone;

    case State::kWheelBrands:
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int before = brand;
            step_list(L, ud, kWheelBrandCount, kListVisible, item_cursor, item_top);
            if (item_cursor == before) return Event::kBlocked;
            brand = item_cursor;
            brand_top = item_top;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if (save && save->usable() && game::shop_candidates(data, *save, rec.data(), 6, 0, brand).empty()) {
                return Event::kBlocked;
            }
            push_state(L, State::kWheelStrip, true);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kWheelStrip:
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (pressed(pad::kR1)) {
            wheel_view = (wheel_view + 1) % 3;
            return Event::kMove;
        }
        if (lr != 0 && !items.empty()) {
            const int before = item_cursor;
            step_list(L, lr, static_cast<int>(items.size()), kWheelVisible, item_cursor, item_top);
            if (item_cursor != before) {
                selected_id = items[static_cast<size_t>(item_cursor)];
                refresh_preview(save, data);
                return Event::kMove;
            }
            return Event::kBlocked;
        }
        if (ok) {
            if (items.empty()) return Event::kBlocked;
            selected_id = items[static_cast<size_t>(std::clamp(item_cursor, 0, static_cast<int>(items.size()) - 1))];
            push_state(L, State::kWheelOffset, false);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kWheelOffset:
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (pressed(pad::kR1)) {
            wheel_view = (wheel_view + 1) % 3;
            return Event::kMove;
        }
        if (ud != 0) {
            const int no = std::clamp(opt_cursor[0] + ud, 0, 2);
            if (no == opt_cursor[0]) return Event::kBlocked;
            opt_cursor[0] = no;
            blink_from = L;
            refresh_preview(save, data);
            return Event::kMove;
        }
        if (ok) {
            if (!save || !save->usable() || selected_id < 0) return Event::kBlocked;
            const game::BuyDecision dec = game::shop_decide_purchase(
                data, *save, game::shop_db_rec(data, rec.data()), rec.data(), 6, 0, selected_id);
            switch (dec) {
            case game::BuyDecision::kMoneyShort: enter_popup(L, State::kMoneyShort, 0); break;
            case game::BuyDecision::kCannotFit: enter_popup(L, State::kCannotFit, 0); break;
            default: enter_popup(L, State::kBuyAsk, 0); break;
            }
            return Event::kOk;
        }
        return Event::kNone;

    case State::kWingPoint:
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int before = opt_cursor[1];
            step_list(L, ud, 2, 4, opt_cursor[1], opt_top[1]);
            if (opt_cursor[1] != before) {
                refresh_preview(save, data);
                return Event::kMove;
            }
            return Event::kBlocked;
        }
        if (ok) {
            push_state(L, State::kWingStay, false);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kWingStay:
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int before = opt_cursor[0];
            step_list(L, ud, 4, 4, opt_cursor[0], opt_top[0]);
            if (opt_cursor[0] != before) {
                refresh_preview(save, data);
                return Event::kMove;
            }
            return Event::kBlocked;
        }
        if (ok) {
            push_state(L, State::kWingPlate, false);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kWingPlate:
        if (cancel) {
            pop_state(L);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int before = opt_cursor[2];
            step_list(L, ud, 3, 4, opt_cursor[2], opt_top[2]);
            if (opt_cursor[2] != before) {
                refresh_preview(save, data);
                return Event::kMove;
            }
            return Event::kBlocked;
        }
        if (ok) {
            out_to(L, State::kEquipped);
            return Event::kOk;
        }
        return Event::kNone;

    default:
        break;
    }

    return Event::kNone;
}

}  // namespace partsshop
