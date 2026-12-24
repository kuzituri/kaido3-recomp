#include "scenes/rom_state.h"

#include <cstring>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "input/pad_state.h"

namespace romset {
namespace {

constexpr size_t kOwnedCounts = 0x4650;
constexpr size_t kOwnedBits = 0x4960;
constexpr int kVisibleRows = 5;

// Always-listed stock (level 0) part ids (rom_setting.md 3.1, FUN_0035D910).
constexpr int kAlwaysIds[] = {
    0x000, 0x01E, 0x03C, 0x05A, 0x078, 0x096, 0x0B4, 0x0D2, 0x0F0, 0x10E, 0x12C, 0x14A,
    0x16A, 0x170, 0x18E, 0x1AC, 0x1CA, 0x1D0, 0x1D6, 0x1DC, 0x1FA, 0x200, 0x206, 0x20C,
    0x212, 0x21E, 0x224, 0x22A, 0x230, 0x236, 0x265, 0x26B,
};

// Tracked part bitset 0x5004E0 words 0..19 (rom_setting.md 4.2, FUN_0035D910).
constexpr uint32_t kTrackedWords[20] = {
    0xFEFBEFBFu, 0xFFBEFBEFu, 0xFFEFBEFBu, 0xBFFBEFBEu, 0xEFFEFBEFu,
    0xFBFFBEFBu, 0xBEFFEFBEu, 0xEFBFFBEFu, 0xFBEFFEFBu, 0xBEFBFFBEu,
    0xEFBEFFEFu, 0xEFBFFBEFu, 0xFBEFFEFBu, 0xBEFBFFBEu, 0xFFFFFFEFu,
    0xFFEFBEFBu, 0xFBBFFFFFu, 0xEFFFFFFFu, 0xABB6BEFBu, 0xFFFFFDFE,
};

bool is_always_id(int id) {
    for (int a : kAlwaysIds) {
        if (a == id) return true;
    }
    return false;
}

bool is_tracked(int id) {
    if (id < 0 || id >= 20 * 32 || is_always_id(id)) return false;
    return ((kTrackedWords[id / 32] >> (id % 32)) & 1u) != 0;
}

int rom_limit(int lv) {
    switch (lv) {
    case 1: return 2;
    case 2: return 4;
    case 3: return 8;
    case 4: return 10;
    case 5: return 20;
    default: return 0;
    }
}

bool in_category(const game::Part& p, int cat) {
    if (cat == 9) return p.cat == 9 || p.cat == 10 || p.cat == 11;
    return p.cat == cat;
}

bool needs_engine_match(int cat) {
    return cat == 1 || cat == 2 || cat == 3 || cat == 9;
}

int installed_cat_id(const game::PartList& parts, const uint8_t* r, int cat) {
    if (cat >= 1 && cat <= 3) return parts.id_of(cat, 0, r[0x0A], r[0x0C + 2 * (cat - 1)], r[0x0B + 2 * (cat - 1)]);
    if (cat == 5) return parts.id_of(5, 0, 0, 0, r[0x12]);
    if (cat >= 6 && cat <= 8) return parts.id_of(cat, 0, 0, r[0x14 + 2 * (cat - 6)], r[0x13 + 2 * (cat - 6)]);
    if (cat == 9) return parts.id_of(9, r[0x1A], r[0x19], 0, r[0x1B]);
    if (cat == 12) return parts.id_of(12, 0, 0, 0, r[0x1E]);
    return -1;
}

}  // namespace

bool load_data(const IFileSource& game, const saveio::SaveData& save, RomData& out, std::string& err) {
    out = RomData{};
    if (!save.usable()) {
        err = "rom: save is not usable";
        return false;
    }
    if (!out.parts.load(game, err)) return false;
    BuildToc toc;
    std::vector<uint8_t> db;
    if (!toc.load(game, err) || !toc.read_entry(game, cardb::kCarDbToc, db, err)) return false;
    const uint32_t car_id = static_cast<uint32_t>(static_cast<uint16_t>(save.car_model()));
    const size_t base = static_cast<size_t>(car_id) * cardb::kCarDbRecBytes;
    if (base + cardb::kCarDbRecBytes > db.size()) {
        err = "rom: car id outside the car DB";
        return false;
    }
    out.db_rec.assign(db.begin() + base, db.begin() + base + cardb::kCarDbRecBytes);
    out.game = &game;
    out.valid = true;
    return true;
}

bool Rom::is_dialog(Page p) {
    switch (p) {
    case Page::kRomConfirm:
    case Page::kOverwrite:
    case Page::kAdjustConfirm:
    case Page::kAdjustDone:
    case Page::kNowSelected:
    case Page::kLeaveCustom:
    case Page::kTurboTooLow:
    case Page::kTurboChange:
        return true;
    default:
        return false;
    }
}

bool Rom::is_ok_only_dialog(Page p) {
    return p == Page::kAdjustDone || p == Page::kNowSelected || p == Page::kTurboTooLow;
}

int64_t Rom::length_in(Page p) const {
    switch (p) {
    case Page::kIcons: return 29;
    case Page::kRomEdit: return 0;
    case Page::kMenu: return 35;
    case Page::kEngineKinds:
    case Page::kTurboKinds: return 22;
    case Page::kPartList: return 22;
    case Page::kSaveSlot:
    case Page::kEraseSlot:
    case Page::kPutSlot: return 22;
    default: return is_ok_only_dialog(p) ? kNoticeInLen : kDlgInLen;
    }
}

int64_t Rom::length_out(Page p) const {
    switch (p) {
    case Page::kIcons: return 17;
    case Page::kRomEdit: return 0;
    case Page::kMenu: return 17;
    case Page::kEngineKinds:
    case Page::kTurboKinds: return 16;
    case Page::kPartList: return 18;
    case Page::kSaveSlot:
    case Page::kEraseSlot:
    case Page::kPutSlot: return 16;
    default: return is_ok_only_dialog(p) ? kNoticeOutLen : kDlgOutLen;
    }
}

int64_t Rom::steady_from() const {
    if (is_dialog(page)) return dlg_from + length_in(page);
    return page_from + length_in(page) + (page_from == first ? kFirstExtra : 0);
}

bool Rom::dialog_steady(int64_t L) const {
    return is_dialog(page) && dlg_out < 0 && L >= dlg_from + length_in(page);
}

bool Rom::steady(int64_t L) const {
    if (page_out >= 0 || dlg_out >= 0) return false;
    if (is_dialog(page)) return dialog_steady(L);
    if (page == Page::kPartList && scrolling(L)) return false;
    return L >= steady_from();
}

void Rom::open(int64_t from, const saveio::SaveData* save, const RomData& data) {
    *this = Rom{};
    first = back_from = from;
    page = under = next = prev = Page::kIcons;
    page_from = from;
    blink_from = arrow_from = steady_from();
    zoom = 2;
    sel = 0;
    shown[0] = true;
    saved[0] = true;

    const uint8_t* r = (save && save->usable()) ? save->car_record() : nullptr;
    if (r) {
        for (int i = 0; i < 5; ++i) std::memcpy(rec[i].data(), r, game::kSaveCarBytes);
        std::memcpy(committed.data(), r, game::kSaveCarBytes);
        std::memcpy(fitted.data(), r, game::kSaveCarBytes);
        rom_lv = std::clamp<int>(r[0x1F], 0, 5);
        value = static_cast<int8_t>(r[0x6B]);
    }
    const int lim = rom_limit(rom_lv);
    rom_min = -lim;
    rom_max = lim;

    const bool factory_turbo = data.valid && data.db_rec.size() > 0x2C5 && data.db_rec[0x2C5] != 0;
    has_turbo = factory_turbo || (rec[0][0x11] != 0);
    refresh_menu_mask();

    ensure_curves(data);
    if (data.valid && data.game) {
        std::string err;
        Curve cmin, cmax;
        if (game::power_curve(*data.game, data.db_rec.data(), rec[0].data(), rom_min, cmin, err)) {
            rom_range_min_rpm = cmin.torque_rpm;
        }
        if (game::power_curve(*data.game, data.db_rec.data(), rec[0].data(), rom_max, cmax, err)) {
            rom_range_max_rpm = cmax.torque_rpm;
        }
    }
}

void Rom::refresh_menu_mask() {
    uint32_t m = has_turbo ? 0x1FFu : 0x1F3u;
    m &= ~(0xC0u);
    bool any_put = false, any_erase = false;
    for (int k = 0; k < 3; ++k) {
        if (saved[k + 2] && !shown[k + 2]) any_put = true;
        if (shown[k + 2]) any_erase = true;
    }
    if (any_put) m |= (1u << 6);
    if (any_erase) m |= (1u << 7);
    menu_mask = m;
    while ((menu_mask & (1u << d2)) == 0) d2 = (d2 + 1) % 9;   // PUT / ERASE can put out its own icon
}

uint32_t Rom::slot_mask() const {
    uint32_t m = 0;
    if (page == Page::kSaveSlot || (is_dialog(page) && under == Page::kSaveSlot)) return 0x7u;
    if (page == Page::kEraseSlot || (is_dialog(page) && under == Page::kEraseSlot)) {
        for (int k = 0; k < 3; ++k) if (shown[k + 2]) m |= (1u << k);
        return m;
    }
    if (page == Page::kPutSlot || (is_dialog(page) && under == Page::kPutSlot)) {
        for (int k = 0; k < 3; ++k) if (saved[k + 2] && !shown[k + 2]) m |= (1u << k);
        return m;
    }
    return 0x7u;
}

void Rom::ensure_curves(const RomData& data) {
    if (!data.valid || !data.game) return;
    std::string err;
    for (int c = 0; c < 5; ++c) {
        if (!shown[c]) continue;
        const int shift = curve_shift_of(c);
        if (curve_valid[c] && curve_shift[c] == shift && curve_rec[c] == rec[c]) continue;
        if (game::power_curve(*data.game, data.db_rec.data(), rec[c].data(), shift, curve[c], err)) {
            curve_rec[c] = rec[c];
            curve_shift[c] = shift;
            curve_valid[c] = true;
        }
    }
}

void Rom::turn(int64_t L, Page to) {
    next = to;
    page_out = L;
}

void Rom::open_dialog(int64_t L, Page dlg, int preset_ask) {
    under = page;
    page = dlg;
    dlg_from = L;
    dlg_out = -1;
    ask = preset_ask;
    blink_from = L + length_in(dlg);
}

void Rom::close_dialog(int64_t L, Page back_to) {
    next = back_to;
    dlg_out = L;
    if (back_to != under && !is_dialog(back_to)) page_out = L;   // the page under the dialog leaves together with it
}

void Rom::build_part_list(const saveio::SaveData* save, const RomData& data, int cat) {
    list_cat = cat;
    list_ids.clear();
    list_cursor = 0;
    list_top = 0;
    list_prev_top = 0;
    list_scroll_from = -1;
    if (!data.valid) return;
    const uint8_t eng_kind = rec[0][0x0A];
    for (int id = 0; id < game::PartList::kParts; ++id) {
        const game::Part p = data.parts.part(id);
        if (!in_category(p, cat)) continue;
        if (needs_engine_match(cat) && p.type != eng_kind) continue;
        const bool in_stock = save && save->usable() && ((save->u32(kOwnedBits + static_cast<size_t>(id) / 32 * 4) >> (id % 32)) & 1u) != 0;
        const bool on_real = data.parts.installed(fitted.data(), p);
        if (!in_stock && !is_always_id(id) && !on_real) continue;
        list_ids.push_back(id);
    }
    for (size_t i = 0; i < list_ids.size(); ++i) {
        const game::Part p = data.parts.part(list_ids[i]);
        if (data.parts.installed(committed.data(), p)) {
            list_cursor = static_cast<int>(i);
            break;
        }
    }
    if (list_cursor >= kVisibleRows) list_top = list_cursor - (kVisibleRows - 1);
    preview_hovered_part(data);
}

void Rom::preview_hovered_part(const RomData& data) {
    if (!data.valid || list_ids.empty()) return;
    const int idx = std::clamp(list_cursor, 0, static_cast<int>(list_ids.size()) - 1);
    const game::Part p = data.parts.part(list_ids[static_cast<size_t>(idx)]);
    data.parts.fit(rec[1].data(), p);
}

void Rom::select_prev_shown() {
    for (int k = 1; k <= 5; ++k) {
        const int c = (sel - k + 5) % 5;
        if (shown[c]) {
            sel = c;
            return;
        }
    }
}

void Rom::select_next_shown() {
    for (int k = 1; k <= 5; ++k) {
        const int c = (sel + k) % 5;
        if (shown[c]) {
            sel = c;
            return;
        }
    }
}

void Rom::commit_after() {
    committed = rec[1];
}

void Rom::save_slot(int slot) {
    if (slot < 0 || slot >= 3) return;
    rec[slot + 2] = rec[1];
    saved[slot + 2] = true;
    shown[slot + 2] = true;
    curve_valid[slot + 2] = false;
    refresh_menu_mask();
}

void Rom::write_rom(saveio::SaveData* save) {
    const uint8_t b = static_cast<uint8_t>(static_cast<int8_t>(value));
    rec[0][0x6B] = b;
    curve_valid[0] = false;
    if (save && save->usable()) {
        save->set_car_byte(0x6B, b);
        ++written;
    }
}

void Rom::apply_adjust(saveio::SaveData* save, const RomData& data) {
    if (sel < 0 || sel >= 5) return;
    auto e = rec[sel];
    const auto now = rec[0];

    static constexpr int kCats[] = {1, 2, 3, 5, 6, 7, 8, 9, 12};
    if (data.valid && save && save->usable()) {
        for (int cat : kCats) {
            const int id_now = installed_cat_id(data.parts, now.data(), cat);
            const int id_e = installed_cat_id(data.parts, e.data(), cat);
            if (id_now == id_e) continue;
            if (is_tracked(id_now)) {
                const size_t u = static_cast<size_t>(id_now);
                const uint8_t cnt = static_cast<uint8_t>(std::min(99, static_cast<int>(save->u8(kOwnedCounts + u)) + 1));
                save->set_u8(kOwnedCounts + u, cnt);
                const size_t bo = kOwnedBits + u / 8;
                save->set_u8(bo, static_cast<uint8_t>(save->u8(bo) | (1u << (u % 8))));
            }
            if (is_tracked(id_e)) {
                const size_t u = static_cast<size_t>(id_e);
                const int cnt = std::max(0, static_cast<int>(save->u8(kOwnedCounts + u)) - 1);
                save->set_u8(kOwnedCounts + u, static_cast<uint8_t>(cnt));
                if (cnt == 0) {
                    const size_t bo = kOwnedBits + u / 8;
                    save->set_u8(bo, static_cast<uint8_t>(save->u8(bo) & ~(1u << (u % 8))));
                }
            }
            if (cat == 9) {
                e[0x1C] = 0;
                e[0x1D] = 0;
            }
        }
    }

    if (save && save->usable()) {
        for (size_t i = 0; i < game::kSaveCarBytes; ++i) save->set_car_byte(i, e[i]);
        ++written;
    }
    fitted = e;
    rec[0] = e;
    curve_valid[0] = false;
}

void Rom::clear_custom_flags() {
    for (int c = 1; c < 5; ++c) {
        shown[c] = false;
        saved[c] = false;
    }
    committed = fitted;
    rec[1] = fitted;
    sel = 0;
    value = static_cast<int8_t>(rec[0][0x6B]);
    curve_valid[1] = false;
    refresh_menu_mask();
}

void Rom::update(int64_t L, const saveio::SaveData* save, const RomData& data) {
    refresh_menu_mask();
    if (dlg_out >= 0 && L > dlg_out + length_out(page)) {
        dlg_out = -1;
        const Page target = next;
        if (target != under && !is_dialog(target)) {
            page = under;   // it has left by now: the next page comes at once
            page_out = L - length_out(under) - 1;
        } else {
            page = target;
            dlg_from = L;   // for a dialog after a dialog
            blink_from = L;
            arrow_from = L;
        }
        if (page_out < 0) {
            ensure_curves(data);
            return;
        }
    }
    if (page_out >= 0 && dlg_out < 0 && L >= next_from()) {
        const int64_t at = next_from();
        prev = page;
        page = next;
        page_out = -1;
        page_from = at;
        list_scroll_from = -1;
        if (page == Page::kPartList) build_part_list(save, data, list_cat);
        if (page == Page::kMenu && prev == Page::kIcons) d2 = d3 = d4 = e4 = 0;
        if (is_slot_page(page)) {
            e4 = 0;
            const uint32_t sm = slot_mask();
            for (int k = 0; k < 3; ++k) {
                if ((sm & (1u << k)) != 0) {
                    e4 = k;
                    break;
                }
            }
        }
        blink_from = at + length_in(page) + (page_from == first ? kFirstExtra : 0);
        arrow_from = blink_from;
    }
    ensure_curves(data);
}

uint32_t Rom::help_bar_msg() const {
    if (is_dialog(page)) return 0;
    switch (page) {
    case Page::kIcons: return 0xB23u + static_cast<uint32_t>(d1);
    case Page::kRomEdit: return 0xB37u;
    case Page::kMenu: return 0xB2Eu + static_cast<uint32_t>(d2);
    case Page::kEngineKinds: return 0xB39u;
    case Page::kTurboKinds: return 0xB41u;
    case Page::kPartList: return 0xB3Au;
    case Page::kSaveSlot: return 0xB3Bu;
    case Page::kEraseSlot: return 0xB3Du;
    case Page::kPutSlot: return 0xB3Eu;
    default: return 0;
    }
}

Rom::Event Rom::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const RomData& data) {
    if (!steady(L) || leave >= 0) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    // L1 / R1 zoom (clamped 0..4); cue sounds only in state 0.
    if (pressed(pad::kL1) || pressed(pad::kR1)) {
        const int dz = pressed(pad::kR1) ? 1 : -1;
        const int nz = std::clamp(zoom + dz, 0, 4);
        if (nz != zoom) {
            zoom = nz;
            return page == Page::kIcons ? Event::kMove : Event::kNone;
        }
        return page == Page::kIcons ? Event::kBlocked : Event::kNone;
    }

    // L2 / R2 select previous / next shown curve (not in states 11..14).
    const bool sel_blocked = page == Page::kAdjustConfirm || page == Page::kAdjustDone || page == Page::kNowSelected || page == Page::kLeaveCustom;
    if (!sel_blocked && (pressed(pad::kL2) || pressed(pad::kR2))) {
        const int before = sel;
        if (pressed(pad::kL2)) select_prev_shown();
        else select_next_shown();
        return sel != before ? Event::kMove : Event::kNone;
    }

    // Dialogs (states 2, 8, 11, 12, 13, 14, 15, 16)
    if (is_dialog(page)) {
        if (is_ok_only_dialog(page)) {
            if (ok || (cancel && page == Page::kAdjustDone)) {
                const Page target = page == Page::kTurboTooLow ? Page::kPartList : Page::kMenu;
                close_dialog(L, target);
                return ok ? Event::kOk : Event::kCancel;
            }
            if (cancel) {
                close_dialog(L, under);
                return Event::kCancel;
            }
            return Event::kNone;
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
            }
            return Event::kCancel;
        }
        if (ok) {
            if (ask == 1) {
                close_dialog(L, under);
                return Event::kCancel;
            }
            // YES
            if (page == Page::kRomConfirm) {
                write_rom(save);
                shown[1] = false;
                sel = 0;
                close_dialog(L, Page::kIcons);
                return Event::kOk;
            }
            if (page == Page::kOverwrite) {
                save_slot(e4);
                close_dialog(L, Page::kMenu);
                return Event::kOk;
            }
            if (page == Page::kAdjustConfirm) {
                apply_adjust(save, data);
                close_dialog(L, Page::kAdjustDone);
                return Event::kOk;
            }
            if (page == Page::kLeaveCustom) {
                clear_custom_flags();
                close_dialog(L, Page::kIcons);
                return Event::kOk;
            }
            if (page == Page::kTurboChange) {
                if (data.valid) {
                    data.parts.fit(rec[1].data(), data.parts.part(0x170));
                    data.parts.fit(rec[1].data(), data.parts.part(0x18E));
                    data.parts.fit(rec[1].data(), data.parts.part(0x1AC));
                    curve_valid[1] = false;
                }
                commit_after();
                close_dialog(L, Page::kMenu);
                return Event::kOk;
            }
        }
        return Event::kNone;
    }

    switch (page) {
    case Page::kIcons:
        if (cancel) {
            leave = L;
            return Event::kLeave;
        }
        if (lr != 0) {
            d1 = 1 - d1;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if (d1 == 0) {
                rec[0] = fitted;
                rec[1] = fitted;
                value = static_cast<int8_t>(fitted[0x6B]);
                shown[1] = true;
                saved[1] = false;
                sel = 1;
                curve_valid[1] = false;
                ensure_curves(data);
                turn(L, Page::kRomEdit);
            } else {
                committed = fitted;
                rec[1] = committed;
                value = static_cast<int8_t>(committed[0x6B]);
                shown[1] = true;
                saved[1] = true;
                sel = 1;
                d2 = d3 = d4 = e4 = 0;
                curve_valid[1] = false;
                ensure_curves(data);
                turn(L, Page::kMenu);
            }
            return Event::kOk;
        }
        return Event::kNone;

    case Page::kRomEdit:
        if (cancel) {
            shown[1] = false;
            sel = 0;
            turn(L, Page::kIcons);
            return Event::kCancel;
        }
        if (ok) {
            open_dialog(L, Page::kRomConfirm, 0);
            return Event::kOk;
        }
        if (lr != 0) {
            const int nv = std::clamp(value + lr, rom_min, rom_max);
            if (nv == value) return Event::kBlocked;
            value = nv;
            ensure_curves(data);
            return Event::kMove;
        }
        return Event::kNone;

    case Page::kMenu:
        if (cancel) {
            open_dialog(L, Page::kLeaveCustom, 1);
            return Event::kCancel;
        }
        if (lr != 0) {
            int next_d = d2;
            for (int k = 0; k < 9; ++k) {
                next_d = (next_d + lr + 9) % 9;
                if ((menu_mask & (1u << next_d)) != 0) break;
            }
            if (next_d == d2) return Event::kBlocked;
            d2 = next_d;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if ((menu_mask & (1u << d2)) == 0) return Event::kBlocked;
            switch (d2) {
            case 0: d3 = 0; turn(L, Page::kEngineKinds); break;
            case 1: list_cat = 9; turn(L, Page::kPartList); break;
            case 2: list_cat = 5; turn(L, Page::kPartList); break;
            case 3: d4 = 0; turn(L, Page::kTurboKinds); break;
            case 4: list_cat = 12; turn(L, Page::kPartList); break;
            case 5: turn(L, Page::kSaveSlot); break;
            case 6: turn(L, Page::kPutSlot); break;
            case 7: turn(L, Page::kEraseSlot); break;
            case 8:
                open_dialog(L, sel != 0 ? Page::kAdjustConfirm : Page::kNowSelected, 1);
                break;
            default: break;
            }
            return Event::kOk;
        }
        return Event::kNone;

    case Page::kEngineKinds:
    case Page::kTurboKinds: {
        int& cur = page == Page::kEngineKinds ? d3 : d4;
        if (cancel) {
            turn(L, Page::kMenu);
            return Event::kCancel;
        }
        if (ud != 0) {
            cur = (cur + ud + 3) % 3;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            list_cat = page == Page::kEngineKinds ? (cur + 1) : (cur + 6);
            turn(L, Page::kPartList);
            return Event::kOk;
        }
        return Event::kNone;
    }

    case Page::kPartList:
        if (cancel) {
            rec[1] = committed;
            curve_valid[1] = false;
            ensure_curves(data);
            turn(L, list_cat >= 1 && list_cat <= 3 ? Page::kEngineKinds : list_cat >= 6 && list_cat <= 8 ? Page::kTurboKinds : Page::kMenu);
            return Event::kCancel;
        }
        if (ud != 0 && !list_ids.empty()) {
            const int n = static_cast<int>(list_ids.size());
            const int nc = list_cursor + ud;
            if (nc < 0 || nc >= n) return Event::kBlocked;
            list_cursor = nc;
            int new_top = list_top;
            if (list_cursor < list_top) new_top = list_cursor;
            else if (list_cursor >= list_top + kVisibleRows) new_top = list_cursor - (kVisibleRows - 1);
            if (new_top != list_top) {
                list_prev_top = list_top;
                list_top = new_top;
                list_scroll_dir = new_top > list_prev_top ? 1 : -1;
                list_scroll_from = L;
                blink_from = L + kScrollLen;
            } else {
                blink_from = L;
            }
            arrow_from = L;
            preview_hovered_part(data);
            ensure_curves(data);
            return Event::kMove;
        }
        if (ok && !list_ids.empty()) {
            const game::Part p = data.parts.part(list_ids[static_cast<size_t>(list_cursor)]);
            if (list_cat == 5) {
                open_dialog(L, Page::kTurboChange, 1);
                return Event::kOk;
            }
            if (list_cat >= 6 && list_cat <= 8 && p.level > static_cast<int>(committed[0x12])) {
                open_dialog(L, Page::kTurboTooLow, 0);
                return Event::kOk;
            }
            commit_after();
            turn(L, Page::kMenu);
            return Event::kOk;
        }
        return Event::kNone;

    case Page::kSaveSlot:
    case Page::kEraseSlot:
    case Page::kPutSlot: {
        if (cancel) {
            turn(L, Page::kMenu);
            return Event::kCancel;
        }
        const uint32_t sm = slot_mask();
        if (ud != 0) {
            int ne = e4;
            for (int k = 0; k < 3; ++k) {
                ne = (ne + ud + 3) % 3;
                if ((sm & (1u << ne)) != 0) break;
            }
            if (ne == e4) return Event::kBlocked;
            e4 = ne;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if ((sm & (1u << e4)) == 0) return Event::kBlocked;
            if (page == Page::kSaveSlot) {
                if (saved[e4 + 2]) {
                    open_dialog(L, Page::kOverwrite, 1);
                } else {
                    save_slot(e4);
                    turn(L, Page::kMenu);
                }
            } else if (page == Page::kEraseSlot) {
                shown[e4 + 2] = false;
                if (sel == e4 + 2) select_prev_shown();
                refresh_menu_mask();
                turn(L, Page::kMenu);
            } else {
                shown[e4 + 2] = true;
                refresh_menu_mask();
                turn(L, Page::kMenu);
            }
            return Event::kOk;
        }
        return Event::kNone;
    }

    default:
        return Event::kNone;
    }
}

}  // namespace romset
