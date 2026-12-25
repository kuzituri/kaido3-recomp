#include "scenes/shop_state.h"

#include "input/pad_state.h"

namespace shop {
namespace {

// Table 0x3DA220: prices in units of 1,000 CP (FINE, CLOUDY, RAINY, STORMY).
constexpr int32_t kPrices[kMaxDolls] = {10000, 8000, 5500, 3000};

}  // namespace

// FUN_0023B8D0: highest set flag of sys+0x49C4 mapped by FUN_00327FB0 (FUN_00327240 mask not reproduced).
int shop_level(const saveio::SaveData* save) {
    if (!save || !save->usable()) return 1;
    const uint32_t flags = save->u32(0x49C4);
    int highest = -1;
    for (int i = 18; i >= 0; --i) {
        if ((flags & (1u << i)) != 0) {
            highest = i;
            break;
        }
    }
    switch (highest) {
    case 2: case 3: case 4: case 12: case 13: return 2;
    case 5: case 6: case 7: case 14: case 15: return 3;
    case 8: case 9: case 16: return 4;
    case 10: case 17: case 18: return 5;
    default: return 1;
    }
}

int32_t Shop::price(int c) {
    return kPrices[std::clamp(c, 0, kMaxDolls - 1)];
}

void Shop::open(int64_t from, const saveio::SaveData* save, const SeqLens& lens) {
    *this = Shop{};
    first = from;
    entry_from = from;
    fade_in_from = from;
    replay_entry = true;
    count = std::min(shop_level(save), kMaxDolls);
    not_owned = (save && save->usable()) ? (~save->u32(0xCDC) & 0xFu) : 0xFu;
    blink_from = from + std::max(lens.bg_in, lens.ui_in);
}

uint32_t Shop::help_msg() const {
    if (state != State::kList) return 0x32Eu;   // empty line behind popups
    return 0xE7Au + static_cast<uint32_t>(std::clamp(cursor, 0, kMaxDolls - 1));
}

bool Shop::popup_steady(int64_t L, const SeqLens& lens) const {
    if (dlg_out >= 0) return false;
    if (state == State::kAsk) return L >= dlg_from + lens.ask_in;
    if (state == State::kBought || state == State::kNotEnough) return L >= dlg_from + lens.notice_in;
    return false;
}

bool Shop::steady(int64_t L, const SeqLens& lens) const {
    if (leave_at >= 0 || fade_out_at >= 0 || dlg_out >= 0) return false;
    if (state == State::kList) return entry_done(L, lens);
    return popup_steady(L, lens);
}

void Shop::update(int64_t L, saveio::SaveData* save, const SeqLens& lens) {
    if (fade_out_at >= 0 && L >= fade_out_at + kFadeOut) {
        // Leave hook 27C310 (state 2): purchase is written when the "bought" popup closes, behind the black fade.
        const uint32_t bit = 1u << static_cast<uint32_t>(cursor);
        not_owned &= ~bit;
        if (save && save->usable()) {
            const int32_t next_cp = std::max<int32_t>(0, save->cp_k() - price(cursor));
            save->set_s32(0xD70, next_cp);
            save->set_u8(0xCDC, static_cast<uint8_t>(save->u8(0xCDC) | bit));
            ++written;
        }
        cursor = 0;
        prev_cursor = 0;
        art_from = -1;
        ask = 0;
        state = State::kList;
        dlg_from = dlg_out = -1;
        fade_out_at = -1;
        entry_from = L;
        fade_in_from = L;
        replay_entry = true;
        blink_from = L + std::max(lens.bg_in, lens.ui_in);
        return;
    }
    if (dlg_out >= 0) {
        const int64_t out_len = state == State::kAsk ? lens.ask_out : lens.notice_out;
        if (L > dlg_out + out_len) {
            dlg_out = -1;
            if (dlg_next == State::kBought) {
                state = State::kBought;
                dlg_from = L;
            } else {
                state = State::kList;
                dlg_from = -1;
                blink_from = L;
            }
        }
    }
}

Shop::Event Shop::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const SeqLens& lens) {
    if (!steady(L, lens)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    if (state == State::kAsk) {
        if (ud != 0) {
            ask ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            dlg_out = L;
            dlg_next = (ask == 0) ? State::kBought : State::kList;
            if (ask != 0) replay_entry = false;
            return Event::kOk;
        }
        if (cancel) {
            // CANCEL only moves the cursor to NO and stays in the popup.
            if (ask != 1) blink_from = L;
            ask = 1;
            return Event::kCancel;
        }
        return Event::kNone;
    }

    if (state == State::kBought) {
        if (!ok && !cancel) return Event::kNone;
        fade_out_at = L;
        replay_entry = true;
        return ok ? Event::kOk : Event::kCancel;
    }

    if (state == State::kNotEnough) {
        if (!ok && !cancel) return Event::kNone;
        dlg_out = L;
        dlg_next = State::kList;
        replay_entry = false;
        return ok ? Event::kOk : Event::kCancel;
    }

    // State 0: list
    if (lr != 0) {
        if (count <= 1) return Event::kNone;   // count 1: unchanged, no cue
        prev_cursor = cursor;
        cursor = (cursor + lr + count) % count;
        art_from = L;
        blink_from = L;
        return Event::kMove;
    }
    if (ok) {
        if (is_owned(cursor)) return Event::kBlocked;   // cue 4
        ask = 0;   // leave hook 27C310 (state 0): reset YES/NO cursor to YES
        const int32_t money = (save && save->usable()) ? save->cp_k() : 0;
        state = (money < price(cursor)) ? State::kNotEnough : State::kAsk;
        dlg_from = L;
        dlg_out = -1;
        blink_from = L + lens.ask_in;
        return Event::kOk;
    }
    if (cancel) {
        leave_at = L;
        return Event::kLeave;
    }
    return Event::kNone;
}

}  // namespace shop
