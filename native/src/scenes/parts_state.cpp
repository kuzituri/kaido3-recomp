#include "scenes/parts_state.h"

#include <cstring>

#include "formats/toc.h"
#include "game/part_change.h"
#include "input/pad_state.h"

namespace partslib {
namespace {

constexpr int kCatRows0[] = {1, 2, 3};
constexpr int kCatRows1[] = {5, 6, 7, 8};
constexpr int kCatRows2[] = {9, 0xC, 0xD};
constexpr int kCatRows3[] = {0xE, 0xF, 0x10, 0x14, 0x15};
constexpr int kCatRows4[] = {0x16, 0x17};
constexpr int kCatRows7Eq[] = {0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x24, 0x25};
constexpr int kCatRows7To[] = {0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26};

bool is_installed_ignored_cat(int c) {
    return c == 0x1D || c == 0x22 || c == 0x23 || c == 0x26;
}

bool has_non_level0(const game::PartList& parts, const std::vector<int>& ids, const uint8_t* rec, int cat) {
    for (int id : ids) {
        const game::Part p = parts.part(id);
        if (p.level == 0) continue;
        if (is_installed_ignored_cat(cat) && rec && parts.installed(rec, p)) continue;
        return true;
    }
    return false;
}

}  // namespace

bool load_data(const IFileSource& game, const saveio::SaveData& save, PartsData& out, std::string& err) {
    out = PartsData{};
    if (!save.usable()) {
        err = "parts: save is not usable";
        return false;
    }
    if (!out.parts.load(game, err)) return false;
    BuildToc toc;
    if (!toc.load(game, err) || !toc.read_entry(game, cardb::kCarDbToc, out.db, err)) {
        err = "parts: car DB: " + err;
        return false;
    }
    out.game = &game;
    out.valid = true;
    return true;
}

bool Parts::is_dialog(Page p) {
    switch (p) {
    case Page::kCannotFit:
    case Page::kEquipConfirm:
    case Page::kEquipDone:
    case Page::kEquipConfirm2:
    case Page::kEquipDone2:
    case Page::kTurboTooLow:
    case Page::kScrapPopup:
    case Page::kScrapDone:
    case Page::kTakeOffEmpty:
    case Page::kTakeOffWarn:
    case Page::kTakeOffConfirm:
    case Page::kTakeOffDone:
        return true;
    default:
        return false;
    }
}

bool Parts::is_ok_only_dialog(Page p) {
    switch (p) {
    case Page::kCannotFit:
    case Page::kEquipDone:
    case Page::kEquipDone2:
    case Page::kTurboTooLow:
    case Page::kScrapDone:
    case Page::kTakeOffEmpty:
    case Page::kTakeOffWarn:
    case Page::kTakeOffDone:
        return true;
    default:
        return false;
    }
}

bool Parts::is_list_page(Page p) {
    switch (p) {
    case Page::kPartList:
    case Page::kOptionList:
    case Page::kInstallPoint:
    case Page::kColorList:
    case Page::kWheelSide:
    case Page::kWheelList:
    case Page::kWheelOffset:
    case Page::kMufflerList:
    case Page::kMufflerTip:
        return true;
    default:
        return false;
    }
}

int Parts::cat_row_count(int entry_mode, int cat_idx) {
    switch (cat_idx) {
    case 0: return 3;
    case 1: return 4;
    case 2: return 3;
    case 3: return 5;
    case 4: return 2;
    case 5: return 3;
    case 6: return entry_mode == 2 ? 3 : 0;
    case 7: return entry_mode == 2 ? 10 : 8;
    default: return 0;
    }
}

int Parts::row_to_cat(int entry_mode, int cat_idx, int r) {
    if (r < 0) return 0;
    switch (cat_idx) {
    case 0: return r < 3 ? kCatRows0[r] : 1;
    case 1: return r < 4 ? kCatRows1[r] : 5;
    case 2: return r < 3 ? kCatRows2[r] : 9;
    case 3: return r < 5 ? kCatRows3[r] : 0xE;
    case 4: return r < 2 ? kCatRows4[r] : 0x16;
    case 5: return game::PartList::kTyre;
    case 6: return game::PartList::kWheel;
    case 7:
        if (entry_mode == 2) return r < 10 ? kCatRows7To[r] : 0x1D;
        return r < 8 ? kCatRows7Eq[r] : 0x1D;
    default: return 0;
    }
}

int Parts::kind_cat_of_row(int entry_mode, int cat_idx, int r) {
    return row_to_cat(entry_mode, cat_idx, r);
}

bool Parts::uses_19570(int cat_idx, int row_cat) {
    return cat_idx == 0 || (cat_idx == 1 && row_cat >= 6 && row_cat <= 8);
}

bool Parts::is_3d_preview_cat(int cat_idx, int row_cat) {
    return cat_idx == 7 || row_cat == 0x15 || row_cat == 9 || row_cat == game::PartList::kWheel;
}

int Parts::active_part_cat() const {
    return row_to_cat(entry, cat, row);
}

uint32_t Parts::confirm_part_cat() const {
    if (selected_part >= 0) return static_cast<uint32_t>(selected_part);
    return 0;
}

uint32_t Parts::cat_mask(const PartsData& data) const {
    uint32_t m = entry == 2 ? 0x1FFu : 0xFFu;
    const uint8_t* db = data.db_rec(car_id());
    if (!game::has_turbo(db, rec.data())) m &= ~2u;
    return m;
}

uint32_t Parts::row_mask(int cat_idx, const saveio::SaveData* save, const PartsData& data) const {
    if (!data.valid) return 0;
    const int n = cat_row_count(entry, cat_idx);
    uint32_t m = 0;
    if (entry == 2) {
        if (cat_idx == 5) {
            const bool f = rec[0x2A] != 0, r = rec[0x2E] != 0;
            if (f || r) m |= 1u;
            if (f) m |= 2u;
            if (r) m |= 4u;
            return m;
        }
        if (cat_idx == 6) {
            const bool f = rec[0x2B] != 0, r = rec[0x2F] != 0;
            if (f || r) m |= 1u;
            if (f) m |= 2u;
            if (r) m |= 4u;
            return m;
        }
        for (int i = 0; i < n; ++i) {
            const int c = row_to_cat(entry, cat_idx, i);
            const int id = game::installed_id(data.parts, rec.data(), c);
            if (id >= 0 && data.parts.part(id).level != 0) m |= (1u << i);
        }
        return m;
    }
    // EQUIPMENT
    if (cat_idx == 6) return 0;
    if (cat_idx == 5 && save && save->usable()) {
        for (int s = 0; s < 3; ++s) {
            if (!game::candidates_side(data.parts, *save, rec.data(), game::PartList::kTyre, s).empty()) {
                m |= (1u << s);
            }
        }
        return m;
    }
    if (!save || !save->usable()) return 0;
    for (int i = 0; i < n; ++i) {
        const int c = row_to_cat(entry, cat_idx, i);
        const auto ids = game::candidates(data.parts, *save, rec.data(), c);
        if (has_non_level0(data.parts, ids, rec.data(), c)) m |= (1u << i);
    }
    return m;
}

int64_t Parts::icon_page_len(const PartsData& data) const {
    const int ci = std::clamp(cat, 0, 8);
    if (entry == 2) {
        const int64_t base = std::max(data.len.to_title_in, data.len.to_icons_in);
        if (ci == 8) return base;
        return std::max(base, data.len.to_page_in[ci]);
    }
    const int64_t base = std::max(data.len.equip_title_in, data.len.equip_icons_in);
    return std::max(base, data.len.page_in[ci]);
}

int64_t Parts::row_text_len(const PartsData& data) const {
    const int ci = std::clamp(cat, 0, 8);
    if (entry == 2) return data.len.to_page_in[ci];
    return data.len.page_in[ci];
}

int64_t Parts::length_in(Page p, const PartsData& data) const {
    switch (p) {
    case Page::kEquipIcons:
    case Page::kTakeOffIcons:
        if (icon_move_from >= 0 && page_from == icon_move_from) {
            const int ci = std::clamp(cat, 0, 8);
            if (entry == 2) return ci == 8 ? 1 : data.len.to_page_in[ci];
            return data.len.page_in[ci];
        }
        return icon_page_len(data);
    case Page::kEquipRows:
    case Page::kTakeOffRows:
        if (back_from == page_from) return icon_page_len(data);   // back from a list
        if (r1_from >= 0 && (cat == 0 || cat == 1) && entry == 0) {
            return data.len.r1_help_in[cat];
        }
        return 0;
    case Page::kHelp:
        return data.len.help_in[cat == 1 ? 1 : 0];
    case Page::kPartList: {
        const int rc = active_part_cat();
        if (uses_19570(cat, rc)) return data.len.list_19570_in;
        if (rc == 0x24) return data.len.list_19361_in;
        return data.len.list_19367_in;
    }
    case Page::kOptionList:
        return active_part_cat() == 0x24 ? data.len.list_19361_in : data.len.list_19367_in;
    case Page::kInstallPoint:
        return data.len.list_19361_in;
    case Page::kColorList:
        return active_part_cat() == 0x24 ? data.len.list_19361_in : data.len.list_19367_in;
    case Page::kDressPreview:
        return 20;
    case Page::kWheelSide:
    case Page::kWheelOffset:
        return data.len.list_19372_in;
    case Page::kWheelList:
        return data.len.list_19359_in;
    case Page::kMufflerList:
    case Page::kMufflerTip:
        return data.len.list_19367_in;
    case Page::kScrapList:
        return std::max(data.len.scrap_frame_in, data.len.scrap_rows_in);
    case Page::kScrapPopup:
        return data.len.scrap_popup_in;
    case Page::kEquipConfirm:
    case Page::kEquipConfirm2:
    case Page::kTakeOffConfirm:
        return data.len.ask_in;
    default:
        return is_ok_only_dialog(p) ? data.len.notice_in : 20;
    }
}

int64_t Parts::length_out(Page p, const PartsData& data) const {
    switch (p) {
    case Page::kHelp:
        return data.len.help_out[cat == 1 ? 1 : 0];
    case Page::kPartList: {
        const int rc = active_part_cat();
        if (uses_19570(cat, rc)) return data.len.list_19570_out;
        if (rc == 0x24) return data.len.list_19361_out;
        return data.len.list_19367_out;
    }
    case Page::kOptionList:
        return active_part_cat() == 0x24 ? data.len.list_19361_out : data.len.list_19367_out;
    case Page::kInstallPoint:
        return data.len.list_19361_out;
    case Page::kColorList:
        return active_part_cat() == 0x24 ? data.len.list_19361_out : data.len.list_19367_out;
    case Page::kWheelSide:
    case Page::kWheelOffset:
        return data.len.list_19372_out;
    case Page::kWheelList:
        return data.len.list_19359_out;
    case Page::kMufflerList:
    case Page::kMufflerTip:
        return data.len.list_19367_out;
    case Page::kScrapPopup:
        return data.len.scrap_popup_out;
    case Page::kEquipConfirm:
    case Page::kEquipConfirm2:
    case Page::kTakeOffConfirm:
        return data.len.ask_out;
    default:
        return is_ok_only_dialog(p) ? data.len.notice_out : 18;
    }
}

int64_t Parts::steady_from(const PartsData& data) const {
    if (is_dialog(page)) return dlg_from + length_in(page, data);
    if (page == Page::kHelp) return help_enter_from + length_in(page, data);
    return page_from + length_in(page, data);
}

bool Parts::dialog_steady(int64_t L, const PartsData& data) const {
    return is_dialog(page) && dlg_out < 0 && L >= dlg_from + length_in(page, data);
}

bool Parts::list_scrolling(int64_t L, const PartsData& data) const {
    if (list_scroll_from < 0) return false;
    const int rc = active_part_cat();
    const int64_t slen = page == Page::kWheelList ? data.len.list_19359_scroll
                       : uses_19570(cat, rc) ? data.len.list_19570_scroll
                       : data.len.list_19367_scroll;
    return L >= list_scroll_from && L < list_scroll_from + slen;
}

bool Parts::dress_scrolling(int64_t L, const PartsData& data) const {
    return row_scroll_from >= 0 && L >= row_scroll_from && L < row_scroll_from + data.len.dress_scroll;
}

bool Parts::help_turning(int64_t L, const PartsData& data) const {
    return help_turn_from >= 0 && L >= help_turn_from && L < help_turn_from + data.len.help_turn;
}

bool Parts::steady(int64_t L, const PartsData& data) const {
    if (page_out >= 0 || dlg_out >= 0 || fade_out_at >= 0 || help_out_from >= 0) return false;
    if (is_dialog(page)) return dialog_steady(L, data);
    if (page == Page::kHelp) {
        if (help_turning(L, data)) return false;
        return L >= help_enter_from + length_in(page, data);
    }
    if (page == Page::kScrapList && scrap_list.scrolled(L) >= 0) return false;
    if (list_scrolling(L, data)) return false;
    if (dress_scrolling(L, data)) return false;
    return L > steady_from(data);   // the keys count one label after the texts
}

uint32_t Parts::help_bar_msg() const {
    if (page == Page::kHelp) return 0x32Eu;
    if (page == Page::kCannotFit || page == Page::kDressPreview ||
        page == Page::kEquipConfirm || page == Page::kEquipConfirm2 ||
        page == Page::kTakeOffWarn || page == Page::kTakeOffConfirm) {
        return 0x32Eu;
    }
    if (is_dialog(page)) return 0;
    switch (page) {
    case Page::kEquipIcons: return 0xDE5u + static_cast<uint32_t>(std::clamp(cat, 0, 7));
    case Page::kEquipRows:
        if (cat == 5) return 0xDEFu + static_cast<uint32_t>(std::clamp(row, 0, 2));
        return 0xDEDu;
    case Page::kPartList:
        return active_part_cat() == 0x24 ? 0xE01u : 0xDF6u;
    case Page::kOptionList: {
        const int rc = active_part_cat();
        if (cat == 5) return 0xE01u;
        if (rc == 0x24) return 0xDFDu;
        if (rc == 0x1E || rc == 0x1F) return 0xDFFu;
        return 0xE01u;
    }
    case Page::kInstallPoint:
        return 0xDFCu;
    case Page::kColorList: {
        const int rc = active_part_cat();
        if (rc == 0x15) return 0xDFBu;
        if (rc == 0x25) return 0xE02u;
        if (rc == 0x24) return 0xDFEu;
        if (rc == 0x20) return 0xE00u;
        return 0xE01u;
    }
    case Page::kWheelSide: return 0xDF7u;
    case Page::kWheelList: return 0xDF8u;
    case Page::kWheelOffset: return 0xDF9u;
    case Page::kMufflerList: return 0xDF6u;
    case Page::kMufflerTip: return 0xDFAu;
    case Page::kScrapList: return 0xE08u;
    case Page::kTakeOffIcons: return cat == 8 ? 0xE11u : 0xE0Bu;
    case Page::kTakeOffRows: return 0xE0Bu;
    default: return 0;
    }
}

int Parts::current_hovered_id() const {
    if (page == Page::kDressPreview || page == Page::kEquipConfirm || page == Page::kEquipDone ||
        page == Page::kEquipConfirm2 || page == Page::kEquipDone2 || page == Page::kTurboTooLow) {
        return selected_part;
    }
    if (!list_ids.empty() && list_cursor >= 0 && list_cursor < static_cast<int>(list_ids.size())) {
        return list_ids[static_cast<size_t>(list_cursor)];
    }
    return selected_part;
}

int Parts::current_option_count() const {
    const int rc = active_part_cat();
    if (page == Page::kMufflerTip) return 9;
    if (page == Page::kInstallPoint) return 2;
    if (page == Page::kWheelSide) return 3;
    if (page == Page::kWheelOffset) return std::clamp(wheel_offset_max, 1, 3);
    if (page == Page::kOptionList) {
        if (cat == 5) return 4;   // 4 tyre types
        if (rc == 0x24) return 4; // stay type
        if (rc == 0x21) return 3;
        return static_cast<int>(list_ids.size());
    }
    if (page == Page::kColorList) {
        if (rc == 0x24) return 3; // end plate
        if (rc == 0x25) return 3; // yellow, blue, white
        if (rc == 0x15) return 4; // black, red, gold, water blue
        return static_cast<int>(list_ids.size());
    }
    return static_cast<int>(list_ids.size());
}

int Parts::current_option_fitted() const {
    const int rc = active_part_cat();
    if (page == Page::kMufflerTip) return rec[0x1C] + 3 * rec[0x1D];
    if (page == Page::kInstallPoint) return rec[0x3A];
    if (page == Page::kOptionList && rc == 0x24) return rec[0x3B];
    if (page == Page::kColorList && rc == 0x24) return rec[0x3C];
    if (page == Page::kColorList && rc == 0x25) return rec[0x3E];
    if (page == Page::kOptionList && rc == 0x21) return rec[0x36];
    if (page == Page::kColorList && rc == 0x15) return rec[0x26];
    if (page == Page::kWheelOffset) return side == 2 ? rec[0x30] : rec[0x2C];
    return -1;
}

game::Fit Parts::build_fit() const {
    game::Fit f;
    f.part = std::max(0, selected_part);
    const int rc = active_part_cat();
    if (cat == 5 || cat == 6) {
        f.side = side;
        if (cat == 6) f.option[0] = opt_cursor[0];
    } else if (rc == 9) {
        f.option[0] = opt_cursor[0];
    } else if (rc == 0x24) {
        f.option[0] = opt_cursor[0]; // stay
        f.option[1] = opt_cursor[1]; // point
        f.option[2] = opt_cursor[2]; // plate
    } else if (rc == 0x15 || rc == 0x21 || rc == 0x25) {
        f.option[0] = opt_cursor[0];
    }
    return f;
}

void Parts::refresh_masks(const saveio::SaveData* save, const PartsData& data) {
    cats_enabled = cat_mask(data);
    rows_enabled = row_mask(cat, save, data);
}

void Parts::rebuild_spares(const saveio::SaveData* save, const PartsData& data, bool keep_pos) {
    const int prev_cursor = scrap_list.cursor;
    const int prev_line = scrap_list.line;
    spares.clear();
    if (data.valid && save && save->usable()) {
        spares = data.parts.spares(*save, rec.data());
    }
    const int n = static_cast<int>(spares.size());
    scrap_list.total = n;
    scrap_list.lines = kScrapLines;
    scrap_list.scroll = -1;
    if (keep_pos && n > 0) {
        scrap_list.cursor = std::clamp(prev_cursor, 0, n - 1);
        scrap_list.line = std::clamp(prev_line, 0, std::min(kScrapLines, n) - 1);
    } else {
        scrap_list.cursor = 0;
        scrap_list.line = 0;
    }
    scrap_list.open(n, kScrapLines, page_from + data.len.scrap_frame_in);
}

void Parts::reset_list_cursors() {
    list_cursor = 0;
    list_top = 0;
    list_prev_top = 0;
    list_scroll_dir = 0;
    list_scroll_from = -1;
    opt_cursor[0] = opt_cursor[1] = opt_cursor[2] = 0;
    opt_top[0] = opt_top[1] = opt_top[2] = 0;
    selected_part = -1;
}

void Parts::prepare_page(Page p, const saveio::SaveData* save, const PartsData& data, bool keep_cursors) {
    if (!keep_cursors) {
        list_scroll_from = -1;
        list_scroll_dir = 0;
    }
    if (!data.valid || !save || !save->usable()) return;

    if (p == Page::kEquipIcons || p == Page::kTakeOffIcons) {
        refresh_masks(save, data);
        if ((cats_enabled & (1u << cat)) == 0) {
            for (int i = 0; i < (entry == 2 ? 9 : 8); ++i) {
                if ((cats_enabled & (1u << i)) != 0) { cat = i; break; }
            }
        }
        return;
    }
    if (p == Page::kEquipRows || p == Page::kTakeOffRows) {
        refresh_masks(save, data);
        const int n = cat_row_count(entry, cat);
        if (n > 0) row = std::clamp(row, 0, n - 1);
        if (cat == 7) {
            row_top = std::clamp(row_top, 0, std::max(0, n - kDressVisible));
            if (row < row_top) row_top = row;
            if (row >= row_top + kDressVisible) row_top = row - kDressVisible + 1;
        } else {
            row_top = 0;
        }
        return;
    }
    if (p == Page::kScrapList) {
        rebuild_spares(save, data, keep_cursors);
        return;
    }

    const int rc = active_part_cat();
    if (p == Page::kPartList) {
        if (cat == 5) {
            // Tyre levels for chosen tyre_type (0..3 -> cat 0x19 + tyre_type)
            const auto all = game::candidates_side(data.parts, *save, rec.data(), game::PartList::kTyre, side);
            list_ids.clear();
            for (int id : all) {
                if (data.parts.part(id).type == tyre_type) list_ids.push_back(id);
            }
        } else {
            list_ids = game::candidates(data.parts, *save, rec.data(), rc);
        }
        if (!keep_cursors) { list_cursor = 0; list_top = 0; }
        list_cursor = std::clamp(list_cursor, 0, std::max(0, static_cast<int>(list_ids.size()) - 1));
        list_top = std::clamp(list_top, 0, std::max(0, static_cast<int>(list_ids.size()) - kListVisible));
    } else if (p == Page::kOptionList) {
        if (cat == 5) {
            // Tyre types 0..3
            const auto all = game::candidates_side(data.parts, *save, rec.data(), game::PartList::kTyre, side);
            tyre_type_mask = 0;
            for (int id : all) {
                const int t = data.parts.part(id).type;
                if (t >= 0 && t < 4) tyre_type_mask |= (1u << t);
            }
            list_ids.clear();
            if (!keep_cursors) { list_cursor = 0; list_top = 0; }
        } else if (rc == 0x24 || rc == 0x21) {
            // GT wing stay type (4 choices) / cat 0x21 (3 choices)
            if (rc == 0x21) {
                const auto ids = game::candidates(data.parts, *save, rec.data(), rc);
                if (!ids.empty()) selected_part = ids[0];
            }
            if (!keep_cursors) { opt_cursor[0] = 0; opt_top[0] = 0; }
        } else {
            list_ids = game::candidates(data.parts, *save, rec.data(), rc);
            if (!keep_cursors) { list_cursor = 0; list_top = 0; }
        }
    } else if (p == Page::kInstallPoint) {
        if (!keep_cursors) { opt_cursor[1] = 0; opt_top[1] = 0; }
    } else if (p == Page::kColorList) {
        if (rc == 0x24) {
            if (!keep_cursors) { opt_cursor[2] = 0; opt_top[2] = 0; }
        } else if (rc == 0x15 || rc == 0x25) {
            if (!keep_cursors) { opt_cursor[0] = 0; opt_top[0] = 0; }
        } else {
            list_ids = game::candidates(data.parts, *save, rec.data(), rc);
            if (!keep_cursors) { list_cursor = 0; list_top = 0; }
        }
    } else if (p == Page::kDressPreview) {
        const auto ids = game::candidates(data.parts, *save, rec.data(), rc);
        selected_part = ids.empty() ? -1 : ids[0];
    } else if (p == Page::kMufflerList) {
        list_ids = game::candidates(data.parts, *save, rec.data(), game::PartList::kMuffler);
        if (!keep_cursors) { list_cursor = 0; list_top = 0; }
    } else if (p == Page::kMufflerTip) {
        if (!keep_cursors) { opt_cursor[0] = 0; opt_top[0] = 0; }
    } else if (p == Page::kWheelSide) {
        if (!keep_cursors) { side = 0; preview_view = 0; }
    } else if (p == Page::kWheelList) {
        list_ids = game::candidates_side(data.parts, *save, rec.data(), game::PartList::kWheel, side);
        if (!keep_cursors) { list_cursor = 0; list_top = 0; }
    } else if (p == Page::kWheelOffset) {
        wheel_offset_max = 3; // tyre offset clamp (FUN_00185E90 +0x50) not read here
        if (!keep_cursors) { opt_cursor[0] = 0; opt_top[0] = 0; }
    }
}

void Parts::open(int64_t from, int entry_mode, const saveio::SaveData* save, const PartsData& data) {
    *this = Parts{};
    first = back_from = page_from = from;
    entry = entry_mode;
    if (save && save->usable()) {
        if (const uint8_t* r = save->car_record()) std::memcpy(rec.data(), r, rec.size());
    }
    if (entry == 0) page = Page::kEquipIcons;
    else if (entry == 1) page = Page::kScrapList;
    else page = Page::kTakeOffIcons;
    under = next = prev = page;
    prepare_page(page, save, data, false);
    blink_from = arrow_from = steady_from(data);
}

void Parts::fade_to(int64_t L, Page to) {
    fade_out_at = L;
    fade_in_at = L + inner_fade_delay();
    fade_target = to;
    fade_is_push = false;
}

void Parts::push_page(int64_t L, Page to, bool fade) {
    stack.push_back(StackEntry{page, fade});
    if (fade) {
        fade_to(L, to);
        fade_is_push = true;
    } else {
        out_to(L, to);
    }
}

void Parts::pop_page(int64_t L, bool fallback_leave) {
    if (stack.empty()) {
        if (fallback_leave) leave = L;
        return;
    }
    const StackEntry top = stack.back();
    stack.pop_back();
    if (top.fade) {
        fade_to(L, top.page);
    } else {
        out_to(L, top.page);
    }
}

void Parts::out_to(int64_t L, Page to) {
    prev = page;
    next = to;
    page_out = L;
}

void Parts::open_dialog(int64_t L, Page dlg, int preset_ask) {
    under = page;
    page = dlg;
    dlg_from = L;
    dlg_out = -1;
    ask = preset_ask;
    blink_from = dlg == Page::kEquipConfirm || dlg == Page::kEquipConfirm2 || dlg == Page::kTakeOffConfirm ? L + 24 + kLightDelay : L;
}

void Parts::close_dialog(int64_t L, Page back_to) {
    next = back_to;
    dlg_out = L;
}

void Parts::commit_fit(saveio::SaveData* save, const PartsData& data) {
    if (!save || !save->usable() || !data.valid || selected_part < 0) return;
    game::fit_part(data.parts, *save, rec.data(), build_fit());
    for (size_t i = 0; i < rec.size(); ++i) save->set_car_byte(i, rec[i]);
    ++written;
}

void Parts::commit_take_off(saveio::SaveData* save, const PartsData& data) {
    if (!save || !save->usable() || !data.valid) return;
    if (take_off_all_flag) {
        game::take_off_all(data.parts, *save, rec.data());
    } else {
        game::take_off(data.parts, *save, rec.data(), take_off_cat, side);
    }
    for (size_t i = 0; i < rec.size(); ++i) save->set_car_byte(i, rec[i]);
    ++written;
}

void Parts::step_list(int64_t L, int ud, int count, int vis, int& cur, int& top) {
    if (count <= 0) return;
    const int ncur = std::clamp(cur + ud, 0, count - 1);
    if (ncur == cur) return;
    const int old_top = top;
    cur = ncur;
    if (cur < top) top = cur;
    if (cur >= top + vis) top = cur - vis + 1;
    if (top != old_top) {
        list_prev_top = old_top;
        list_scroll_dir = top > old_top ? 1 : -1;
        list_scroll_from = L;
        arrow_from = L;
    }
    blink_from = L;
}

void Parts::update(int64_t L, const saveio::SaveData* save, const PartsData& data) {
    if (fade_out_at >= 0 && L >= fade_in_at) {
        const int64_t at = fade_in_at;
        fade_out_at = -1;
        fade_in_at = -1;
        const Page was = page;
        prev = page;
        page = fade_target;
        under = page;
        page_from = at;
        page_out = -1;
        dlg_out = -1;
        back_from = at;
        icon_move_from = -1;
        r1_from = -1;
        if (was == Page::kEquipIcons || was == Page::kEquipRows || was == Page::kTakeOffIcons || was == Page::kTakeOffRows) {
            if (is_list_page(page) || page == Page::kDressPreview) reset_list_cursors();
        }
        if (page == Page::kEquipIcons || page == Page::kEquipRows || page == Page::kTakeOffIcons || page == Page::kTakeOffRows) {
            reset_list_cursors();
        }
        prepare_page(page, save, data, page == Page::kScrapList);
        blink_from = arrow_from = steady_from(data);
        if (page == Page::kEquipRows || page == Page::kTakeOffRows) {
            if (page == Page::kEquipRows && (cat == 0 || cat == 1)) r1_from = at - 1000;   // the help label stands
            blink_from += kLightDelay;
        }
        return;
    }

    if (page == Page::kHelp && help_out_from >= 0 && L >= help_out_from + length_out(Page::kHelp, data)) {
        help_out_from = -1;
        page = Page::kEquipRows;
        from_help = true;
        r1_from = L - 1000;   // the label stands
        blink_from = L + kLightDelay;
        return;
    }

    if (page_out >= 0 && L >= page_out + length_out(page, data)) {
        const Page was = page;
        prev = was;
        page = next;
        page_out = -1;
        page_from = L;
        list_scroll_from = -1;
        if (was == Page::kEquipIcons || was == Page::kEquipRows || was == Page::kTakeOffIcons || was == Page::kTakeOffRows) {
            if (is_list_page(page)) reset_list_cursors();
        }
        prepare_page(page, save, data, false);
        blink_from = arrow_from = steady_from(data);
        return;
    }

    if (dlg_out >= 0 && L > dlg_out + length_out(page, data)) {
        scrap_list.blink = dlg_out;
        dlg_out = -1;
        page = next;
        if (is_dialog(page)) {
            dlg_from = L;
            blink_from = L + length_in(page, data);
            arrow_from = blink_from;
        } else {
            blink_from = L;
            arrow_from = L;
        }
    }
}

Parts::Event Parts::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const PartsData& data) {
    if (leave >= 0 || fade_out_at >= 0 || page_out >= 0 || dlg_out >= 0 || help_out_from >= 0) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    // On icon pages, LEFT/RIGHT still work during the page replay animation (FUN_0029C7F0).
    if ((page == Page::kEquipIcons || page == Page::kTakeOffIcons) && lr != 0) {
        const int count = page == Page::kTakeOffIcons ? 9 : 8;
        const uint32_t mask = cat_mask(data);
        int nc = cat;
        for (int i = 0; i < count; ++i) {
            nc = (nc + lr + count) % count;
            if ((mask & (1u << nc)) != 0) break;
        }
        if (nc == cat) return Event::kBlocked;
        cat = nc;
        row = 0;
        row_top = 0;
        icon_move_from = L;
        page_from = L;
        blink_from = L;
        refresh_masks(save, data);
        return Event::kMove;
    }

    if (!steady(L, data)) return Event::kNone;

    // ------------------------------------------------------------------ EQUIPMENT / TAKE OFF icons
    if (page == Page::kEquipIcons || page == Page::kTakeOffIcons) {
        if (cancel) {
            leave = L;
            return Event::kLeave;
        }
        if (ok) {
            if (page == Page::kEquipIcons && cat == 6) {
                side = 0;
                push_page(L, Page::kWheelSide, true);
                return Event::kOk;
            }
            if (page == Page::kTakeOffIcons && cat == 8) {
                take_off_all_flag = true;
                take_off_cat = 0;
                take_off_count = game::removable_parts_count(data.parts, rec.data());
                open_dialog(L, Page::kTakeOffConfirm, 0);
                return Event::kOk;
            }
            row = 0;
            row_top = 0;
            row_scroll_from = -1;
            refresh_masks(save, data);
            from_help = false;
            r1_from = (page == Page::kEquipIcons && (cat == 0 || cat == 1)) ? L : -1;
            prev = page;
            page = page == Page::kEquipIcons ? Page::kEquipRows : Page::kTakeOffRows;
            blink_from = r1_from >= 0 ? L + data.len.r1_help_in[cat] + kLightDelay : L;
            arrow_from = L;
            return Event::kOk;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ EQUIPMENT / TAKE OFF rows
    if (page == Page::kEquipRows || page == Page::kTakeOffRows) {
        const int n = cat_row_count(entry, cat);
        if (cancel) {
            r1_from = -1;
            from_help = false;
            row_scroll_from = -1;
            prev = page;
            page = page == Page::kEquipRows ? Page::kEquipIcons : Page::kTakeOffIcons;
            blink_from = L;
            reset_list_cursors();
            return Event::kCancel;
        }
        if (page == Page::kEquipRows && pressed(pad::kR1) && (cat == 0 || cat == 1)) {
            help_page = 0;
            help_prev = 0;
            help_turn_from = -1;
            help_out_from = -1;
            help_enter_from = L;
            prev = page;
            page = Page::kHelp;
            return Event::kOk;
        }
        if (ud != 0 && n > 0) {
            const int nr = std::clamp(row + ud, 0, n - 1);
            if (nr == row) return Event::kBlocked;
            row = nr;
            if (cat == 7) {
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
            if ((rows_enabled & (1u << row)) == 0) return Event::kBlocked;
            const int rc = active_part_cat();
            if (page == Page::kTakeOffRows) {
                take_off_all_flag = false;
                take_off_cat = rc;
                if (cat == 5 || cat == 6) side = row;
                else side = 0;
                take_off_count = game::step_remove_count(data.parts, rec.data(), take_off_cat, side);
                if (rc == 0x23 || rc == 0x26) {
                    open_dialog(L, Page::kTakeOffWarn, 0);
                } else {
                    open_dialog(L, Page::kTakeOffConfirm, 0);
                }
                return Event::kOk;
            }
            // EQUIPMENT
            if (!game::can_fit_cat(data.db_rec(car_id()), rec.data(), rc)) {
                cannot_fit_cat = rc;
                open_dialog(L, Page::kCannotFit, 0);
                return Event::kOk;
            }
            reset_list_cursors();
            if (cat == 5) {
                side = row;
                push_page(L, Page::kOptionList, true);
            } else if (cat == 2 && row == 0) {
                push_page(L, Page::kMufflerList, true);
            } else if (cat == 7) {
                if (rc == 0x1D || rc == 0x22 || rc == 0x23 || rc == 0x26) push_page(L, Page::kDressPreview, true);
                else if (rc == 0x24) push_page(L, Page::kPartList, true);
                else if (rc == 0x20) push_page(L, Page::kColorList, true);
                else push_page(L, Page::kOptionList, true);
            } else {
                push_page(L, Page::kPartList, true);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ R1 help overlay (page 3)
    if (page == Page::kHelp) {
        if (cancel) return Event::kBlocked;
        if (ok) {
            const int pages = cat == 1 ? 7 : 9;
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

    // ------------------------------------------------------------------ Part list (state 6)
    if (page == Page::kPartList) {
        if (cancel) {
            pop_page(L, false);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int before = list_cursor;
            step_list(L, ud, static_cast<int>(list_ids.size()), kListVisible, list_cursor, list_top);
            return list_cursor != before ? Event::kMove : Event::kBlocked;
        }
        if (ok && !list_ids.empty()) {
            const int id = list_ids[static_cast<size_t>(list_cursor)];
            const game::Part p = data.parts.part(id);
            const int rc = active_part_cat();
            selected_part = id;
            if (rc == 0x15 && p.level != 0) {
                const uint8_t* db = data.db_rec(car_id());
                if (db && (db[0x114] != 0 || db[0x124] != 0)) {
                    push_page(L, Page::kColorList, false);
                    return Event::kOk;
                }
            }
            if (rc == 0x24) {
                push_page(L, Page::kInstallPoint, false);
                return Event::kOk;
            }
            if (rc >= 6 && rc <= 8 && p.level > rec[0x12]) {
                open_dialog(L, Page::kTurboTooLow, 0);
                return Event::kOk;
            }
            open_dialog(L, Page::kEquipConfirm, 0);
            return Event::kOk;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ Option list (state 7)
    if (page == Page::kOptionList) {
        if (cancel) {
            pop_page(L, false);
            return Event::kCancel;
        }
        const int rc = active_part_cat();
        if (cat == 5) {
            if (ud != 0) {
                const int nc = std::clamp(list_cursor + ud, 0, 3);
                if (nc == list_cursor) return Event::kBlocked;
                list_cursor = nc;
                blink_from = L;
                return Event::kMove;
            }
            if (ok) {
                if ((tyre_type_mask & (1u << list_cursor)) == 0) return Event::kBlocked;
                tyre_type = list_cursor;
                push_page(L, Page::kPartList, false);
                return Event::kOk;
            }
            return Event::kNone;
        }
        const int cnt = current_option_count();
        int& cur = (rc == 0x24 || rc == 0x21) ? opt_cursor[0] : list_cursor;
        int& top = (rc == 0x24 || rc == 0x21) ? opt_top[0] : list_top;
        if (ud != 0) {
            const int before = cur;
            step_list(L, ud, cnt, kListVisible, cur, top);
            return cur != before ? Event::kMove : Event::kBlocked;
        }
        if (ok) {
            if (rc == 0x24) {
                push_page(L, Page::kColorList, false);
                return Event::kOk;
            }
            if (rc == 0x25 && !list_ids.empty()) {
                selected_part = list_ids[static_cast<size_t>(list_cursor)];
                if (data.parts.part(selected_part).level != 0) {
                    push_page(L, Page::kColorList, false);
                    return Event::kOk;
                }
            } else if (!list_ids.empty()) {
                selected_part = list_ids[static_cast<size_t>(list_cursor)];
            }
            open_dialog(L, Page::kEquipConfirm, 0);
            return Event::kOk;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ GT wing install point (state 8)
    if (page == Page::kInstallPoint) {
        if (cancel) {
            pop_page(L, false);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int before = opt_cursor[1];
            step_list(L, ud, 2, 4, opt_cursor[1], opt_top[1]);
            return opt_cursor[1] != before ? Event::kMove : Event::kBlocked;
        }
        if (ok) {
            push_page(L, Page::kOptionList, false);
            return Event::kOk;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ Color / end plate / cat 0x20 (state 9)
    if (page == Page::kColorList) {
        if (cancel) {
            pop_page(L, false);
            return Event::kCancel;
        }
        const int rc = active_part_cat();
        const int cnt = current_option_count();
        int& cur = rc == 0x24 ? opt_cursor[2] : (rc == 0x15 || rc == 0x25) ? opt_cursor[0] : list_cursor;
        int& top = rc == 0x24 ? opt_top[2] : (rc == 0x15 || rc == 0x25) ? opt_top[0] : list_top;
        if (ud != 0) {
            const int before = cur;
            step_list(L, ud, cnt, kListVisible, cur, top);
            return cur != before ? Event::kMove : Event::kBlocked;
        }
        if (ok) {
            if (rc == 0x20 && !list_ids.empty()) selected_part = list_ids[static_cast<size_t>(list_cursor)];
            open_dialog(L, Page::kEquipConfirm, 0);
            return Event::kOk;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ Dress-up 3D preview (state 0xA)
    if (page == Page::kDressPreview) {
        if (cancel) {
            pop_page(L, false);
            return Event::kCancel;
        }
        if (ok) {
            open_dialog(L, Page::kEquipConfirm, 0);
            return Event::kOk;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ Wheels: side (0xD), list (0xE), offset (0xF)
    if (page == Page::kWheelSide) {
        if (cancel) {
            pop_page(L, false);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int ns = std::clamp(side + ud, 0, 2);
            if (ns == side) return Event::kBlocked;
            side = ns;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            push_page(L, Page::kWheelList, false);
            return Event::kOk;
        }
        return Event::kNone;
    }
    if (page == Page::kWheelList) {
        if (cancel) {
            pop_page(L, false);
            return Event::kCancel;
        }
        if (pressed(pad::kR1)) {
            preview_view = (preview_view + 1) % 3;
            return Event::kMove;
        }
        if (lr != 0 && !list_ids.empty()) {
            const int before = list_cursor;
            step_list(L, lr, static_cast<int>(list_ids.size()), kWheelVisible, list_cursor, list_top);
            return list_cursor != before ? Event::kMove : Event::kBlocked;
        }
        if (ok && !list_ids.empty()) {
            selected_part = list_ids[static_cast<size_t>(list_cursor)];
            push_page(L, Page::kWheelOffset, false);
            return Event::kOk;
        }
        return Event::kNone;
    }
    if (page == Page::kWheelOffset) {
        if (cancel) {
            pop_page(L, false);
            return Event::kCancel;
        }
        if (pressed(pad::kR1)) {
            preview_view = (preview_view + 1) % 3;
            return Event::kMove;
        }
        if (ud != 0) {
            const int no = std::clamp(opt_cursor[0] + ud, 0, std::max(0, wheel_offset_max - 1));
            if (no == opt_cursor[0]) return Event::kBlocked;
            opt_cursor[0] = no;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            open_dialog(L, Page::kEquipConfirm, 0);
            return Event::kOk;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ Muffler list (0x10) and tip (0x11)
    if (page == Page::kMufflerList) {
        if (cancel) {
            pop_page(L, false);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int before = list_cursor;
            step_list(L, ud, static_cast<int>(list_ids.size()), kListVisible, list_cursor, list_top);
            return list_cursor != before ? Event::kMove : Event::kBlocked;
        }
        if (ok && !list_ids.empty()) {
            selected_part = list_ids[static_cast<size_t>(list_cursor)];
            if (data.parts.part(selected_part).level == 0) {
                open_dialog(L, Page::kEquipConfirm2, 0);
            } else {
                push_page(L, Page::kMufflerTip, false);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }
    if (page == Page::kMufflerTip) {
        if (cancel) {
            pop_page(L, false);
            return Event::kCancel;
        }
        if (ud != 0) {
            const int before = opt_cursor[0];
            step_list(L, ud, 9, kListVisible, opt_cursor[0], opt_top[0]);
            return opt_cursor[0] != before ? Event::kMove : Event::kBlocked;
        }
        if (ok) {
            open_dialog(L, Page::kEquipConfirm2, 0);
            return Event::kOk;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ Equipment / Take Off dialogs
    if (page == Page::kCannotFit || page == Page::kTurboTooLow) {
        if (ok || cancel) {
            close_dialog(L, under);
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;
    }
    if (page == Page::kTakeOffEmpty) {
        if (ok || cancel) {
            leave = L;
            return Event::kLeave;
        }
        return Event::kNone;
    }
    if (page == Page::kTakeOffWarn) {
        if (ok || cancel) {
            close_dialog(L, Page::kTakeOffConfirm);
            ask = 0;
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;
    }
    if (page == Page::kEquipConfirm || page == Page::kEquipConfirm2 || page == Page::kTakeOffConfirm) {
        if (ud != 0) {
            ask = 1 - ask;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            if (ask != 1) {
                ask = 1;
                blink_from = L;
                return Event::kMove;
            }
            return Event::kNone;
        }
        if (ok) {
            if (ask == 1) {
                close_dialog(L, under);
                return Event::kCancel;
            }
            const Page done_p = page == Page::kEquipConfirm ? Page::kEquipDone
                              : page == Page::kEquipConfirm2 ? Page::kEquipDone2
                              : Page::kTakeOffDone;
            close_dialog(L, done_p);
            return Event::kOk;
        }
        return Event::kNone;
    }
    if (page == Page::kEquipDone || page == Page::kEquipDone2) {
        if (ok || cancel) {
            commit_fit(save, data);
            stack.clear();
            fade_to(L, cat == 6 ? Page::kEquipIcons : Page::kEquipRows);
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;
    }
    if (page == Page::kTakeOffDone) {
        if (ok || cancel) {
            const int before_rem = game::removable_parts_count(data.parts, rec.data());
            commit_take_off(save, data);
            if (take_off_all_flag) {
                leave = L;
                return Event::kLeave;
            }
            if (before_rem > take_off_count) {
                fade_to(L, Page::kTakeOffRows);
            } else {
                close_dialog(L, Page::kTakeOffEmpty);
            }
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;
    }

    // ------------------------------------------------------------------ SCRAP PARTS (0x15..0x17)
    if (page == Page::kScrapList) {
        if (cancel) {
            leave = L;
            return Event::kLeave;
        }
        if (ok) {
            if (spares.empty()) return Event::kNone;
            const auto& sp = spares[static_cast<size_t>(scrap_list.cursor)];
            scrap_part_id = sp.part.id;
            scrap_max = std::max(1, sp.count);
            scrap_qty = 1;
            scrap_distinct_before = static_cast<int>(spares.size());
            open_dialog(L, Page::kScrapPopup, 0);
            return Event::kOk;
        }
        if (ud != 0 && !spares.empty()) {
            return scrap_list.step(ud, L) ? Event::kMove : Event::kBlocked;
        }
        const int page_step = pressed(pad::kR2) ? 1 : pressed(pad::kL2) ? -1 : 0;
        if (page_step != 0 && !spares.empty()) {
            return scrap_list.page(page_step, L) ? Event::kMove : Event::kBlocked;
        }
        return Event::kNone;
    }

    if (page == Page::kScrapPopup) {
        if (lr != 0) {
            const int nq = std::clamp(scrap_qty + lr, 1, scrap_max);
            if (nq == scrap_qty) return Event::kBlocked;
            scrap_qty = nq;
            arrow_from = L;
            return Event::kMove;
        }
        if (ud != 0) {
            ask = 1 - ask;
            blink_from = L;
            return Event::kMove;
        }
        if (cancel) {
            if (ask != 1) {
                ask = 1;
                blink_from = L;
                return Event::kMove;
            }
            return Event::kNone;
        }
        if (ok) {
            if (ask == 1) {
                close_dialog(L, Page::kScrapList);
                return Event::kCancel;
            }
            close_dialog(L, Page::kScrapDone);
            return Event::kOk;
        }
        return Event::kNone;
    }

    if (page == Page::kScrapDone) {
        if (ok || cancel) {
            if (save && save->usable() && scrap_part_id >= 0) {
                game::scrap_part(*save, scrap_part_id, scrap_qty);
                ++written;
            }
            const bool empty_after = scrap_qty >= scrap_max && scrap_distinct_before < 2;
            if (empty_after) {
                leave = L;
                return Event::kLeave;
            }
            fade_to(L, Page::kScrapList);
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;
    }

    return Event::kNone;
}

}  // namespace partslib
