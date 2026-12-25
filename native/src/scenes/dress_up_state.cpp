#include "scenes/dress_up_state.h"

#include <cstring>

#include "formats/car_db.h"
#include "game/parts_shop.h"
#include "input/pad_state.h"

namespace dressup {
namespace {

bool step_cyclic(garage::ListView& lv, int d, int64_t L) {
    if (lv.total <= 0) return false;
    lv.cyclic = true;
    if (lv.total <= lv.lines) {
        lv.arrows = L;
        lv.cursor = (lv.cursor + d + lv.total) % lv.total;
        lv.line = lv.cursor;
        lv.blink = L;
        return true;
    }
    return lv.step(d, L);
}

bool is_strip_dialog(State s) {
    return s == State::kAskStripLayer || s == State::kAskStripAll || s == State::kAskInitLayer ||
           s == State::kAskInitAll || s == State::kSetAskStripAll || s == State::kSetAskInitAll;
}

bool is_set_state(State s) {
    return s == State::kSetStamp || s == State::kSetStripMenu || s == State::kOverwrite ||
           s == State::kLusterSet || s == State::kViewSet || s == State::kSetAskStripAll ||
           s == State::kSetAskInitAll || s == State::kAskAttachSet || s == State::kAskAbortSet;
}

}  // namespace

bool DressUp::is_popup_state(State s) {
    switch (s) {
    case State::kNoSticker:
    case State::kLusterStamp:
    case State::kLusterSet:
    case State::kAskStripLayer:
    case State::kAskStripAll:
    case State::kAskInitLayer:
    case State::kAskInitAll:
    case State::kAskAttachStamp:
    case State::kAskAbortStamp:
    case State::kSetAskStripAll:
    case State::kSetAskInitAll:
    case State::kAskAttachSet:
    case State::kAskAbortSet:
        return true;
    default:
        return false;
    }
}

bool DressUp::is_yes_no_state(State s) {
    switch (s) {
    case State::kAskStripLayer:
    case State::kAskStripAll:
    case State::kAskInitLayer:
    case State::kAskInitAll:
    case State::kAskAttachStamp:
    case State::kAskAbortStamp:
    case State::kSetAskStripAll:
    case State::kSetAskInitAll:
    case State::kAskAttachSet:
    case State::kAskAbortSet:
        return true;
    default:
        return false;
    }
}

bool DressUp::is_editor_state(State s) {
    return s == State::kStamp || s == State::kSetStamp || s == State::kInspectSheet;
}

bool DressUp::is_editor_overlay() const {
    return (is_popup_state(state) && (under == State::kStamp || under == State::kStripMenu)) ||
           state == State::kPicker || state == State::kStripMenu;
}

bool DressUp::shows_car() const {
    return state == State::kInspectBody || state == State::kViewStamp || state == State::kAskAttachStamp ||
           state == State::kViewSet || state == State::kAskAttachSet;
}

bool DressUp::editor_visible() const {
    switch (state) {
    case State::kStamp:
    case State::kSetStamp:
    case State::kInspectSheet:
    case State::kPicker:
    case State::kStripMenu:
    case State::kLusterStamp:
    case State::kAskStripLayer:
    case State::kAskStripAll:
    case State::kAskInitLayer:
    case State::kAskInitAll:
    case State::kAskAbortStamp:
    case State::kSetStripMenu:
    case State::kOverwrite:
    case State::kLusterSet:
    case State::kSetAskStripAll:
    case State::kSetAskInitAll:
    case State::kAskAbortSet:
        return true;
    default:
        return false;
    }
}

PopupKind DressUp::popup_kind() const {
    if (state == State::kNoSticker) return PopupKind::kOk;
    if (state == State::kLusterStamp || state == State::kLusterSet) return PopupKind::kLuster;
    if (is_yes_no_state(state)) return PopupKind::kYesNo;
    return PopupKind::kNone;
}

uint32_t DressUp::popup_msg() const {
    switch (state) {
    case State::kNoSticker: return 0xC64u;
    case State::kLusterStamp:
    case State::kLusterSet: return 0xC0Du;
    case State::kAskStripLayer: return 0xC09u;
    case State::kAskStripAll:
    case State::kSetAskStripAll: return 0xC0Au;
    case State::kAskInitLayer: return 0xC0Bu;
    case State::kAskInitAll:
    case State::kSetAskInitAll: return 0xC0Cu;
    case State::kAskAttachStamp:
    case State::kAskAttachSet: return game::any_sheet(work) ? 0xC0Eu : 0xC76u;
    case State::kAskAbortStamp:
    case State::kAskAbortSet: return 0xC07u;
    default: return 0x32Eu;
    }
}

uint32_t DressUp::help_bar_msg() const {
    switch (state) {
    case State::kTop:
    case State::kNoSticker: return 0xBEBu + static_cast<uint32_t>(std::clamp(top_cursor, 0, 2));
    case State::kSheetMenu: return 0xBF2u + static_cast<uint32_t>(std::clamp(sheet_menu_cursor, 0, 3));
    case State::kColourMenu: return 0xC85u + static_cast<uint32_t>(std::clamp(colour_cursor, 0, 2));
    case State::kStripMenu:
    case State::kAskStripLayer:
    case State::kAskStripAll:
    case State::kAskInitLayer:
    case State::kAskInitAll: return 0xBFBu + static_cast<uint32_t>(std::clamp(strip_cursor, 0, 3));
    case State::kSetStripMenu:
    case State::kSetAskStripAll:
    case State::kSetAskInitAll: return 0xBFCu + static_cast<uint32_t>(2 * std::clamp(strip_cursor, 0, 1));
    default: return 0x32Eu;
    }
}

uint32_t DressUp::strip_mask() const {
    if (state == State::kSetStripMenu || state == State::kSetAskStripAll || state == State::kSetAskInitAll) {
        return game::side_has_sheet(work[side]) ? 0x3u : 0x2u;
    }
    uint32_t mask = 0xCu;  // INITIALIZE and INITIALIZE ALL are always enabled
    if (work[side].layer[layer].id >= 0) mask |= 0x1u;
    if (game::side_has_sheet(work[side])) mask |= 0x2u;
    return mask;
}

int DressUp::first_enabled_strip(bool is_set) const {
    if (is_set) return game::side_has_sheet(work[side]) ? 0 : 1;
    if (work[side].layer[layer].id >= 0) return 0;
    if (game::side_has_sheet(work[side])) return 1;
    return 2;
}

int DressUp::list_entry_id(int index) const {
    if (index < 0 || index >= static_cast<int>(list_ids.size())) return game::kNoSheet;
    return list_ids[static_cast<size_t>(index)];
}

int DressUp::current_sheet_id() const {
    if (state == State::kSetStamp || state == State::kOverwrite) return -1;
    return list_entry_id(list.cursor);
}

int DressUp::counter_total() const {
    if (state == State::kSetStamp || state == State::kOverwrite || state == State::kLusterSet ||
        state == State::kViewSet || state == State::kAskAttachSet || state == State::kAskAbortSet) {
        return 0;
    }
    return list.total;
}

int DressUp::counter_pos() const {
    if (list.total <= 0) return 0;
    if (state == State::kInspectSheet) return list.cursor + 1;
    // In state 5, NO SHEET counts as the last ("15/15") regardless of whether it sits at index 0 or n.
    const int id = list_entry_id(list.cursor);
    if (id < 0) return list.total;
    if (list.total > kListLines) return list.cursor;
    return list.cursor + 1;
}

int DressUp::attached_index() const {
    if (state != State::kStamp && !is_editor_overlay()) return -1;
    // The picker works on the layer already; the mark follows the sheet from before until OK.
    const int id = (state == State::kPicker ? backup : work[side]).layer[layer].id;
    if (id < 0) return -1;
    for (size_t i = 0; i < list_ids.size(); ++i) {
        if (list_ids[i] == id) return static_cast<int>(i);
    }
    return -1;
}

bool DressUp::sheet_colourable() const {
    if (state == State::kSetStamp) return false;
    const int id = current_sheet_id();
    return id >= 0 && game::colourable(side, id);
}

bool DressUp::sheet_badge_visible() const {
    if (state == State::kSetStamp || is_set_state(state)) return game::preset_badge_visible(side, placing);
    const int id = current_sheet_id();
    return id >= 0 && game::badge_visible(side, id);
}

int64_t DressUp::length_in(State s, const SeqLens& lens) const {
    switch (s) {
    case State::kTop: return lens.top_in;
    case State::kSheetMenu: return lens.sheet_menu_in;
    case State::kColourMenu: return lens.colour_menu_in;
    case State::kNoSticker: return lens.notice_in;
    case State::kStamp:
    case State::kSetStamp:
        return std::max({lens.ed_bg_in, lens.list_in, lens.cat_hdr_in, lens.frame_in,
                         side == 0 ? lens.side0_in : lens.side1_in,
                         s == State::kSetStamp ? lens.set_title_in : int64_t{0}});
    case State::kInspectSheet:
        return std::max({lens.ed_bg_in, lens.list_in, lens.cat_hdr_in,
                         side == 0 ? lens.insp_side0_in : lens.insp_side1_in});
    case State::kInspectBody:
    case State::kViewStamp:
    case State::kViewSet: return lens.full_car_in;
    case State::kPicker: return lens.picker_in;
    case State::kStripMenu:
    case State::kSetStripMenu: return lens.strip_in;
    case State::kOverwrite: return lens.overwrite_in;
    default: return lens.ask_in;
    }
}

int64_t DressUp::length_out(State s, const SeqLens& lens) const {
    switch (s) {
    case State::kTop: return lens.top_out;
    case State::kSheetMenu: return lens.sheet_menu_out;
    case State::kColourMenu: return lens.colour_menu_out;
    case State::kNoSticker: return lens.notice_out;
    case State::kStamp:
    case State::kSetStamp: return lens.frame_out;
    case State::kPicker: return lens.picker_out;
    case State::kStripMenu:
    case State::kSetStripMenu: return lens.strip_out;
    case State::kOverwrite: return lens.overwrite_out;
    default: return lens.ask_out;
    }
}

bool DressUp::has_out_anim(State from_st, State to_st) const {
    if (from_st == State::kTop && (to_st == State::kSheetMenu || to_st == State::kColourMenu)) return true;
    if ((from_st == State::kSheetMenu || from_st == State::kColourMenu) && to_st == State::kTop) return true;
    if ((from_st == State::kStamp || from_st == State::kSetStamp) &&
        (to_st == State::kPicker || to_st == State::kOverwrite || to_st == State::kStripMenu ||
         to_st == State::kSetStripMenu)) {
        return true;
    }
    if (from_st == State::kPicker && to_st == State::kStamp) return true;
    if ((from_st == State::kStripMenu || from_st == State::kSetStripMenu) &&
        (to_st == State::kStamp || to_st == State::kSetStamp)) {
        return true;
    }
    if (from_st == State::kOverwrite && to_st == State::kSetStamp) return true;
    if (from_st == State::kNoSticker) return true;
    if (is_popup_state(from_st)) return true;
    return false;
}

game::Sheet DressUp::query_default_colour(int s, int id) const {
    if (id < 0) return game::cleared_sheet();
    game::Sheet out = game::cleared_sheet();
    if (default_colour) out = default_colour(s, id);
    if (out.hue >= game::kNoColour) {
        out.hue = game::kNoColour;
        out.sat = 0;
        out.val = 0;
    }
    out.id = static_cast<int16_t>(id);
    return out;
}

void DressUp::sync_car(const saveio::SaveData* save, const game::DealerData& data) {
    if (save && save->usable()) {
        if (const uint8_t* r = save->car_record()) std::memcpy(car.data(), r, car.size());
    }
    game::read_sheets(car.data(), car_sheets);
    car_maker = 0;
    if (data.valid) {
        if (const uint8_t* db = game::shop_db_rec(data, car.data())) {
            car_maker = static_cast<int>(db[cardb::kCarDbMakerOff]);
        }
    }
}

void DressUp::write_car_sheets(saveio::SaveData* save, const game::SheetSide sides[game::kSheetSides]) {
    game::write_sheets(car.data(), sides);
    std::memcpy(car_sheets, sides, sizeof(car_sheets));
    if (!save || !save->usable()) return;
    for (size_t i = game::kSheetBlockOff; i < game::kSheetBlockOff + game::kSheetBlockBytes; ++i) {
        save->set_car_byte(i, car[i]);
    }
    ++written;
}

void DressUp::reset_cursor_memory() {
    for (int s = 0; s < game::kSheetSides; ++s) {
        side_mem[s] = SideMem{};
        for (int l = 0; l < game::kSheetLayers; ++l) {
            mem_cat[s][l] = 0;
            mem_id[s][l] = game::kNoSheet;
        }
    }
}

void DressUp::reset_editor_copies(bool inspect) {
    entry[0] = car_sheets[0];
    entry[1] = car_sheets[1];
    if (inspect) {
        game::clear_sheets(work);
        work[0].luster = work[1].luster = 0;
        work[0].unused = work[1].unused = 0;
        layer = 4;  // all 13 categories available
    } else {
        work[0] = car_sheets[0];
        work[1] = car_sheets[1];
        layer = 0;
    }
    game::clear_side(placing);
    placing.luster = placing.unused = 0;
    game::clear_side(backup);
    backup.luster = backup.unused = 0;
    side = 0;
    category = 0;
    preset = 0;
    reset_cursor_memory();
}

void DressUp::rebuild_sheet_list(int64_t L, const saveio::SaveData* save, bool inspect, int select_id,
                                 bool select_no_sheet) {
    const std::vector<int> cands = game::sheet_candidates(save, side, category, car_maker, inspect);
    list_ids.clear();
    if (inspect) {
        list_ids = cands;
    } else {
        const int total = static_cast<int>(cands.size()) + 1;
        if (total > kListLines) {
            // Section 10: >10 entries puts NO SHEET before the first sheet.
            list_ids.push_back(game::kNoSheet);
            list_ids.insert(list_ids.end(), cands.begin(), cands.end());
        } else {
            // Section 10: <=10 entries puts NO SHEET after the last sheet.
            list_ids = cands;
            list_ids.push_back(game::kNoSheet);
        }
    }
    const int total = static_cast<int>(list_ids.size());
    int idx = 0;
    if (!inspect && select_no_sheet) {
        idx = (total > kListLines) ? 0 : std::max(0, total - 1);
    } else if (select_id >= 0) {
        for (int i = 0; i < total; ++i) {
            if (list_ids[static_cast<size_t>(i)] == select_id) {
                idx = i;
                break;
            }
        }
    }
    list = garage::ListView{};
    list.cyclic = true;
    list.cursor = std::clamp(idx, 0, std::max(0, total - 1));
    list.line = (total <= kListLines) ? list.cursor : 0;
    list.open(total, kListLines, L);
}

void DressUp::rebuild_preset_list(int64_t L, const game::DressUpPresets& presets, int select_preset) {
    const int total = presets.count(side);
    preset = std::clamp(select_preset, 0, std::max(0, total - 1));
    list_ids.clear();
    list = garage::ListView{};
    list.cyclic = true;
    list.cursor = preset;
    list.line = (total <= kListLines) ? list.cursor : 0;
    list.open(total, kListLines, L);
}

void DressUp::refresh_placing(const game::DressUpPresets& presets) {
    game::clear_side(placing);
    if (state == State::kSetStamp || state == State::kOverwrite) {
        if (presets.valid && preset >= 0 && preset < presets.count(side)) {
            placing = presets.at(side, preset);
        }
        return;
    }
    const int id = list_entry_id(list.cursor);
    if (id >= 0) {
        placing.layer[layer] = query_default_colour(side, id);
    }
}

void DressUp::update_picker_preview() {
    const game::Sheet s{static_cast<uint16_t>(std::clamp(picker_h, 0, 359)),
                        static_cast<uint8_t>(std::clamp(picker_s, 0, 255)),
                        static_cast<uint8_t>(std::clamp(picker_v, 0, 255)),
                        static_cast<int16_t>(picker_id)};
    placing.layer[layer] = s;
    work[side].layer[layer] = s;
}

void DressUp::open(int64_t from, const saveio::SaveData* save, const game::DealerData& data,
                   const game::DressUpPresets& presets, const SeqLens& lens) {
    (void)presets;
    const auto saved_cb = std::move(default_colour);
    const bool cr = colour_ready;
    const bool sr = sticker_ready;
    *this = DressUp{};
    default_colour = saved_cb;
    colour_ready = cr;
    sticker_ready = sr;
    first = state_from = from;
    state = prev = under = next = State::kTop;
    sync_car(save, data);
    blink_from = from + length_in(State::kTop, lens);
}

void DressUp::return_from_colour(int64_t L, int kind, const saveio::SaveData* save, const game::DealerData& data,
                                 const SeqLens& lens) {
    sync_car(save, data);
    leave_to_colour = false;
    fade_out_at = fade_in_at = state_out = -1;
    stack = {State::kTop};
    top_cursor = 2;
    colour_cursor = std::clamp(kind, 0, 2);
    state = prev = under = next = State::kColourMenu;
    state_from = L;
    blink_from = L + length_in(state, lens);
}

void DressUp::return_from_sticker(int64_t L, const saveio::SaveData* save, const game::DealerData& data,
                                  const SeqLens& lens) {
    sync_car(save, data);
    leave_to_sticker = false;
    fade_out_at = fade_in_at = state_out = -1;
    stack.clear();
    top_cursor = 1;
    state = prev = under = next = State::kTop;
    state_from = L;
    blink_from = L + length_in(state, lens);
}

void DressUp::fade_to(int64_t L, State to) {
    fade_out_at = L;
    fade_in_at = L + kFadeOut;
    fade_target = to;
}

void DressUp::out_to(int64_t L, State to) {
    if (!has_out_anim(state, to)) {
        prev = state;
        state = to;
        state_from = L;
        state_out = -1;
        return;
    }
    prev = state;
    next = to;
    state_out = L;
}

void DressUp::push_state(int64_t L, State to, bool fade) {
    stack.push_back(state);
    goto_state(L, to, fade);
}

void DressUp::pop_state(int64_t L, bool fade) {
    if (stack.empty()) {
        leave_at = L;
        return;
    }
    const State to = stack.back();
    stack.pop_back();
    goto_state(L, to, fade);
}

void DressUp::goto_state(int64_t L, State to, bool fade) {
    if (fade) fade_to(L, to);
    else out_to(L, to);
}

void DressUp::enter_popup(int64_t L, State dlg, int preset_ask) {
    under = state;
    prev = state;
    state = dlg;
    state_from = L;
    state_out = -1;
    ask = preset_ask;
    blink_from = L + (is_yes_no_state(dlg) ? 26 : 17);
}

void DressUp::close_popup(int64_t L, State back_to) {
    next = back_to;
    state_out = L;
}

bool DressUp::steady(int64_t L, const SeqLens& lens) const {
    if (leave_at >= 0 || fade_out_at >= 0 || state_out >= 0) return false;
    if (is_editor_state(state) && list.scrolled(L) >= 0) return false;
    if (layer_scroll_from >= 0 && L >= layer_scroll_from && L < layer_scroll_from + lens.list_layer_l) return false;
    return L >= state_from + length_in(state, lens);
}

void DressUp::finish_stamp_or_set(int64_t L, bool is_set, saveio::SaveData* save, bool& wrote) {
    wrote = false;
    if (!game::any_sheet(work)) {
        game::set_luster(work, false);
        write_car_sheets(save, work);
        wrote = true;
        fade_to(L, is_set ? State::kViewSet : State::kViewStamp);
        return;
    }
    luster_cursor = ((work[0].luster & 1u) != 0 && game::luster_allowed(work)) ? 1 : 0;
    enter_popup(L, is_set ? State::kLusterSet : State::kLusterStamp, 0);
}

void DressUp::update(int64_t L, saveio::SaveData* save, const game::DealerData& data,
                     const game::DressUpPresets& presets, const SeqLens& lens) {
    if (leave_at >= 0) return;

    if (fade_out_at >= 0 && L >= fade_in_at) {
        if (leave_to_colour || leave_to_sticker) {
            fade_out_at = -1;
            fade_in_at = -1;
            return;
        }
        const int64_t at = fade_in_at;
        fade_out_at = -1;
        fade_in_at = -1;
        const State was = state;
        state = fade_target;
        under = state;
        prev = was;
        state_from = at;
        state_out = -1;
        if (state == State::kSheetMenu) stack = {State::kTop};
        if (was == State::kSheetMenu && (state == State::kStamp || state == State::kSetStamp)) {
            sync_car(save, data);
            reset_editor_copies(false);
            if (state == State::kStamp) rebuild_sheet_list(at, save, false, -1, true);
            else rebuild_preset_list(at, presets, 0);
            refresh_placing(presets);
        } else if (was == State::kSheetMenu && state == State::kInspectSheet) {
            sync_car(save, data);
            reset_editor_copies(true);
            rebuild_sheet_list(at, save, true, -1, false);
            refresh_placing(presets);
        } else if (state == State::kStamp && (was == State::kViewStamp || was == State::kAskAttachStamp)) {
            // Keep work as already written; restore list cursor.
            refresh_placing(presets);
        } else if (state == State::kSetStamp && (was == State::kViewSet || was == State::kAskAttachSet)) {
            refresh_placing(presets);
        }
        blink_from = at + length_in(state, lens);
        return;
    }

    if (state_out >= 0 && L >= state_out + length_out(state, lens)) {
        const State was = state;
        const State to = next;
        state_out = -1;
        prev = was;
        state = to;
        state_from = L;
        if (is_popup_state(to)) {
            if (!is_popup_state(was)) under = was;
            blink_from = L + length_in(to, lens);
        } else {
            if (to == State::kStripMenu || to == State::kSetStripMenu) {
                // Back from a dialog the cursor stays, unless its row is greyed now.
                if (!is_strip_dialog(was) || ((strip_mask() >> strip_cursor) & 1u) == 0) {
                    strip_cursor = first_enabled_strip(to == State::kSetStripMenu);
                }
            }
            if (to == State::kStamp || to == State::kSetStamp) refresh_placing(presets);
            blink_from = L + length_in(to, lens);
        }
    }
}

DressUp::Event DressUp::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data,
                             const game::DressUpPresets& presets, const SeqLens& lens) {
    (void)data;
    if (!steady(L, lens)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    // ------------------------------------------------------------------ OK-only popup (state 4)
    if (state == State::kNoSticker) {
        if (!ok && !cancel) return Event::kNone;
        close_popup(L, State::kTop);
        return ok ? Event::kOk : Event::kCancel;
    }

    // ------------------------------------------------------------------ LUSTER popup (0xC / 0x16)
    if (state == State::kLusterStamp || state == State::kLusterSet) {
        const bool is_set = (state == State::kLusterSet);
        if (ud != 0) {
            luster_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            close_popup(L, is_set ? State::kSetStamp : State::kStamp);
            return Event::kCancel;
        }
        if (ok) {
            if (luster_cursor == 1 && !game::luster_allowed(work)) return Event::kBlocked;
            game::set_luster(work, luster_cursor == 1);
            write_car_sheets(save, work);
            fade_to(L, is_set ? State::kViewSet : State::kViewStamp);
            return Event::kWrite;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ YES/NO dialogs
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
            switch (state) {
            case State::kAskStripLayer:
                if (yes) game::clear_layer(work[side], layer);
                close_popup(L, State::kStripMenu);
                return yes ? Event::kOk : Event::kCancel;
            case State::kAskStripAll:
                if (yes) game::clear_side(work[side]);
                close_popup(L, State::kStripMenu);
                return yes ? Event::kOk : Event::kCancel;
            case State::kAskInitLayer:
                if (yes) work[side].layer[layer] = entry[side].layer[layer];
                close_popup(L, State::kStripMenu);
                return yes ? Event::kOk : Event::kCancel;
            case State::kAskInitAll:
                if (yes) work[side] = entry[side];
                close_popup(L, State::kStripMenu);
                return yes ? Event::kOk : Event::kCancel;
            case State::kSetAskStripAll:
                if (yes) game::clear_side(work[side]);
                close_popup(L, State::kSetStripMenu);
                return yes ? Event::kOk : Event::kCancel;
            case State::kSetAskInitAll:
                if (yes) work[side] = entry[side];
                close_popup(L, State::kSetStripMenu);
                return yes ? Event::kOk : Event::kCancel;
            case State::kAskAttachStamp:
            case State::kAskAttachSet:
                if (yes) {
                    sheet_menu_cursor = (state == State::kAskAttachSet) ? 1 : 0;
                    fade_to(L, State::kSheetMenu);
                    return Event::kOk;
                }
                fade_to(L, (state == State::kAskAttachSet) ? State::kSetStamp : State::kStamp);
                return Event::kCancel;
            case State::kAskAbortStamp:
            case State::kAskAbortSet: {
                const bool is_set = (state == State::kAskAbortSet);
                if (!yes) {
                    close_popup(L, is_set ? State::kSetStamp : State::kStamp);
                    return Event::kCancel;
                }
                const bool changed = !game::layers_equal(car_sheets, entry);
                if (changed) write_car_sheets(save, entry);
                fade_to(L, State::kSheetMenu);
                return changed ? Event::kWrite : Event::kOk;
            }
            default:
                break;
            }
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ Normal states
    switch (state) {
    case State::kTop:
        if (lr != 0) {
            const int n = std::clamp(top_cursor + lr, 0, 2);
            if (n == top_cursor) return Event::kBlocked;
            top_cursor = n;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            leave_at = L;
            return Event::kExitShop;
        }
        if (ok) {
            if (top_cursor == 0) {
                sheet_menu_cursor = 0;
                push_state(L, State::kSheetMenu, false);
                return Event::kOk;
            }
            if (top_cursor == 1) {
                if (!game::has_any_sticker(save)) {
                    enter_popup(L, State::kNoSticker, 0);
                    return Event::kOk;
                }
                if (!sticker_ready) return Event::kBlocked;
                leave_to_sticker = true;
                fade_to(L, State::kTop);
                return Event::kEnterSticker;
            }
            colour_cursor = 0;
            push_state(L, State::kColourMenu, false);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kSheetMenu:
        if (ud != 0) {
            const int n = std::clamp(sheet_menu_cursor + ud, 0, 3);
            if (n == sheet_menu_cursor) return Event::kBlocked;
            sheet_menu_cursor = n;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            pop_state(L, false);
            return Event::kCancel;
        }
        if (ok) {
            if (sheet_menu_cursor == 0) push_state(L, State::kStamp, true);
            else if (sheet_menu_cursor == 1) push_state(L, State::kSetStamp, true);
            else if (sheet_menu_cursor == 2) push_state(L, State::kInspectSheet, true);
            else push_state(L, State::kInspectBody, true);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kColourMenu:
        if (ud != 0) {
            const int n = std::clamp(colour_cursor + ud, 0, 2);
            if (n == colour_cursor) return Event::kBlocked;
            colour_cursor = n;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            pop_state(L, false);
            return Event::kCancel;
        }
        if (ok) {
            colour_kind = colour_cursor;
            if (!colour_ready) return Event::kBlocked;
            leave_to_colour = true;
            fade_to(L, State::kColourMenu);
            return Event::kEnterColour;
        }
        return Event::kNone;

    case State::kStamp: {
        // Side switch: L2 -> side 0, R2 -> side 1.
        if (pressed(pad::kL2) && side != 0) {
            side_mem[side] = SideMem{layer, category, list_entry_id(list.cursor), preset};
            side = 0;
            layer = std::clamp(side_mem[0].layer, 0, game::kSheetLayers - 1);
            const int attached = work[0].layer[layer].id;
            if (attached >= 0) {
                const int c = game::category_of(0, attached);
                category = c >= 0 ? c : 0;
                rebuild_sheet_list(L, save, false, attached, false);
            } else {
                category = std::clamp(side_mem[0].category, 0, game::category_count(layer, false) - 1);
                rebuild_sheet_list(L, save, false, -1, true);
            }
            refresh_placing(presets);
            side_opt_from = L;
            return Event::kCategory;
        }
        if (pressed(pad::kR2) && side != 1) {
            side_mem[side] = SideMem{layer, category, list_entry_id(list.cursor), preset};
            side = 1;
            layer = std::clamp(side_mem[1].layer, 0, game::kSheetLayers - 1);
            const int attached = work[1].layer[layer].id;
            if (attached >= 0) {
                const int c = game::category_of(1, attached);
                category = c >= 0 ? c : 0;
                rebuild_sheet_list(L, save, false, attached, false);
            } else {
                category = std::clamp(side_mem[1].category, 0, game::category_count(layer, false) - 1);
                rebuild_sheet_list(L, save, false, -1, true);
            }
            refresh_placing(presets);
            side_opt_from = L;
            return Event::kCategory;
        }
        // Category switch: L1 / R1 wraps 11 (layers 1..4) or 13 (layer 5).
        if (pressed(pad::kL1) || pressed(pad::kR1)) {
            const int d = pressed(pad::kR1) ? 1 : -1;
            const int ncat = game::category_count(layer, false);
            category = (category + d + ncat) % ncat;
            rebuild_sheet_list(L, save, false, -1, true);
            refresh_placing(presets);
            return Event::kCategory;
        }
        // Layer switch: LEFT / RIGHT wraps 0..4.
        if (lr != 0) {
            mem_cat[side][layer] = static_cast<int8_t>(category);
            mem_id[side][layer] = static_cast<int16_t>(list_entry_id(list.cursor));
            layer = (layer + lr + game::kSheetLayers) % game::kSheetLayers;
            const int attached = work[side].layer[layer].id;
            if (attached >= 0) {
                const int c = game::category_of(side, attached);
                category = c >= 0 ? c : 0;
                rebuild_sheet_list(L, save, false, attached, false);
            } else {
                category = std::clamp(static_cast<int>(mem_cat[side][layer]), 0, game::category_count(layer, false) - 1);
                rebuild_sheet_list(L, save, false, -1, true);
            }
            refresh_placing(presets);
            layer_scroll_from = layer_arrows_from = L;
            layer_scroll_dir = lr;
            return Event::kMove;
        }
        if (ud != 0 && list.total > 0) {
            step_cyclic(list, ud, L);
            refresh_placing(presets);
            return Event::kMove;
        }
        if (pressed(pad::kSelect)) {
            strip_cursor = first_enabled_strip(false);
            out_to(L, State::kStripMenu);
            return Event::kOk;
        }
        if (pressed(pad::kStart)) {
            bool wrote = false;
            finish_stamp_or_set(L, false, save, wrote);
            return wrote ? Event::kWrite : Event::kOk;
        }
        if (cancel) {
            enter_popup(L, State::kAskAbortStamp, 1);
            return Event::kCancel;
        }
        if (ok) {
            const int id = list_entry_id(list.cursor);
            if (id < 0) {
                game::clear_layer(work[side], layer);
                attach_from = L;
                return Event::kOk;
            }
            if (!game::colourable(side, id)) {
                work[side].layer[layer] = query_default_colour(side, id);
                attach_from = L;
                return Event::kOk;
            }
            // Colourable sheet -> open colour picker (state 9).
            backup = work[side];
            picker_id = id;
            picker_row = 0;
            const game::Sheet def = query_default_colour(side, id);
            const game::Sheet& cur = work[side].layer[layer];
            if (cur.id == id && cur.hue < game::kNoColour) {
                picker_h = cur.hue;
                picker_s = cur.sat;
                picker_v = cur.val;
            } else {
                picker_h = def.hue >= game::kNoColour ? 0 : def.hue;
                picker_s = def.sat;
                picker_v = def.val;
            }
            update_picker_preview();
            out_to(L, State::kPicker);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kSetStamp: {
        if (pressed(pad::kL2) && side != 0) {
            side_mem[side] = SideMem{layer, category, list_entry_id(list.cursor), preset};
            side = 0;
            rebuild_preset_list(L, presets, side_mem[0].preset);
            refresh_placing(presets);
            side_opt_from = L;
            return Event::kCategory;
        }
        if (pressed(pad::kR2) && side != 1) {
            side_mem[side] = SideMem{layer, category, list_entry_id(list.cursor), preset};
            side = 1;
            rebuild_preset_list(L, presets, side_mem[1].preset);
            refresh_placing(presets);
            side_opt_from = L;
            return Event::kCategory;
        }
        if (ud != 0 && list.total > 0) {
            step_cyclic(list, ud, L);
            preset = list.cursor;
            refresh_placing(presets);
            return Event::kMove;
        }
        if (pressed(pad::kSelect)) {
            strip_cursor = first_enabled_strip(true);
            out_to(L, State::kSetStripMenu);
            return Event::kOk;
        }
        if (pressed(pad::kStart)) {
            bool wrote = false;
            finish_stamp_or_set(L, true, save, wrote);
            return wrote ? Event::kWrite : Event::kOk;
        }
        if (cancel) {
            enter_popup(L, State::kAskAbortSet, 1);
            return Event::kCancel;
        }
        if (ok) {
            refresh_placing(presets);
            if (!game::side_has_sheet(work[side])) {
                game::apply_preset(work[side], placing, true);
                attach_from = L;
                return Event::kOk;
            }
            backup = work[side];
            overwrite_cursor = 0;
            game::apply_preset(work[side], placing, false);
            out_to(L, State::kOverwrite);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kInspectSheet: {
        if (pressed(pad::kL2) && side != 0) {
            side_mem[side] = SideMem{layer, category, list_entry_id(list.cursor), preset};
            side = 0;
            category = std::clamp(side_mem[0].category, 0, game::kSheetCategories - 1);
            rebuild_sheet_list(L, save, true, side_mem[0].id, false);
            refresh_placing(presets);
            side_opt_from = L;
            return Event::kCategory;
        }
        if (pressed(pad::kR2) && side != 1) {
            side_mem[side] = SideMem{layer, category, list_entry_id(list.cursor), preset};
            side = 1;
            category = std::clamp(side_mem[1].category, 0, game::kSheetCategories - 1);
            rebuild_sheet_list(L, save, true, side_mem[1].id, false);
            refresh_placing(presets);
            side_opt_from = L;
            return Event::kCategory;
        }
        if (pressed(pad::kL1) || pressed(pad::kR1)) {
            const int d = pressed(pad::kR1) ? 1 : -1;
            category = (category + d + game::kSheetCategories) % game::kSheetCategories;
            rebuild_sheet_list(L, save, true, -1, false);
            refresh_placing(presets);
            return Event::kCategory;
        }
        if (ud != 0 && list.total > 0) {
            step_cyclic(list, ud, L);
            refresh_placing(presets);
            return Event::kMove;
        }
        if (ok || cancel) {
            fade_to(L, State::kSheetMenu);
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;
    }

    case State::kInspectBody:
        if (ok || cancel) {
            fade_to(L, State::kSheetMenu);
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;

    case State::kPicker: {
        if (ud != 0) {
            const int n = std::clamp(picker_row + ud, 0, 3);
            if (n == picker_row) return Event::kBlocked;
            picker_row = n;
            blink_from = L;
            return Event::kMove;
        }
        if (lr != 0 && picker_row < 3) {
            if (picker_row == 0) {
                picker_h = (picker_h + lr + 360) % 360;
            } else if (picker_row == 1) {
                const int ns = std::clamp(picker_s + lr, 0, 255);
                if (ns == picker_s) return Event::kBlocked;
                picker_s = ns;
            } else {
                const int nv = std::clamp(picker_v + lr, 0, 255);
                if (nv == picker_v) return Event::kBlocked;
                picker_v = nv;
            }
            update_picker_preview();
            return Event::kMove;
        }
        if (cancel) {
            work[side].layer[layer] = backup.layer[layer];
            out_to(L, State::kStamp);
            return Event::kCancel;
        }
        if (ok) {
            if (picker_row == 3) {
                const game::Sheet def = query_default_colour(side, picker_id);
                picker_h = def.hue >= game::kNoColour ? 0 : def.hue;
                picker_s = def.sat;
                picker_v = def.val;
                update_picker_preview();
                return Event::kOk;
            }
            work[side].layer[layer] = game::Sheet{static_cast<uint16_t>(picker_h),
                                                  static_cast<uint8_t>(picker_s),
                                                  static_cast<uint8_t>(picker_v),
                                                  static_cast<int16_t>(picker_id)};
            attach_from = L;
            out_to(L, State::kStamp);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kStripMenu: {
        if (ud != 0) {
            strip_cursor = (strip_cursor + ud + 4) % 4;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            out_to(L, State::kStamp);
            return Event::kCancel;
        }
        if (ok) {
            if (((strip_mask() >> strip_cursor) & 1u) == 0) return Event::kBlocked;
            static constexpr State kDlg[4] = {
                State::kAskStripLayer, State::kAskStripAll, State::kAskInitLayer, State::kAskInitAll,
            };
            enter_popup(L, kDlg[strip_cursor], 1);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kSetStripMenu: {
        if (ud != 0) {
            strip_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            out_to(L, State::kSetStamp);
            return Event::kCancel;
        }
        if (ok) {
            if (((strip_mask() >> strip_cursor) & 1u) == 0) return Event::kBlocked;
            enter_popup(L, strip_cursor == 0 ? State::kSetAskStripAll : State::kSetAskInitAll, 1);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kOverwrite: {
        if (ud != 0) {
            const int n = std::clamp(overwrite_cursor + ud, 0, 1);
            if (n == overwrite_cursor) return Event::kBlocked;
            overwrite_cursor = n;
            work[side] = backup;
            game::apply_preset(work[side], placing, overwrite_cursor == 1);
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            work[side] = backup;
            out_to(L, State::kSetStamp);
            return Event::kCancel;
        }
        if (ok) {
            attach_from = L;
            out_to(L, State::kSetStamp);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case State::kViewStamp:
        if (ok) {
            enter_popup(L, State::kAskAttachStamp, 1);
            return Event::kOk;
        }
        if (cancel) {
            fade_to(L, State::kStamp);
            return Event::kCancel;
        }
        return Event::kNone;

    case State::kViewSet:
        if (ok) {
            enter_popup(L, State::kAskAttachSet, 1);
            return Event::kOk;
        }
        if (cancel) {
            fade_to(L, State::kSetStamp);
            return Event::kCancel;
        }
        return Event::kNone;

    default:
        break;
    }

    return Event::kNone;
}

}  // namespace dressup
