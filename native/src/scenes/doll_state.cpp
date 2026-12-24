#include "scenes/doll_state.h"

#include "input/pad_state.h"

namespace doll {

void Doll::rebuild_list(const saveio::SaveData* save) {
    const uint32_t owned = (save && save->usable()) ? (save->u32(0xCDC) & 0xFu) : 0u;
    placed = (save && save->usable()) ? std::clamp<int>(save->u8(0xCE0), 0, kNoneDoll) : kNoneDoll;
    count = 0;
    for (int i = 0; i < 4; ++i) {
        if ((owned & (1u << i)) != 0) items[static_cast<size_t>(count++)] = i;
    }
    items[static_cast<size_t>(count++)] = kNoneDoll;

    cursor = count - 1;
    for (int i = 0; i < count; ++i) {
        if (items[static_cast<size_t>(i)] == placed) {
            cursor = i;
            break;
        }
    }
    if (placed != kNoneDoll && items[static_cast<size_t>(cursor)] != placed) {
        cursor = count - 1;
    }
    prev_doll = cursor_doll();
}

void Doll::open(int64_t from, const saveio::SaveData* save, const SeqLens& lens) {
    *this = Doll{};
    first = from;
    entry_from = from;
    rebuild_list(save);
    blink_from = from + lens.entry;
}

int Doll::placed_pos() const {
    if (placed == kNoneDoll) return -1;
    for (int i = 0; i < count; ++i) {
        if (items[static_cast<size_t>(i)] == placed) return i;
    }
    return -1;
}

uint32_t Doll::help_msg() const {
    if (state == State::kPopup) return 0;
    const int d = cursor_doll();
    return d == kNoneDoll ? 0xE6Fu : 0xE6Bu + static_cast<uint32_t>(d);
}

uint32_t Doll::popup_msg() const {
    const int cur = cursor_doll();
    if (cur == kNoneDoll) return placed == kNoneDoll ? 0xE73u : 0xE71u;
    if (cur == placed) return 0xE72u;
    return 0xE70u;
}

int Doll::popup_arg_doll() const {
    const int cur = cursor_doll();
    if (cur == kNoneDoll) return placed == kNoneDoll ? -1 : placed;
    if (cur == placed) return -1;
    return cur;
}

void Doll::update(int64_t L, saveio::SaveData* save, const SeqLens& lens) {
    if (fade_out_at >= 0 && L >= fade_out_at + kFadeOut) {
        // FUN_00256540: leaving state 1 by OK or CANCEL writes sys+0xCE0; the picture shows it after the fade.
        placed = cursor_doll();
        if (save && save->usable()) {
            save->set_u8(0xCE0, static_cast<uint8_t>(placed));
            ++written;
        }
        fade_out_at = -1;
        state = State::kList;
        dlg_from = dlg_out = -1;
        entry_from = L;
        fade_in_from = L;
        blink_from = L + lens.entry;
        prev_doll = cursor_doll();
        art_from = -1;
        return;
    }
    if (dlg_out >= 0 && L > dlg_out + lens.notice_out) {
        dlg_out = -1;
        dlg_from = -1;
        state = State::kList;
        blink_from = L;
    }
}

Doll::Event Doll::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const SeqLens& lens) {
    if (!steady(L, lens)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;

    if (state == State::kPopup) {
        if (!ok && !cancel) return Event::kNone;
        if (cursor_doll() != placed) {
            fade_out_at = L;
        } else {
            dlg_out = L;
        }
        return ok ? Event::kOk : Event::kCancel;
    }

    if (lr != 0) {
        if (count <= 1) return Event::kBlocked;
        const int next = (cursor + lr + count) % count;
        if (next == cursor) return Event::kBlocked;
        prev_doll = cursor_doll();
        cursor = next;
        art_from = L;
        blink_from = L;
        return Event::kMove;
    }
    if (ok) {
        state = State::kPopup;
        dlg_from = L;
        dlg_out = -1;
        return Event::kOk;
    }
    if (cancel) {
        leave_at = L;
        return Event::kLeave;
    }
    return Event::kNone;
}

}  // namespace doll
