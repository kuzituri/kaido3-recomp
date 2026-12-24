#include "scenes/parts_state.h"

#include <cstring>

#include "game/part_change.h"
#include "input/pad_state.h"

namespace partslib {

bool load_data(const IFileSource& game, const saveio::SaveData& save, PartsData& out, std::string& err) {
    out = PartsData{};
    if (!save.usable()) {
        err = "parts: save is not usable";
        return false;
    }
    if (!out.parts.load(game, err)) return false;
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

int64_t Parts::length_in(Page p) const {
    if (p == Page::kScrapList) return kScrapListInLen;
    if (p == Page::kScrapPopup) return kScrapPopupInLen;
    if (is_ok_only_dialog(p)) return kNoticeInLen;
    return 26;
}

int64_t Parts::length_out(Page p) const {
    if (p == Page::kScrapPopup) return kScrapPopupOutLen;
    if (is_ok_only_dialog(p)) return kNoticeOutLen;
    return 24;
}

int64_t Parts::steady_from() const {
    if (is_dialog(page)) return dlg_from + length_in(page);
    return page_from + length_in(page);
}

bool Parts::dialog_steady(int64_t L) const {
    return is_dialog(page) && dlg_out < 0 && L >= dlg_from + length_in(page);
}

bool Parts::steady(int64_t L) const {
    if (page_out >= 0 || dlg_out >= 0 || fade_out_at >= 0) return false;
    if (is_dialog(page)) return dialog_steady(L);
    if (page == Page::kScrapList && scrap_list.scrolled(L) >= 0) return false;
    return L >= steady_from();
}

uint32_t Parts::help_bar_msg() const {
    if (is_dialog(page)) return 0;
    if (page == Page::kScrapList) return 0xE08u;
    return 0;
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
    scrap_list.open(n, kScrapLines, page_from + kScrapListInLen);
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
    if (page == Page::kScrapList) rebuild_spares(save, data, false);
    blink_from = arrow_from = steady_from();
}

void Parts::fade_to(int64_t L, Page to) {
    fade_out_at = L;
    fade_in_at = L + inner_fade_delay();
    fade_target = to;
}

void Parts::open_dialog(int64_t L, Page dlg, int preset_ask) {
    under = page;
    page = dlg;
    dlg_from = L;
    dlg_out = -1;
    ask = preset_ask;
    blink_from = L + length_in(dlg);
}

void Parts::close_dialog(int64_t L, Page back_to) {
    next = back_to;
    dlg_out = L;
}

void Parts::update(int64_t L, const saveio::SaveData* save, const PartsData& data) {
    if (fade_out_at >= 0 && L >= fade_in_at) {
        const int64_t at = fade_in_at;
        fade_out_at = -1;
        fade_in_at = -1;
        prev = page;
        page = fade_target;
        under = page;
        page_from = at;
        page_out = -1;
        dlg_out = -1;
        back_from = at;
        if (page == Page::kScrapList) rebuild_spares(save, data, true);
        blink_from = arrow_from = steady_from();
        return;
    }

    if (dlg_out >= 0 && L > dlg_out + length_out(page)) {
        scrap_list.blink = dlg_out;   // the light starts again with the key
        dlg_out = -1;
        page = next;
        if (is_dialog(page)) {
            dlg_from = L;
            blink_from = L + length_in(page);
            arrow_from = blink_from;
        } else {
            blink_from = L;
            arrow_from = L;
        }
    }
}

Parts::Event Parts::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const PartsData&) {
    if (!steady(L) || leave >= 0) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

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
