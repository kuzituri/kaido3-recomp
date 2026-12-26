#include "scenes/body_color_state.h"

#include <cstring>

#include "formats/car_db.h"
#include "input/pad_state.h"
#include "scenes/day_shop_state.h"

namespace bodycolor {
namespace {

constexpr size_t kCarDbPaintsOff = 0x1AF4;

// Picker row movement (rows 0..3: H, S, V, DEFAULT); kept in one place so wrap vs clamp can be changed easily.
int step_picker_row(int row, int d) {
    return (row + d + 4) % 4;
}

void write_u16(std::array<uint8_t, game::kCarRecSize>& rec, size_t off, uint16_t v) {
    rec[off] = static_cast<uint8_t>(v & 0xFFu);
    rec[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

int16_t read_s16(const std::array<uint8_t, game::kCarRecSize>& rec, size_t off) {
    return static_cast<int16_t>(rec[off] | (rec[off + 1] << 8));
}

uint16_t read_u16(const std::array<uint8_t, game::kCarRecSize>& rec, size_t off) {
    return static_cast<uint16_t>(rec[off] | (rec[off + 1] << 8));
}

}  // namespace

void BodyColor::dealer_hsv(const game::DealerData& data, int index, int& h, int& s, int& v) const {
    h = s = v = 0;
    if (model < 0 || index < 0) return;
    const size_t base = static_cast<size_t>(model) * cardb::kCarDbRecBytes + kCarDbPaintsOff +
                        16u * static_cast<size_t>(index);
    if (base + 4 > data.car_db.size()) return;
    h = static_cast<int>(data.car_db[base] | (data.car_db[base + 1] << 8));
    s = static_cast<int>(data.car_db[base + 2]);
    v = static_cast<int>(data.car_db[base + 3]);
}

void BodyColor::current_hsv(const game::DealerData& data, int& h, int& s, int& v) const {
    if (orig_paint == -2) {
        h = static_cast<int>(read_u16(car, 4));
        s = static_cast<int>(car[6]);
        v = static_cast<int>(car[7]);
    } else if (orig_paint == -1) {
        dealer_hsv(data, 0, h, s, v);
    } else {
        dealer_hsv(data, static_cast<int>(orig_paint), h, s, v);
    }
}

void BodyColor::ensure_colour_window() {
    if (colour_count <= dayshop::kVisibleColours) {
        colour_win = 0;
        return;
    }
    if (colour_cursor < colour_win) colour_win = colour_cursor;
    else if (colour_cursor >= colour_win + dayshop::kVisibleColours) {
        colour_win = colour_cursor - dayshop::kVisibleColours + 1;
    }
}

int64_t BodyColor::length_in(State s, const SeqLens& lens) const {
    switch (s) {
    case State::kDealer: return std::max(lens.dealer_in, lens.dots_in);
    case State::kMaziora: return lens.maziora_in;
    case State::kOptional: return lens.optional_in;
    case State::kAskBuy: return lens.ask_in;
    case State::kSameColour:
    case State::kNoMoney: return lens.notice_in;
    }
    return 0;
}

int64_t BodyColor::length_out(State s, const SeqLens& lens) const {
    switch (s) {
    case State::kAskBuy: return lens.ask_out;
    case State::kSameColour:
    case State::kNoMoney: return lens.notice_out;
    default: return 0;
    }
}

bool BodyColor::steady(int64_t L, const SeqLens& lens) const {
    if (leave_at >= 0 || state_out >= 0) return false;
    return L >= state_from + length_in(state, lens);
}

uint32_t BodyColor::help_bar_msg() const {
    if (state == State::kDealer || state == State::kOptional) return 0xC88u;
    return 0x32Eu;
}

std::array<uint8_t, game::kCarRecSize> BodyColor::preview_rec() const {
    std::array<uint8_t, game::kCarRecSize> out = car;
    if (kind == 0) {
        write_u16(out, 0, static_cast<uint16_t>(static_cast<int16_t>(colour_cursor)));
    } else if (kind == 1) {
        write_u16(out, 0, static_cast<uint16_t>(int16_t{-1}));
    } else {
        write_u16(out, 0, static_cast<uint16_t>(int16_t{-2}));
        write_u16(out, 4, static_cast<uint16_t>(std::clamp(picker_h, 0, 359)));
        out[6] = static_cast<uint8_t>(std::clamp(picker_s, 0, 255));
        out[7] = static_cast<uint8_t>(std::clamp(picker_v, 0, 255));
    }
    return out;
}

void BodyColor::open(int64_t from, const saveio::SaveData* save, const game::DealerData& data, int k,
                     const SeqLens& lens) {
    *this = BodyColor{};
    first = state_from = from;
    kind = std::clamp(k, 0, 2);
    state = static_cast<State>(kind);
    if (save && save->usable()) {
        if (const uint8_t* r = save->car_record()) std::memcpy(car.data(), r, car.size());
    }
    model = static_cast<int>(read_u16(car, 8));
    orig_paint = read_s16(car, 0);
    colour_count = std::max(1, game::colour_count(model, data.car_db));
    colour_cursor = 0;   // spec section 2: dealer cursor starts at 0
    colour_win = 0;
    int ch = 0, cs = 0, cv = 0;
    current_hsv(data, ch, cs, cv);
    picker_row = 0;
    picker_h = std::clamp(ch, 0, 359);
    picker_s = std::clamp(cs, 0, 255);
    picker_v = std::clamp(cv, 0, 255);
    ask = 0;   // default YES
    if (kind == 0) dots_from = from;
    blink_from = from + length_in(state, lens);
}

void BodyColor::enter_popup(int64_t L, State dlg, const SeqLens& lens) {
    state = dlg;
    state_from = L;
    state_out = -1;
    if (dlg == State::kAskBuy) ask = 0;   // default YES
    blink_from = L + length_in(dlg, lens);
}

void BodyColor::close_popup(int64_t L, State back_to) {
    next = back_to;
    state_out = L;
}

void BodyColor::commit_write(saveio::SaveData* save) {
    if (!save || !save->usable()) return;
    if (kind == 0) {
        const uint16_t v = static_cast<uint16_t>(static_cast<int16_t>(colour_cursor));
        write_u16(car, 0, v);
        save->set_car_byte(0, car[0]);
        save->set_car_byte(1, car[1]);
    } else if (kind == 1) {
        write_u16(car, 0, static_cast<uint16_t>(int16_t{-1}));
        save->set_car_byte(0, car[0]);
        save->set_car_byte(1, car[1]);
    } else {
        write_u16(car, 0, static_cast<uint16_t>(int16_t{-2}));
        write_u16(car, 4, static_cast<uint16_t>(std::clamp(picker_h, 0, 359)));
        car[6] = static_cast<uint8_t>(std::clamp(picker_s, 0, 255));
        car[7] = static_cast<uint8_t>(std::clamp(picker_v, 0, 255));
        save->set_car_byte(0, car[0]);
        save->set_car_byte(1, car[1]);
        save->set_car_byte(4, car[4]);
        save->set_car_byte(5, car[5]);
        save->set_car_byte(6, car[6]);
        save->set_car_byte(7, car[7]);
    }
    game::pay(*save, kPriceK);
    orig_paint = read_s16(car, 0);
    ++written;
}

void BodyColor::update(int64_t L, saveio::SaveData* save, const SeqLens& lens) {
    (void)save;
    if (leave_at >= 0) return;
    if (state_out >= 0 && L >= state_out + length_out(state, lens)) {
        const State to = next;
        state_out = -1;
        state = to;
        state_from = L;
        if (to == State::kDealer) {
            // Dots reopen on each return to DEALER page.
            dots_from = L;
            dots_out = -1;
        }
        blink_from = L + length_in(to, lens);
    }
}

BodyColor::Event BodyColor::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data,
                                 const SeqLens& lens) {
    if (!steady(L, lens)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    switch (state) {
    case State::kDealer:
        if (lr != 0) {
            if (colour_count > 1) {
                colour_cursor = (colour_cursor + lr + colour_count) % colour_count;
                ensure_colour_window();
                blink_from = L;
                return Event::kPreview;
            }
            return Event::kBlocked;
        }
        if (cancel) {
            leave_at = L;
            return Event::kExit;
        }
        if (ok) {
            dots_out = L;
            if (orig_paint == -1) {
                enter_popup(L, State::kAskBuy, lens);
                return Event::kOk;
            }
            int ch = 0, cs = 0, cv = 0;
            int nh = 0, ns = 0, nv = 0;
            current_hsv(data, ch, cs, cv);
            dealer_hsv(data, colour_cursor, nh, ns, nv);
            enter_popup(L, (ch == nh && cs == ns && cv == nv) ? State::kSameColour : State::kAskBuy, lens);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kMaziora:
        if (cancel) {
            leave_at = L;
            return Event::kExit;
        }
        if (ok) {
            enter_popup(L, (orig_paint == -1) ? State::kSameColour : State::kAskBuy, lens);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kOptional:
        if (ud != 0) {
            picker_row = step_picker_row(picker_row, ud);
            blink_from = L;   // only a move of the cursor starts the blink again
            return Event::kMove;
        }
        if (lr != 0 && picker_row < 3) {
            if (picker_row == 0) {
                picker_h = (picker_h + lr + 360) % 360;
                return Event::kPreview;
            }
            int& val = (picker_row == 1) ? picker_s : picker_v;
            const int n = std::clamp(val + lr, 0, 255);
            if (n == val) return Event::kBlocked;
            val = n;
            return Event::kPreview;
        }
        if (cancel) {
            leave_at = L;
            return Event::kExit;
        }
        if (ok) {
            if (picker_row == 3) {
                int ch = 0, cs = 0, cv = 0;
                current_hsv(data, ch, cs, cv);
                picker_h = std::clamp(ch, 0, 359);
                picker_s = std::clamp(cs, 0, 255);
                picker_v = std::clamp(cv, 0, 255);
                return Event::kPreview;
            }
            if (orig_paint == -1) {
                enter_popup(L, State::kAskBuy, lens);
                return Event::kOk;
            }
            int ch = 0, cs = 0, cv = 0;
            current_hsv(data, ch, cs, cv);
            enter_popup(L, (ch == picker_h && cs == picker_s && cv == picker_v) ? State::kSameColour : State::kAskBuy,
                        lens);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kSameColour:
    case State::kNoMoney:
        if (ok || cancel) {
            close_popup(L, static_cast<State>(kind));
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;

    case State::kAskBuy:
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
            if (ask == 1) {
                close_popup(L, static_cast<State>(kind));
                return Event::kCancel;
            }
            const int32_t money = save && save->usable() ? save->cp_k() : 0;
            if (money < kPriceK) {
                enter_popup(L, State::kNoMoney, lens);
                return Event::kOk;
            }
            commit_write(save);
            leave_at = L;
            return Event::kWrite;
        }
        return Event::kNone;
    }
    return Event::kNone;
}

}  // namespace bodycolor
