#pragma once
// SPONSOR INFO (screen 0x28, info_screens.md 7): the sponsors under contract, to look at. All labels as in garage_state.h.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

#include "vfs/file_source.h"
#include "formats/save_data.h"
#include "input/pad_state.h"

namespace garage {

class SponsorTable {
public:
    static constexpr int kCount = 40;
    bool load(const IFileSource& game, std::string& err);
    int money(int id) const { return money_[static_cast<size_t>(id)]; }   // of the contract, in units of 1,000 CP
    int test_car(int id) const { return (id >= 0 && id < kCount) ? 0x165 + car_num_[static_cast<size_t>(id)] : -1; }      // s16 +0x20
    int test_rival(int id) const { return (id >= 0 && id < kCount) ? 0x18D + test_num_[static_cast<size_t>(id)] : -1; }   // s16 +0x22
    static bool contracted(const saveio::SaveData& s, int id) { return (s.u8(0xCE54 + static_cast<size_t>(id) / 8) >> (id % 8) & 1) != 0; }
    static int contracts(const saveio::SaveData& s) {
        int n = 0;
        for (int i = 0; i < kCount; ++i) n += contracted(s, i);
        return n;
    }
    // The n-th sponsor under contract, -1 = none.
    static int sponsor(const saveio::SaveData& s, int n) {
        for (int i = 0; i < kCount; ++i)
            if (contracted(s, i) && n-- == 0) return i;
        return -1;
    }
    // FUN_00238D20: clear contract bit and strip matching stickers (+0x6C..+0x7B) from every owned car in memory.
    static void cancel_contract(saveio::SaveData& s, int id);

private:
    std::array<int, kCount> money_{};
    std::array<int16_t, kCount> car_num_{};
    std::array<int16_t, kCount> test_num_{};
};

struct SponsorInfo {
    enum class State { kView = 0, kAsk = 1, kDone = 2, kEmpty = 3 };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave };
    static constexpr int64_t kIn = 50;                  // the entry animation
    static constexpr int64_t kLogos = 6, kNames = 11;   // a turn
    static constexpr int64_t kNoticeIn = 17, kNoticeOut = 15;   // 19306 seq 0x8 / 0x9
    static constexpr int64_t kAskIn = 26, kAskOut = 24;         // 19307 seq 0xA / 0xB
    static constexpr int64_t kFadeOut = 40, kFadeIn = 20;

    void open(int64_t first, int contracts) {
        *this = SponsorInfo{};
        total = contracts;
        from = fade_in_from = first;
        if (total == 0) {
            state = State::kEmpty;
            dlg_from = first;
        } else {
            state = State::kView;
            arrows = first + kIn + 1;
        }
    }
    bool open_at(int64_t L) const { return L > from + kIn; }
    bool turning(int64_t L, int64_t length) const { return turn >= 0 && L >= turn && L < turn + length; }
    int shown(int64_t L, int64_t length) const { return turning(L, length) ? before : cursor; }

    void update(int64_t L, saveio::SaveData* save) {
        // FUN_002F4560: leaving state 2 removes the contract and re-enters state 0 (or state 3) after the black fade.
        if (fade_out >= 0 && L >= fade_out + kFadeOut) {
            if (save && save->usable()) {
                const int id = SponsorTable::sponsor(*save, cursor);
                if (id >= 0) {
                    SponsorTable::cancel_contract(*save, id);
                    ++written;
                }
                total = SponsorTable::contracts(*save);
            } else {
                total = std::max(0, total - 1);
            }
            cursor = total > 0 ? std::min(cursor, total - 1) : 0;
            before = cursor;
            dir = 0;
            turn = -1;
            fade_out = -1;
            fade_in_from = from = L;
            dlg_out = -1;
            if (total == 0) {
                state = State::kEmpty;
                dlg_from = L;
            } else {
                state = State::kView;
                dlg_from = -1;
                arrows = L + kIn + 1;
            }
            return;
        }
        if (state == State::kAsk && dlg_out >= 0 && L > dlg_out + kAskOut) {
            dlg_out = -1;
            if (dlg_next == State::kDone) {
                state = State::kDone;
                dlg_from = L;
            } else {
                state = State::kView;
                dlg_from = -1;
                arrows = L;
            }
        }
    }

    Event tick(int64_t L, uint16_t edges) {
        if (fade_out >= 0 || dlg_out >= 0) return Event::kNone;
        const bool ok = (edges & pad::kCross) != 0;
        const bool cancel = (edges & pad::kTriangle) != 0;

        if (state == State::kAsk) {
            if (L < dlg_from + kAskIn) return Event::kNone;
            if (cancel) {
                if (ask != 1) blink_from = L;
                ask = 1;
                return Event::kCancel;
            }
            if (ok) {
                dlg_out = L;
                dlg_next = ask == 0 ? State::kDone : State::kView;
                return Event::kOk;
            }
            if ((edges & (pad::kUp | pad::kDown)) != 0) {
                ask = 1 - ask;
                blink_from = L;
                return Event::kMove;
            }
            return Event::kNone;
        }
        if (state == State::kDone) {
            if (L < dlg_from + kNoticeIn) return Event::kNone;
            if (!ok && !cancel) return Event::kNone;
            fade_out = L;
            return ok ? Event::kOk : Event::kCancel;
        }
        if (state == State::kEmpty) {
            if (L < dlg_from + kNoticeIn) return Event::kNone;
            if (!ok && !cancel) return Event::kNone;
            leave_ok = ok;
            return Event::kLeave;
        }

        if (!open_at(L) || turning(L, kNames + 2)) return Event::kNone;
        if (cancel) {
            leave_ok = false;
            return Event::kLeave;
        }
        if (ok) {
            state = State::kAsk;
            ask = 0;
            dlg_from = L;
            dlg_out = -1;
            blink_from = L + kAskIn;
            return Event::kOk;
        }
        const int d = (edges & pad::kRight) != 0 ? 1 : (edges & pad::kLeft) != 0 ? -1 : 0;
        if (d == 0 || total < 2) return Event::kNone;
        // Around the ends only when there are three or more.
        if (total == 2 && (cursor + d < 0 || cursor + d >= total)) return Event::kBlocked;
        before = cursor;
        cursor = (cursor + d + total) % total;
        dir = d;
        turn = arrows = L;
        return Event::kMove;
    }

    State state = State::kView, dlg_next = State::kView;
    int total = 0, cursor = 0, before = 0, dir = 0, ask = 0;
    int written = 0;
    bool leave_ok = false;
    int64_t from = 0, fade_in_from = 0, fade_out = -1, turn = -1, arrows = 0;
    int64_t dlg_from = -1, dlg_out = -1, blink_from = 0;
};

}  // namespace garage
