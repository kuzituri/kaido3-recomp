#include "scenes/plate_state.h"

#include <cstdlib>

#include "input/pad_state.h"

namespace plateedit {
namespace {

constexpr uint32_t kMaskUnlocked = 0x3FF9Eu;   // types 1..4, 7..17 (0x3FFFF without bits 0, 5, 6)
constexpr uint32_t kMaskClass0 = (1u << 2) | (1u << 3) | (1u << 7) | (1u << 8);

}  // namespace

int PlateEdit::car_class_of(uint16_t id) {
    if (id == 1u || id == 0x81u) return 2;
    switch (id) {
    case 2u:
    case 3u:
    case 4u:
    case 6u:
    case 0x17u:
    case 0x65u:
    case 0x66u:
    case 0x82u:
    case 0x83u:
    case 0x84u:
    case 0x86u:
        return 1;
    default:
        return 0;
    }
}

int PlateEdit::cell_code(int row, int col) {
    const int idx = col + 13 * row;
    if (idx < 26) return idx + 12;
    if (idx < 36) return idx - 26;
    if (idx < 48) return idx + 12;
    return kBlankGlyph;
}

void PlateEdit::open(int64_t from, const saveio::SaveData* save, const SeqLens& lens, bool dealer_mode) {
    *this = PlateEdit{};
    first = from;
    in_from = from;
    prev_state = -1;
    from_dealer = dealer_mode;

    const uint8_t* rec = nullptr;
    if (save && save->usable()) {
        if (from_dealer && save->owned_cars() > 0) {
            target_car_index = save->owned_cars() - 1;
            saveio::SaveData tmp = *save;
            tmp.select_car(target_car_index);
            // Copy through const_cast-free path: read model & glyphs from the temp copy?
            // SaveData::car_record() returns a pointer into tmp.sys, so copy immediately.
            if (const uint8_t* r = tmp.car_record()) {
                const uint16_t model_id = static_cast<uint16_t>(r[0x08] | (r[0x09] << 8));
                car_class = car_class_of(model_id);
                for (int i = 0; i < kChars; ++i) glyphs[static_cast<size_t>(i)] = r[0xBD + static_cast<size_t>(i)];
            }
        } else {
            rec = save->car_record();
        }
    }
    if (rec) {
        const uint16_t model_id = static_cast<uint16_t>(rec[0x08] | (rec[0x09] << 8));
        car_class = car_class_of(model_id);
        for (int i = 0; i < kChars; ++i) glyphs[static_cast<size_t>(i)] = rec[0xBD + static_cast<size_t>(i)];
    }

    unlocked = save && save->usable() && (save->u8(0x08) == 1 || (save->u32(0xCD4) & 0x7u) != 0);
    if (unlocked) {
        state = 0;
        type_cursor = 3;
        mask = kMaskUnlocked;
    } else if (car_class == 0) {
        state = 0;
        type_cursor = 3;
        mask = kMaskClass0;
    } else if (car_class == 1) {
        state = 1;
        type_cursor = 4;
        mask = 0;
    } else {
        state = 2;
        type_cursor = 1;
        mask = 0;
    }

    const int64_t len = in_len(-1, state, true, lens);
    blink_from = caret_from = from + len;
    arrow_from = from + 6;
}

int PlateEdit::allowed_count() const {
    int n = 0;
    for (int i = 0; i < 18; ++i) {
        if ((mask & (1u << i)) != 0) ++n;
    }
    return n;
}

int PlateEdit::step_type(int base, int delta) const {
    if (mask == 0 || delta == 0) return base;
    const int dir = delta > 0 ? 1 : -1;
    const int steps = std::abs(delta);
    int cur = base;
    for (int s = 0; s < steps; ++s) {
        for (int k = 0; k < 18; ++k) {
            cur = (cur + dir + 18) % 18;
            if ((mask & (1u << cur)) != 0) break;
        }
    }
    return cur;
}

int64_t PlateEdit::out_len(int from_st, int to_st, const SeqLens& lens) const {
    if (from_st == 0 && to_st == 1) return lens.pl_out;
    if (from_st == 0 && to_st == 2) return std::max(lens.pl_out, lens.s0_out);
    if (from_st == 1 && to_st == 0) return std::max(lens.fl_out, lens.pl_s1_out);
    if (from_st == 1 && to_st == 2) return std::max({lens.fl_out, lens.pl_1to2, lens.s0_out});
    if (from_st == 2 && to_st == 0) return std::max({lens.kb_2to0, lens.kb_out, lens.pl_2to0});
    if (from_st == 2 && to_st == 1) return std::max(lens.kb_2to1, lens.kb_out);
    if (from_st == 2 && to_st == 3) return 0;
    if (from_st == 3 && to_st == 2) return lens.pop_out;
    return 0;
}

int64_t PlateEdit::in_len(int from_st, int to_st, bool is_first, const SeqLens& lens) const {
    if (to_st == 0) {
        if (is_first) return std::max({lens.bg_in, lens.pl_in, lens.s0_in});
        if (from_st == 1) return std::max(lens.bg_up, lens.pl_in);
        return std::max({lens.bg_up, lens.pl_in, lens.s0_in});
    }
    if (to_st == 1) {
        if (is_first) return std::max({lens.bg_in, lens.fl_in, lens.s0_in, lens.pl_s1_in});
        if (from_st == 0) return std::max(lens.fl_in, lens.pl_s1_in);
        return std::max({lens.fl_in, lens.s0_in, lens.pl_2to1});
    }
    if (to_st == 2) {
        if (is_first) return std::max({lens.bg_in, lens.kb_0to2, lens.kb_in, lens.pl_0to2});
        if (from_st == 0) return std::max({lens.kb_0to2, lens.kb_in, lens.pl_0to2});
        if (from_st == 1) return std::max(lens.kb_1to2, lens.kb_in);
        return 0;
    }
    if (to_st == 3) return lens.pop_in;
    return 0;
}

bool PlateEdit::carousel_moving(int64_t L, const SeqLens& lens) const {
    if (move_from < 0) return false;
    const int64_t len = move_dir > 0 ? lens.pl_next : lens.pl_prev;
    return L < move_from + len;
}

bool PlateEdit::steady(int64_t L, const SeqLens& lens) const {
    if (leave >= 0 || out_from >= 0) return false;
    if (state == 0 && carousel_moving(L, lens)) return false;
    return L >= in_from + in_len(prev_state, state, prev_state < 0, lens);
}

void PlateEdit::turn(int64_t L, int to_st) {
    next_state = to_st;
    out_from = L;
    move_from = -1;
}

uint8_t PlateEdit::remapped_type() const {
    if (type_cursor == 3) return flash_choice == 0 ? 5u : 3u;
    if (type_cursor == 4) return flash_choice == 0 ? 6u : 4u;
    return static_cast<uint8_t>(type_cursor);
}

void PlateEdit::commit(saveio::SaveData* save) {
    if (!save || !save->usable()) return;
    const int prev_cur = save->current_index();
    if (from_dealer && target_car_index >= 0 && target_car_index < save->owned_cars()) {
        save->select_car(target_car_index);
    }
    save->set_car_byte(0xBC, remapped_type());
    for (int i = 0; i < kChars; ++i) {
        save->set_car_byte(0xBD + static_cast<size_t>(i), glyphs[static_cast<size_t>(i)]);
    }
    if (from_dealer && target_car_index >= 0 && target_car_index < save->owned_cars()) {
        save->select_car(prev_cur);
    }
    ++written;
}

uint32_t PlateEdit::help_msg() const {
    switch (state) {
    case 0: return 0xDD4u;
    case 1: return flash_choice == 0 ? 0xDD5u : 0xDD6u;
    default: return 0xDD7u;   // the popup keeps the text of the character entry
    }
}

void PlateEdit::update(int64_t L, const SeqLens& lens) {
    if (out_from < 0) return;
    const int64_t olen = out_len(state, next_state, lens);
    if (L <= out_from + olen) return;
    prev_state = state;
    state = next_state;
    next_state = -1;
    out_from = -1;
    in_from = L;
    const int64_t ilen = in_len(prev_state, state, false, lens);
    blink_from = caret_from = L + ilen;
    arrow_from = L;
}

PlateEdit::Event PlateEdit::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const SeqLens& lens) {
    if (!steady(L, lens)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    switch (state) {
    case 0:
        if (lr != 0) {
            const int nt = step_type(type_cursor, lr);
            if (nt == type_cursor) return Event::kBlocked;
            move_from_type = type_cursor;
            move_dir = lr;
            move_from = arrow_from = L;
            type_cursor = nt;
            return Event::kMove;
        }
        if (ok) {
            if (type_cursor == 3 || type_cursor == 4) {
                turn(L, 1);
            } else {
                kb_row = 0;
                kb_col = 0;
                turn(L, 2);
            }
            return Event::kOk;
        }
        if (cancel) {
            if (from_dealer) return Event::kBlocked;
            leave = L;
            return Event::kLeave;
        }
        return Event::kNone;

    case 1:
        if (lr != 0) {
            flash_choice = 1 - flash_choice;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            kb_row = 0;
            kb_col = 0;
            turn(L, 2);
            return Event::kOk;
        }
        if (cancel) {
            if (!unlocked && car_class == 1) {
                if (from_dealer) return Event::kBlocked;
                leave = L;
                return Event::kLeave;
            }
            if (type_cursor == 5) type_cursor = 3;
            else if (type_cursor == 6) type_cursor = 4;
            turn(L, 0);
            return Event::kCancel;
        }
        return Event::kNone;

    case 2:
        if (pressed(pad::kStart)) {
            if (kb_row != 4) {
                kb_row = 4;
                blink_from = L;
                return Event::kMove;
            }
            return Event::kNone;
        }
        if (ud != 0) {
            kb_row = (kb_row + ud + 5) % 5;
            if (kb_row == 3 && kb_col > 10) kb_col = 10;
            blink_from = L;
            return Event::kMove;
        }
        if (lr != 0 && kb_row < 4) {
            const int cols = kb_row == 3 ? 11 : 13;
            kb_col = (kb_col + lr + cols) % cols;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            if (kb_row == 4) {
                turn(L, 3);
                return Event::kOk;
            }
            if (kb_row == 3 && kb_col == 10) {
                // Delete
                glyphs[static_cast<size_t>(pos)] = kBlankGlyph;
                if (pos > 0) --pos;
                caret_from = L;
                return Event::kOk;
            }
            glyphs[static_cast<size_t>(pos)] = static_cast<uint8_t>(cell_code(kb_row, kb_col));
            if (pos < kChars - 1) {
                ++pos;
                caret_from = L;
            } else {
                kb_row = 4;
                blink_from = L;
            }
            return Event::kOk;
        }
        if (cancel) {
            glyphs[static_cast<size_t>(pos)] = kBlankGlyph;
            if (pos > 0) {
                --pos;
                caret_from = L;
                return Event::kCancel;
            }
            if (!unlocked && car_class == 2) {
                if (from_dealer) return Event::kBlocked;
                leave = L;
                return Event::kLeave;
            }
            turn(L, (type_cursor == 3 || type_cursor == 4) ? 1 : 0);
            return Event::kCancel;
        }
        return Event::kNone;

    case 3:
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
            if (ask == 0) {
                commit(save);
                leave = L;
                return Event::kLeave;
            }
            turn(L, 2);
            return Event::kOk;
        }
        return Event::kNone;

    default:
        return Event::kNone;
    }
}

}  // namespace plateedit
