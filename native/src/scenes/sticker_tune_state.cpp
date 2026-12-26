#include "scenes/sticker_tune_state.h"

#include <cstring>

#include "game/day_advance.h"
#include "input/pad_state.h"
#include "scenes/sponsor_info.h"

namespace stickertune {
namespace {

int32_t read_s32(const uint8_t* p) {
    return static_cast<int32_t>(static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                                (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24));
}

}  // namespace

bool BonusTable::load(const IFileSource& game, std::string& err) {
    const game::DayTables* dt = game::day_tables(game);
    if (!dt || dt->sponsors.size() < static_cast<size_t>(kSponsorCount) * 0x28u) {
        err = "sponsor table (TOC 3126) unavailable";
        valid = false;
        return false;
    }
    for (int s = 0; s < kSponsorCount; ++s) {
        const uint8_t* rec = dt->sponsor(static_cast<size_t>(s));
        for (int c = 0; c < 6; ++c) {
            bonus[static_cast<size_t>(s)][static_cast<size_t>(c)] = read_s32(rec + 0x08 + 4 * c);
        }
    }
    valid = true;
    return true;
}

int32_t BonusTable::value(int sponsor_id, int slot) const {
    if (!valid || sponsor_id < 0 || sponsor_id >= kSponsorCount || slot < 0 || slot >= kPointCount) return 0;
    const int col = kSlotBonusCol[slot];
    return bonus[static_cast<size_t>(sponsor_id)][static_cast<size_t>(col)];
}

int32_t BonusTable::total(const std::array<uint8_t, game::kCarRecSize>& rec) const {
    if (!valid) return 0;
    int32_t sum = 0;
    for (int slot = 0; slot < kPointCount; ++slot) {
        const uint8_t sid = rec[kStickerOff + static_cast<size_t>(slot)];
        if (sid != 0xFFu) sum += value(static_cast<int>(sid), slot);
    }
    return sum;
}

void StickerTune::open(int64_t from, const saveio::SaveData* save, const SeqLens& lens) {
    *this = StickerTune{};
    first = state_from = fade_from = from;
    fade_flag = true;
    from_popup = false;
    state = next = fade_target = State::kPointSelect;
    point = 0;
    list_cursor = 0;
    ask = 0;
    if (save && save->usable()) {
        if (const uint8_t* r = save->car_record()) std::memcpy(car.data(), r, car.size());
        sponsors.clear();
        for (int i = 0; i < kSponsorCount && static_cast<int>(sponsors.size()) < kMaxSponsors; ++i) {
            if (garage::SponsorTable::contracted(*save, i)) {
                sponsors.push_back(static_cast<uint8_t>(i));
            }
        }
    }
    r1_from = from + lens.points_in;
    arrows_from = from + lens.points_in;
    blink_from = from + length_in(State::kPointSelect, lens);
}

int64_t StickerTune::length_in(State s, const SeqLens& lens) const {
    if (from_popup) return 0;
    switch (s) {
    case State::kPointSelect:
        return fade_flag ? std::max({lens.points_in, lens.points_extra, lens.equip_in, lens.bonus_in})
                         : std::max(lens.points_in, lens.equip_in);
    case State::kStickerSelect: return lens.list_in;
    case State::kAlreadyUsed: return lens.notice_in;
    case State::kConfirmStrip: return lens.ask_in;
    }
    return 0;
}

int64_t StickerTune::length_out(State s, const SeqLens& lens) const {
    switch (s) {
    case State::kPointSelect: return std::max(lens.points_out, lens.equip_out);
    case State::kStickerSelect: return lens.list_out;
    case State::kAlreadyUsed: return lens.notice_out;
    case State::kConfirmStrip: return lens.ask_out;
    }
    return 0;
}

bool StickerTune::steady(int64_t L, const SeqLens& lens) const {
    if (leave_at >= 0 || fade_out_at >= 0 || state_out >= 0) return false;
    if (state == State::kPointSelect && point_turn >= 0 && L < point_turn + lens.points_scroll) return false;
    if (state == State::kStickerSelect && list_turn >= 0 && L < list_turn + lens.list_scroll) return false;
    return L >= state_from + length_in(state, lens);
}

uint32_t StickerTune::help_bar_msg() const {
    switch (state) {
    case State::kPointSelect: return 0xC7Du;
    case State::kStickerSelect: return 0xC7Eu;
    case State::kAlreadyUsed:
    case State::kConfirmStrip: return 0x32Eu;
    }
    return 0x32Eu;
}

int StickerTune::selected_sponsor() const {
    if (sponsors.empty()) return -1;
    const int idx = std::clamp(list_cursor, 0, static_cast<int>(sponsors.size()) - 1);
    return static_cast<int>(sponsors[static_cast<size_t>(idx)]);
}

bool StickerTune::sponsor_used_elsewhere(uint8_t sid, int pt) const {
    const int cur_slot = slot_of_point(pt);
    for (int slot = 0; slot < kPointCount; ++slot) {
        if (slot == cur_slot) continue;
        if (car[kStickerOff + static_cast<size_t>(slot)] == sid) return true;
    }
    return false;
}

int32_t StickerTune::bonus_all(const BonusTable& table) const {
    const int32_t sum = table.total(car);
    if (state == State::kPointSelect || state == State::kConfirmStrip) return sum;
    const int slot = slot_of_point(point);
    const uint8_t cur = car[kStickerOff + static_cast<size_t>(slot)];
    const int32_t cur_val = (cur != 0xFFu) ? table.value(static_cast<int>(cur), slot) : 0;
    const int sel = selected_sponsor();
    const int32_t sel_val = (sel >= 0) ? table.value(sel, slot) : 0;
    return sum - cur_val + sel_val;
}

int32_t StickerTune::bonus_point(const BonusTable& table) const {
    const int slot = slot_of_point(point);
    if (state == State::kPointSelect || state == State::kConfirmStrip) {
        const uint8_t cur = car[kStickerOff + static_cast<size_t>(slot)];
        return (cur != 0xFFu) ? table.value(static_cast<int>(cur), slot) : 0;
    }
    const int sel = selected_sponsor();
    return (sel >= 0) ? table.value(sel, slot) : 0;
}

void StickerTune::write_slot(saveio::SaveData* save, int slot, uint8_t value) {
    const size_t off = kStickerOff + static_cast<size_t>(slot);
    car[off] = value;
    if (save && save->usable()) {
        save->set_car_byte(off, value);
    }
    ++written;
}

void StickerTune::out_to(int64_t L, State to) {
    next = to;
    state_out = L;
}

void StickerTune::fade_to(int64_t L, State to) {
    fade_target = to;
    fade_out_at = L;
    fade_in_at = L + kFadeOut;
}

void StickerTune::update(int64_t L, const SeqLens& lens) {
    if (leave_at >= 0) return;

    if (fade_out_at >= 0 && L >= fade_in_at) {
        const int64_t at = fade_in_at;
        fade_out_at = -1;
        fade_in_at = -1;
        state_out = -1;
        state = fade_target;
        state_from = at;
        fade_from = at;
        fade_flag = true;
        from_popup = false;
        point_turn = -1;
        list_turn = -1;
        r1_from = at + lens.points_in;
        arrows_from = at + lens.points_in;
        blink_from = at + length_in(state, lens);
        return;
    }

    if (state_out >= 0 && L >= state_out + length_out(state, lens)) {
        const State was = state;
        const State to = next;
        state_out = -1;
        state = to;
        state_from = L;
        fade_flag = false;
        from_popup = (was == State::kAlreadyUsed && to == State::kStickerSelect) ||
                     (was == State::kConfirmStrip && to == State::kPointSelect);
        if (to == State::kPointSelect && !from_popup) {
            r1_from = L + lens.points_in;
            arrows_from = L + lens.points_in;
        }
        blink_from = L + length_in(to, lens);
    }
}

StickerTune::Event StickerTune::tick(int64_t L, uint16_t edges, saveio::SaveData* save, const SeqLens& lens) {
    if (!steady(L, lens)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    switch (state) {
    case State::kPointSelect:
        if (lr != 0) {
            point_before = point;
            point = (point + lr + kPointCount) % kPointCount;
            point_dir = lr;
            point_turn = L;
            return Event::kMove;
        }
        if (pressed(pad::kR1) && has_sticker(point)) {
            state = State::kConfirmStrip;
            state_from = L;
            state_out = -1;
            from_popup = false;
            ask = 0;  // default YES
            blink_from = L + lens.ask_in;
            return Event::kOk;
        }
        if (cancel) {
            leave_at = L;
            return Event::kExit;
        }
        if (ok) {
            if (sponsors.empty()) return Event::kBlocked;
            out_to(L, State::kStickerSelect);
            return Event::kOk;
        }
        return Event::kNone;

    case State::kStickerSelect:
        if (lr != 0) {
            const int total = static_cast<int>(sponsors.size());
            if (total <= 1) return Event::kNone;
            if (total == 2) {
                const int n = std::clamp(list_cursor + lr, 0, 1);
                if (n == list_cursor) return Event::kBlocked;
                list_before = list_cursor;
                list_cursor = n;
                list_dir = lr;
                list_turn = L;
                return Event::kMove;
            }
            list_before = list_cursor;
            list_cursor = (list_cursor + lr + total) % total;
            list_dir = lr;
            list_turn = L;
            return Event::kMove;
        }
        if (cancel) {
            out_to(L, State::kPointSelect);
            return Event::kCancel;
        }
        if (ok) {
            const int sel = selected_sponsor();
            if (sel < 0) return Event::kBlocked;
            const uint8_t sid = static_cast<uint8_t>(sel);
            if (sponsor_used_elsewhere(sid, point)) {
                state = State::kAlreadyUsed;
                state_from = L;
                state_out = -1;
                from_popup = false;
                return Event::kOk;
            }
            write_slot(save, slot_of_point(point), sid);
            fade_to(L, State::kPointSelect);
            return Event::kWrite;
        }
        return Event::kNone;

    case State::kAlreadyUsed:
        if (ok || cancel) {
            out_to(L, State::kStickerSelect);
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;

    case State::kConfirmStrip:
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
            if (ask == 0) {
                write_slot(save, slot_of_point(point), 0xFFu);
                fade_to(L, State::kPointSelect);
                return Event::kWrite;
            }
            out_to(L, State::kPointSelect);
            return Event::kCancel;
        }
        return Event::kNone;
    }
    return Event::kNone;
}

}  // namespace stickertune
